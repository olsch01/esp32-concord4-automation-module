#pragma once
// Receive-only. This component configures one input pin and never drives any pin.

#include <atomic>
#include <memory>
#include <string>

#include "driver/mcpwm_cap.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/socket/socket.h"
#include "esphome/core/component.h"

namespace esphome::edge_sniffer {

// Wire format (little endian). Keep in step with tools/superbus.py.
struct __attribute__((packed)) PacketHeader {
  char magic[4];           // "SBE1"
  uint32_t seq;            // increments per packet
  uint64_t device_us;      // esp_timer at send
  uint32_t resolution_hz;  // capture timer ticks per second
  uint32_t dropped;        // edges lost to a full buffer since boot
  uint32_t count;          // number of uint32 edge words that follow
};
// Edge word: capture ticks with bit 0 replaced by the level AFTER the edge.

class EdgeSniffer : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // Also hand every edge to a decoder on this board, whether or not a capture client is connected.
  using EdgeCallback = void (*)(void *ctx, uint32_t word);
  void set_edge_callback(EdgeCallback cb, void *ctx) {
    this->edge_cb_ = cb;
    this->edge_ctx_ = ctx;
  }
  uint32_t resolution_hz() const { return this->resolution_hz_; }
  // esp_timer time (low 32 bits) of the newest edge, taken from the hardware latch, not from when the ISR ran.
  uint32_t last_edge_us() const { return this->last_edge_us_.load(std::memory_order_acquire); }

  void set_rx_pin(int pin) { this->rx_pin_ = pin; }
  void set_port(uint16_t port) { this->port_ = port; }
  void set_token(const std::string &token) { this->token_ = token; }
  void set_edge_rate(sensor::Sensor *s) { this->edge_rate_ = s; }
  void set_shortest_pulse(sensor::Sensor *s) { this->shortest_pulse_ = s; }
  void set_dropped(sensor::Sensor *s) { this->dropped_sensor_ = s; }

 protected:
  static bool on_edge(mcpwm_cap_channel_handle_t chan, const mcpwm_capture_event_data_t *edata, void *ctx);
  bool start_capture_();
  bool start_server_();
  void accept_();
  void read_client_();
  void decode_();
  void drain_();
  void flush_();
  void close_client_(const char *why);
  void publish_stats_();

  static constexpr uint32_t RING = 16384;  // power of two; about 0.8 s at 19200 edges/s
  static constexpr uint32_t MAX_EDGES = 512;

  uint32_t *ring_{nullptr};
  std::atomic<uint32_t> head_{0};
  std::atomic<uint32_t> tail_{0};
  std::atomic<uint32_t> dropped_{0};
  std::atomic<uint32_t> last_edge_us_{0};
  uint32_t ticks_per_us_{80};
  uint32_t clock_base_{0};  // capture clock minus esp_timer, in ticks
  bool clock_known_{false};

  EdgeCallback edge_cb_{nullptr};
  void *edge_ctx_{nullptr};
  uint32_t decoded_{0};  // ring position; edges before this have been decoded (or there is no decoder)
  uint32_t skipped_{0};  // edges a slow capture client missed; the decoder still got them

  int rx_pin_{-1};
  uint16_t port_{2485};
  std::string token_;
  uint32_t resolution_hz_{0};

  std::unique_ptr<socket::ListenSocket> server_;
  std::unique_ptr<socket::Socket> client_;
  bool authed_{false};
  std::string auth_buf_;
  uint32_t client_since_{0};
  uint8_t tx_[sizeof(PacketHeader) + MAX_EDGES * 4];
  size_t tx_len_{0};
  size_t tx_off_{0};
  uint32_t seq_{0};
  uint32_t last_packet_ms_{0};

  uint32_t stat_edges_{0};
  uint32_t stat_min_ticks_{UINT32_MAX};
  uint32_t stat_last_word_{0};
  bool stat_have_last_{false};
  uint32_t stat_since_{0};

  sensor::Sensor *edge_rate_{nullptr};
  sensor::Sensor *shortest_pulse_{nullptr};
  sensor::Sensor *dropped_sensor_{nullptr};
};

}  // namespace esphome::edge_sniffer
