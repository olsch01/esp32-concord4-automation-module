#include "edge_sniffer.h"

#include <cerrno>
#include <cstring>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::edge_sniffer {

static const char *const TAG = "edge_sniffer";
static constexpr uint32_t PACKET_INTERVAL_MS = 50;
static constexpr uint32_t HEARTBEAT_MS = 1000;
static constexpr uint32_t AUTH_TIMEOUT_MS = 5000;
static constexpr uint32_t STATS_MS = 10000;

// The MCPWM capture unit latches the time in hardware, so interrupt latency doesn't
// affect the timestamps. It only matters if a second edge lands before the ISR runs.
bool IRAM_ATTR EdgeSniffer::on_edge(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t *edata, void *ctx) {
  auto *self = static_cast<EdgeSniffer *>(ctx);
  // Both clocks come from the same crystal, so their difference is fixed. The smallest lag seen is an ISR that ran at
  // once; any extra lag is ISR delay, which is taken off.
  uint32_t now_us = static_cast<uint32_t>(esp_timer_get_time());
  uint32_t diff = now_us * self->ticks_per_us_ - edata->cap_value;
  if (!self->clock_known_ || static_cast<int32_t>(diff - self->clock_base_) < 0) {
    self->clock_base_ = diff;
    self->clock_known_ = true;
  }
  self->last_edge_us_.store(now_us - (diff - self->clock_base_) / self->ticks_per_us_, std::memory_order_release);

  uint32_t head = self->head_.load(std::memory_order_relaxed);
  if (head - self->tail_.load(std::memory_order_acquire) >= RING) {
    self->dropped_.store(self->dropped_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    return false;
  }
  uint32_t level = edata->cap_edge == MCPWM_CAP_EDGE_POS ? 1 : 0;
  self->ring_[head & (RING - 1)] = (edata->cap_value & ~1u) | level;
  self->head_.store(head + 1, std::memory_order_release);
  return false;
}

void EdgeSniffer::setup() {
  this->ring_ = new (std::nothrow) uint32_t[RING];
  if (this->ring_ == nullptr || !this->start_capture_() || !this->start_server_()) {
    this->mark_failed();
    return;
  }
  this->stat_since_ = millis();
}

bool EdgeSniffer::start_capture_() {
  mcpwm_cap_timer_handle_t timer = nullptr;
  mcpwm_capture_timer_config_t timer_cfg = {};
  timer_cfg.group_id = 0;
  timer_cfg.clk_src = MCPWM_CAPTURE_CLK_SRC_DEFAULT;
  esp_err_t err = mcpwm_new_capture_timer(&timer_cfg, &timer);

  mcpwm_cap_channel_handle_t chan = nullptr;
  if (err == ESP_OK) {
    mcpwm_capture_channel_config_t chan_cfg = {};
    chan_cfg.gpio_num = static_cast<gpio_num_t>(this->rx_pin_);
    chan_cfg.prescale = 1;
    chan_cfg.flags.pos_edge = true;
    chan_cfg.flags.neg_edge = true;
    err = mcpwm_new_capture_channel(timer, &chan_cfg, &chan);
  }
  if (err == ESP_OK) {
    gpio_set_pull_mode(static_cast<gpio_num_t>(this->rx_pin_), GPIO_PULLUP_ONLY);
    mcpwm_capture_event_callbacks_t cbs = {};
    cbs.on_cap = EdgeSniffer::on_edge;
    err = mcpwm_capture_channel_register_event_callbacks(chan, &cbs, this);
  }
  if (err == ESP_OK)
    err = mcpwm_capture_channel_enable(chan);
  if (err == ESP_OK)
    err = mcpwm_capture_timer_enable(timer);
  if (err == ESP_OK)
    err = mcpwm_capture_timer_get_resolution(timer, &this->resolution_hz_);
  if (err == ESP_OK)
    this->ticks_per_us_ = this->resolution_hz_ / 1000000;
  if (err == ESP_OK)
    err = mcpwm_capture_timer_start(timer);
  if (err != ESP_OK)
    ESP_LOGE(TAG, "Capture setup failed: %s", esp_err_to_name(err));
  return err == ESP_OK;
}

bool EdgeSniffer::start_server_() {
  this->server_ = socket::socket_ip_loop_monitored(SOCK_STREAM, 0);
  if (this->server_ == nullptr) {
    ESP_LOGE(TAG, "Could not create socket");
    return false;
  }
  int one = 1;
  this->server_->setsockopt(SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_storage addr;
  socklen_t len = socket::set_sockaddr_any(reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr), this->port_);
  if (len == 0 || this->server_->setblocking(false) != 0 ||
      this->server_->bind(reinterpret_cast<struct sockaddr *>(&addr), len) != 0 || this->server_->listen(1) != 0) {
    ESP_LOGE(TAG, "Could not listen on port %u: errno %d", this->port_, errno);
    return false;
  }
  return true;
}

void EdgeSniffer::loop() {
  this->accept_();
  this->read_client_();
  this->flush_();
  this->decode_();
  this->drain_();
  this->publish_stats_();
}

// drain_() never releases an edge from the ring before this has seen it.
void EdgeSniffer::decode_() {
  uint32_t head = this->head_.load(std::memory_order_acquire);
  if (this->edge_cb_ == nullptr) {
    this->decoded_ = head;
    return;
  }
  for (; this->decoded_ != head; this->decoded_++)
    this->edge_cb_(this->edge_ctx_, this->ring_[this->decoded_ & (RING - 1)]);
  // A stalled capture client must not fill the ring and starve the decoder: it loses edges instead.
  uint32_t waiting = head - this->tail_.load(std::memory_order_relaxed);
  if (waiting > RING / 4 * 3) {
    this->skipped_ += waiting;
    this->tail_.store(head, std::memory_order_release);
  }
}

void EdgeSniffer::accept_() {
  struct sockaddr_storage addr;
  socklen_t len = sizeof(addr);
  auto incoming = this->server_->accept(reinterpret_cast<struct sockaddr *>(&addr), &len);
  if (incoming == nullptr)
    return;
  if (this->client_ != nullptr)
    return;  // one client at a time; the new connection closes as it goes out of scope
  incoming->setblocking(false);
  this->client_ = std::move(incoming);
  this->client_since_ = millis();
  this->authed_ = false;
  this->auth_buf_.clear();
  this->tx_len_ = this->tx_off_ = 0;
}

void EdgeSniffer::read_client_() {
  if (this->client_ == nullptr)
    return;
  uint8_t buf[64];
  ssize_t n = this->client_->read(buf, sizeof(buf));
  if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
    this->close_client_("disconnected");
    return;
  }
  if (this->authed_)
    return;
  for (ssize_t i = 0; i < n; i++) {
    if (buf[i] == '\n') {
      uint8_t diff = this->auth_buf_.size() != this->token_.size();
      for (size_t k = 0; k < this->auth_buf_.size() && k < this->token_.size(); k++)
        diff |= this->auth_buf_[k] ^ this->token_[k];
      if (diff != 0) {
        this->close_client_("wrong token");
        return;
      }
      this->authed_ = true;
      this->seq_ = 0;
      this->last_packet_ms_ = millis();
      ESP_LOGI(TAG, "Capture client connected");
      return;
    }
    this->auth_buf_.push_back(static_cast<char>(buf[i]));
    if (this->auth_buf_.size() > 64) {
      this->close_client_("wrong token");
      return;
    }
  }
  if (millis() - this->client_since_ > AUTH_TIMEOUT_MS)
    this->close_client_("no token");
}

void EdgeSniffer::close_client_(const char *why) {
  ESP_LOGI(TAG, "Capture client closed: %s", why);
  this->client_ = nullptr;
  this->authed_ = false;
  this->tx_len_ = this->tx_off_ = 0;
}

void EdgeSniffer::drain_() {
  // While a packet is waiting on the network, leave edges in the ring.
  if (this->tx_len_ != 0)
    return;
  uint32_t tail = this->tail_.load(std::memory_order_relaxed);
  uint32_t available = this->decoded_ - tail;
  uint32_t now = millis();
  uint32_t since = now - this->last_packet_ms_;
  if (available < MAX_EDGES && !(available > 0 && since >= PACKET_INTERVAL_MS) && since < HEARTBEAT_MS)
    return;

  uint32_t count = available < MAX_EDGES ? available : MAX_EDGES;
  uint8_t *out = this->tx_ + sizeof(PacketHeader);
  for (uint32_t i = 0; i < count; i++) {
    uint32_t word = this->ring_[(tail + i) & (RING - 1)];
    memcpy(out + i * 4, &word, 4);
    if (this->stat_have_last_) {
      uint32_t width = (word & ~1u) - (this->stat_last_word_ & ~1u);
      if (width < this->stat_min_ticks_)
        this->stat_min_ticks_ = width;
    }
    this->stat_last_word_ = word;
    this->stat_have_last_ = true;
  }
  this->tail_.store(tail + count, std::memory_order_release);
  this->stat_edges_ += count;
  this->last_packet_ms_ = now;
  if (!this->authed_)
    return;  // nobody listening: discard, but keep the wiring stats

  PacketHeader header;
  memcpy(header.magic, "SBE1", 4);
  header.seq = this->seq_++;
  header.device_us = static_cast<uint64_t>(esp_timer_get_time());
  header.resolution_hz = this->resolution_hz_;
  header.dropped = this->dropped_.load(std::memory_order_relaxed) + this->skipped_;
  header.count = count;
  memcpy(this->tx_, &header, sizeof(header));
  this->tx_len_ = sizeof(header) + count * 4;
  this->tx_off_ = 0;
  this->flush_();
}

void EdgeSniffer::flush_() {
  if (this->client_ == nullptr || this->tx_len_ == 0)
    return;
  ssize_t n = this->client_->write(this->tx_ + this->tx_off_, this->tx_len_ - this->tx_off_);
  if (n < 0) {
    if (errno != EAGAIN && errno != EWOULDBLOCK)
      this->close_client_("write error");
    return;
  }
  this->tx_off_ += n;
  if (this->tx_off_ == this->tx_len_)
    this->tx_len_ = this->tx_off_ = 0;
}

void EdgeSniffer::publish_stats_() {
  uint32_t elapsed = millis() - this->stat_since_;
  if (elapsed < STATS_MS)
    return;
  float rate = this->stat_edges_ * 1000.0f / elapsed;
  float min_us = this->stat_min_ticks_ == UINT32_MAX ? NAN : this->stat_min_ticks_ * 1e6f / this->resolution_hz_;
  uint32_t dropped = this->dropped_.load(std::memory_order_relaxed);
  ESP_LOGI(TAG, "%.0f edges/s, shortest pulse %.2f us, level now %d, dropped %u", rate, min_us,
           gpio_get_level(static_cast<gpio_num_t>(this->rx_pin_)), (unsigned) dropped);
  if (this->edge_rate_ != nullptr)
    this->edge_rate_->publish_state(rate);
  if (this->shortest_pulse_ != nullptr)
    this->shortest_pulse_->publish_state(min_us);
  if (this->dropped_sensor_ != nullptr)
    this->dropped_sensor_->publish_state(dropped);
  this->stat_edges_ = 0;
  this->stat_min_ticks_ = UINT32_MAX;
  this->stat_since_ = millis();
}

void EdgeSniffer::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Edge sniffer (receive only):\n"
                "  RX pin: GPIO%d\n"
                "  Stream port: %u\n"
                "  Capture resolution: %u Hz",
                this->rx_pin_, this->port_, (unsigned) this->resolution_hz_);
}

}  // namespace esphome::edge_sniffer
