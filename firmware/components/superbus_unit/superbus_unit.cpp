#include "superbus_unit.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "hal/uart_ll.h"

namespace esphome::superbus_unit {

static const char *const TAG = "superbus_unit";
static constexpr uart_port_t PORT = UART_NUM_1;
static constexpr uint32_t REPORT_MS = 60000;

static uint32_t now_us() { return static_cast<uint32_t>(esp_timer_get_time()); }

void JoinSwitch::write_state(bool state) {
  this->parent_->want(state);
  this->publish_state(state);
}

void SuperbusUnit::setup() {
#ifdef SUPERBUS_UNIT_TRANSMIT
  // Transmitter off before anything else. Until this runs, the 10k pull-down on EN holds it off.
  auto enable = static_cast<gpio_num_t>(this->enable_pin_);
  gpio_set_level(enable, 0);
  gpio_set_direction(enable, GPIO_MODE_OUTPUT);
  gpio_set_level(enable, 0);
#endif
  if (this->sniffer_->is_failed()) {
    this->mark_failed();
    return;
  }
  if (this->serial_ == 0) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    this->serial_ = mac[3] << 16 | mac[4] << 8 | mac[5];
  }
  const uint8_t serial[3] = {static_cast<uint8_t>(this->serial_ >> 16), static_cast<uint8_t>(this->serial_ >> 8),
                             static_cast<uint8_t>(this->serial_)};
  this->unit_.begin(serial, esp_random());
  if (this->shadow_ >= 0) {
    this->unit_.shadow(this->shadow_);
    this->want_ = true;
  }

  // Units send odd parity. The panel sends even, so its bytes are flagged as parity errors but still arrive, and the
  // checksum protects them.
  uart_config_t cfg = {};
  cfg.baud_rate = 19200;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_ODD;
  cfg.stop_bits = UART_STOP_BITS_1_5;  // the half-bit pause other devices leave between bytes
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  cfg.source_clk = UART_SCLK_DEFAULT;
  this->presses_ = xQueueCreate(2, sizeof(Press));
  esp_err_t err = this->presses_ != nullptr ? ESP_OK : ESP_ERR_NO_MEM;
  if (err == ESP_OK)
    err = uart_driver_install(PORT, 512, 0, 64, &this->events_, 0);
  if (err == ESP_OK)
    err = uart_param_config(PORT, &cfg);
  if (err == ESP_OK)
    uart_ll_discard_error_data(UART_LL_GET_HW(PORT), false);
  if (err == ESP_OK)
    err = uart_set_rx_full_threshold(PORT, 1);
  if (err == ESP_OK) {
    int tx = UART_PIN_NO_CHANGE;
#ifdef SUPERBUS_UNIT_TRANSMIT
    tx = this->tx_pin_;
#endif
    err = uart_set_pin(PORT, tx, this->rx_pin_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  }
  // Above Wi-Fi (23). This chip has one core, so while this task is busy nothing else runs, flash writes included.
  if (err == ESP_OK && xTaskCreate(SuperbusUnit::task, "superbus", 4096, this, configMAX_PRIORITIES - 1, nullptr) != pdPASS)
    err = ESP_ERR_NO_MEM;
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Setup failed: %s", esp_err_to_name(err));
    this->mark_failed();
  }
  this->report_since_ = millis();
  // The switch isn't a component, so apply its saved setting (or the default, on) here.
  if (this->join_ != nullptr && !this->is_failed()) {
    if (this->join_->get_initial_state_with_restore_mode().value_or(false)) {
      this->join_->turn_on();
    } else {
      this->join_->turn_off();
    }
  }
}

// ------------------------------------------------------------- the task: no logging or publishing in here
void SuperbusUnit::run_() {
  bool on = false;
  for (;;) {
    uart_event_t event;
    xQueueReceive(this->events_, &event, pdMS_TO_TICKS(50));
    if (this->want_ != on) {
      on = !on;
      this->unit_.enable(on, now_us());
    }
    Press press;
    while (xQueueReceive(this->presses_, &press, 0) == pdTRUE) {
      bool ok = true;
      switch (press.kind) {
        case Press::KEYS: ok = this->unit_.press(press.keys, 1, press.then, press.m, now_us()); break;
        case Press::CLOCK: ok = this->unit_.set_clock(press.then, press.hhmm, press.mmddyy, now_us()); break;
        case Press::RESUME: this->unit_.resume(now_us()); break;
        case Press::REFRESH: this->unit_.refresh(); break;
      }
      if (!ok)
        this->keys_ = static_cast<uint8_t>(concord::BusUnit::Keys::FAILED) | 0x80;  // refused here
      volatile uint8_t *v = reinterpret_cast<uint8_t *>(&press);
      for (size_t i = 0; i < sizeof(press); i++)
        v[i] = 0;
    }
    uint8_t buf[64];
    int n = uart_read_bytes(PORT, buf, sizeof(buf), 0);
    uint32_t now = now_us();
    for (int i = 0; i < n; i++) {
      concord::Reply reply;
      if (!this->unit_.byte(buf[i], now - (n - 1 - i) * concord::BusUnit::BYTE_US, &reply))
        continue;
      // The edge clock says exactly when this message ended, however late we got here.
      uint32_t end = this->sniffer_->last_edge_us() + concord::tail_us(buf[i]);
      if (i != n - 1 || static_cast<int32_t>(now - end) < -200) {
        this->busy_++;  // something came after it
        continue;
      }
      this->answer_(reply, end);
      break;
    }
    this->unit_.tick(now_us());

    this->state_ = static_cast<uint8_t>(this->unit_.state());
    this->number_ = this->unit_.unit();
    this->synced_ = this->unit_.synced();
    this->fault_ = this->unit_.fault();
    this->polls_ = this->unit_.polls;
    this->commands_ = this->unit_.commands;
    this->unknown_ = this->unit_.unknown;
    this->rejoins_ = this->unit_.rejoins;
    this->restarts_ = this->unit_.restarts;
    if (!(this->keys_ & 0x80) || this->unit_.keys() == concord::BusUnit::Keys::BUSY)
      this->keys_ = static_cast<uint8_t>(this->unit_.keys());
    this->holding_ = this->unit_.holding();
  }
}

void SuperbusUnit::answer_(const concord::Reply &reply, uint32_t end) {
  const uint32_t heard = this->sniffer_->last_edge_us();
  const bool direct = reply.delay_us < 1100;
  // Sleep through most of a long wait; any edge on the line means someone else took the slot.
  for (;;) {
    int32_t left = static_cast<int32_t>(end + reply.delay_us - now_us());
    if (this->sniffer_->last_edge_us() != heard) {
      this->busy_++;
      return;
    }
    if (left <= 0)
      break;
    if (left > 2500) {
      vTaskDelay(1);
    } else {
      esp_rom_delay_us(left < 20 ? left : 20);
    }
  }
  const uint32_t took = now_us() - end;
  if (took > reply.latest_us) {
    this->late_++;
    return;
  }
  if (gpio_get_level(static_cast<gpio_num_t>(this->rx_pin_)) == 0) {
    this->busy_++;
    return;
  }
  if (!this->transmit_(reply))
    return;
  if (direct) {
    if (took > this->slowest_)
      this->slowest_ = took;
    if (took < this->fastest_)
      this->fastest_ = took;
  }
  this->replies_++;
  this->unit_.sent(now_us());
}

bool SuperbusUnit::transmit_(const concord::Reply &reply) {
#ifdef SUPERBUS_UNIT_TRANSMIT
  if (this->shadow_ >= 0 || !this->want_)
    return false;
  const auto enable = static_cast<gpio_num_t>(this->enable_pin_);
  const uint32_t length = reply.len * concord::BusUnit::BYTE_US;
  const uint32_t start = now_us();
  gpio_set_level(enable, 1);
  esp_rom_delay_us(5);
  uart_tx_chars(PORT, reinterpret_cast<const char *>(reply.data), reply.len);
  // Wait here rather than sleep, so that no flash write can start while the transmitter is on. The time limit holds
  // whatever the UART does.
  while (now_us() - start < length - 300)
    esp_rom_delay_us(20);
  while (!uart_ll_is_tx_idle(UART_LL_GET_HW(PORT)) && now_us() - start < length + 1000)
    esp_rom_delay_us(5);
  gpio_set_level(enable, 0);
  uart_flush_input(PORT);  // whatever the receiver made of the switch-over
  xQueueReset(this->events_);
#endif
  return true;
}

// ------------------------------------------------------------- commands
void SuperbusAlarm::control(const alarm_control_panel::AlarmControlPanelCall &call) {
  if (!call.get_state().has_value())
    return;
  std::string code = call.get_code().value_or("");
  this->parent_->command(*call.get_state(), code);
}

void SuperbusUnit::command(alarm_control_panel::AlarmControlPanelState want, std::string &code) {
  using namespace alarm_control_panel;
  Press press{};
  const char *what = nullptr;
  const char *refused = nullptr;
  const concord::Arm now = this->decoder_->arm();
  const bool armed = now == concord::Arm::HOME || now == concord::Arm::AWAY || now == concord::Arm::NIGHT ||
                     now == concord::Arm::ARMING || now == concord::Arm::PENDING || now == concord::Arm::TRIGGERED;
  if (want == ACP_STATE_ARMED_HOME || want == ACP_STATE_ARMED_AWAY) {
    what = want == ACP_STATE_ARMED_HOME ? "Arm stay" : "Arm away";
    press.keys[0] = want == ACP_STATE_ARMED_HOME ? 2 : 3;
    if (now != concord::Arm::DISARMED)
      refused = "the alarm isn't disarmed";
  } else if (want == ACP_STATE_DISARMED) {
    what = "Disarm";
    press.keys[0] = 1;
    press.m = 4;
    bool digits = code.size() == 4;
    for (size_t i = 0; digits && i < 4; i++) {
      digits = code[i] >= '0' && code[i] <= '9';
      press.then[i] = digits ? code[i] - '0' : 0;
    }
    if (!digits)
      refused = "the code must be four digits";
    else if (!armed)
      refused = "the alarm isn't armed";
  } else {
    refused = "only arm stay, arm away and disarm are supported";
  }
  std::fill(code.begin(), code.end(), '\0');
  if (refused == nullptr && static_cast<concord::Join>(this->state_.load()) != concord::Join::JOINED)
    refused = "the board isn't joined to the bus";
  if (refused == nullptr && (this->asked_ != nullptr || this->clock_step_ != Clock::IDLE))
    refused = "another command is still waiting for the panel";
  press.kind = Press::KEYS;
  if (refused == nullptr) {
    this->keys_ = 0;  // forget the last command's result
    if (!this->send_(press))
      refused = "busy";
  }
  volatile uint8_t *v = reinterpret_cast<uint8_t *>(&press);
  for (size_t i = 0; i < sizeof(press); i++)
    v[i] = 0;
  if (refused != nullptr) {
    ESP_LOGW(TAG, "%s refused: %s", what != nullptr ? what : "Command", refused);
    this->report_command_((std::string(what != nullptr ? what : "Command") + " refused: " + refused).c_str());
    if (this->alarm_ != nullptr)
      this->alarm_->publish_state(this->alarm_->get_state());  // put the tablet's control back
    return;
  }
  ESP_LOGI(TAG, "%s: sending to the panel", what);  // never log the code
  this->asked_ = what;
  this->keys_seen_ = 0xFF;
  this->report_command_((std::string(what) + ": sent").c_str());
}

bool SuperbusUnit::send_(Press &press) {
  const bool sent = this->presses_ != nullptr && xQueueSend(this->presses_, &press, 0) == pdTRUE;
  volatile uint8_t *v = reinterpret_cast<uint8_t *>(&press);
  for (size_t i = 0; i < sizeof(press); i++)
    v[i] = 0;
  return sent;
}

// ------------------------------------------------------------- setting the panel clock
// The panel has no "set clock" message, so the board types what a person would (see BusUnit::set_clock), with the
// master code typed in Home Assistant each time. It only does so when the panel is more than a minute off.
static constexpr uint32_t CODE_KEEP_MS = 120000;
static constexpr int LEAD_S = 6;  // from queueing the keys to the panel taking the new time

void ClockCode::control(const std::string &value) {
  std::string copy = value;
  this->parent_->take_clock_code(copy);
}

void SetClockButton::press_action() { this->parent_->set_clock_pressed(); }

void SuperbusUnit::wipe_clock_code_() {
  volatile uint8_t *v = this->code_;
  for (size_t i = 0; i < sizeof(this->code_); i++)
    v[i] = 0;
  this->have_code_ = false;
}

void SuperbusUnit::take_clock_code(std::string &code) {
  bool ok = code.size() == 4;
  for (size_t i = 0; ok && i < 4; i++)
    ok = code[i] >= '0' && code[i] <= '9';
  this->wipe_clock_code_();
  if (ok) {
    for (size_t i = 0; i < 4; i++)
      this->code_[i] = code[i] - '0';
    this->have_code_ = true;
    this->code_ms_ = millis();
  }
  std::fill(code.begin(), code.end(), '\0');
  if (this->clock_code_ != nullptr)
    this->clock_code_->publish_state("");  // never shown, never stored
  this->report_command_(ok ? "Panel clock: code entered, press Set panel clock within 2 minutes"
                           : "Panel clock: the master code must be four digits");
}

void SuperbusUnit::set_clock_pressed() {
  const char *refused = nullptr;
  if (this->clock_step_ != Clock::IDLE) {
    refused = "already setting the clock";
  } else if (!this->have_code_) {
    refused = "type the master code first";
  } else if (this->clock_ == nullptr || !this->clock_->now().is_valid()) {
    refused = "the board doesn't have internet time yet";
  } else if (static_cast<concord::Join>(this->state_.load()) != concord::Join::JOINED || !this->synced_) {
    refused = "the board isn't joined to the bus";
  } else if (this->decoder_->arm() != concord::Arm::DISARMED) {
    refused = "the alarm isn't disarmed";
  } else if (this->asked_ != nullptr) {
    refused = "another command is still waiting for the panel";
  } else {
    const ESPTime t = this->clock_->now();
    const int minute = t.hour * 60 + t.minute;
    if (minute >= 23 * 60 + 57 || minute < 2)
      refused = "too close to midnight, try after 12:02 AM";
  }
  if (refused != nullptr) {
    if (this->clock_step_ == Clock::IDLE && this->have_code_ && strcmp(refused, "the board doesn't have internet time yet") != 0)
      this->wipe_clock_code_();
    ESP_LOGW(TAG, "Set panel clock refused: %s", refused);
    this->report_command_((std::string("Set panel clock refused: ") + refused).c_str());
    return;
  }
  ESP_LOGI(TAG, "Set panel clock: reading the panel's clock");
  this->seen_time_ = this->decoder_->panel_time_count();
  Press refresh{};
  refresh.kind = Press::REFRESH;
  this->send_(refresh);
  this->clock_step_ = Clock::READING;
  this->clock_ms_ = millis();
  this->report_command_("Set panel clock: reading the panel's clock");
}

static int32_t days_from_civil(int y, unsigned m, unsigned d) {  // days since 1970-01-01
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

int SuperbusUnit::panel_drift_(const ESPTime &now) const {
  const auto p = this->decoder_->panel_time();
  const int32_t panel = days_from_civil(2000 + p.year, p.month, p.day) * 1440 + p.hour * 60 + p.minute;
  const int32_t real = days_from_civil(now.year, now.month, now.day_of_month) * 1440 + now.hour * 60 + now.minute;
  return static_cast<int>(panel - real);
}

void SuperbusUnit::clock_end_(const std::string &text) {
  this->wipe_clock_code_();
  this->clock_step_ = Clock::IDLE;
  ESP_LOGI(TAG, "%s", text.c_str());
  this->report_command_(text.c_str());
}

static std::string drift_text(int drift) {
  const int n = drift < 0 ? -drift : drift;
  return std::to_string(n) + (n == 1 ? " minute " : " minutes ") + (drift < 0 ? "slow" : "fast");
}

void SuperbusUnit::clock_loop_() {
  if (this->clock_step_ == Clock::IDLE) {
    if (this->have_code_ && millis() - this->code_ms_ > CODE_KEEP_MS) {
      this->wipe_clock_code_();
      this->report_command_("Panel clock: code forgotten after 2 minutes");
    }
    return;
  }
  const uint32_t waited = millis() - this->clock_ms_;
  const ESPTime now = this->clock_->now();
  const auto pt = this->decoder_->panel_time();
  char panel[16];
  snprintf(panel, sizeof(panel), "%02u:%02u", pt.hour, pt.minute);
  switch (this->clock_step_) {
    case Clock::IDLE:
      break;
    case Clock::READING:
      if (this->decoder_->panel_time_count() != this->seen_time_) {
        this->drift_ = this->panel_drift_(now);
        if (this->drift_ >= -1 && this->drift_ <= 1) {
          char real[16];
          snprintf(real, sizeof(real), "%02u:%02u", now.hour, now.minute);
          this->clock_end_(std::string("Panel clock is right (panel ") + panel + ", internet " + real +
                           "), nothing changed");
          return;
        }
        this->report_command_(("Panel clock is " + drift_text(this->drift_) + ": setting it").c_str());
        this->clock_step_ = Clock::WAITING;
        this->clock_ms_ = millis();
      } else if (waited > 10000) {
        this->clock_end_("Set panel clock: the panel didn't send its time, nothing changed");
      }
      break;
    case Clock::WAITING: {
      // Start a few seconds before a minute begins, so the panel takes the new minute at about its start.
      if (this->decoder_->arm() != concord::Arm::DISARMED) {
        this->clock_end_("Set panel clock stopped: the alarm isn't disarmed, nothing changed");
        return;
      }
      if (waited > 70000) {
        this->clock_end_("Set panel clock: timed out waiting for the minute, nothing changed");
        return;
      }
      if (now.second < 60 - LEAD_S || now.second > 60 - LEAD_S + 2)
        return;
      const ESPTime at = ESPTime::from_epoch_local(now.timestamp - now.second + 60);
      Press press{};
      press.kind = Press::CLOCK;
      memcpy(press.then, this->code_, 4);
      this->wipe_clock_code_();
      const uint8_t year = at.year % 100;
      const uint8_t hhmm[4] = {static_cast<uint8_t>(at.hour / 10), static_cast<uint8_t>(at.hour % 10),
                               static_cast<uint8_t>(at.minute / 10), static_cast<uint8_t>(at.minute % 10)};
      const uint8_t date[6] = {static_cast<uint8_t>(at.month / 10), static_cast<uint8_t>(at.month % 10),
                               static_cast<uint8_t>(at.day_of_month / 10), static_cast<uint8_t>(at.day_of_month % 10),
                               static_cast<uint8_t>(year / 10), static_cast<uint8_t>(year % 10)};
      memcpy(press.hhmm, hhmm, 4);
      memcpy(press.mmddyy, date, 6);
      this->keys_ = 0;
      this->keys_seen_ = 0xFF;
      this->entered_ = this->left_ = false;
      this->seen_programming_ = this->decoder_->programming_count();
      if (!this->send_(press)) {
        this->clock_end_("Set panel clock: busy, nothing changed");
        return;
      }
      ESP_LOGI(TAG, "Set panel clock: entering %02u:%02u %02u/%02u/%02u", at.hour, at.minute, at.month,
               at.day_of_month, year);
      this->report_command_("Set panel clock: entering the new time");
      this->clock_step_ = Clock::ENTERING;
      this->clock_ms_ = millis();
      break;
    }
    case Clock::ENTERING: {
      if (this->decoder_->programming_count() != this->seen_programming_) {
        this->seen_programming_ = this->decoder_->programming_count();
        if (this->decoder_->programming() != 0 && this->entered_)
          this->left_ = true;  // the exit can come before we see the last key acknowledged
        if (this->decoder_->programming() == 0 && !this->entered_) {
          this->entered_ = true;
          Press resume{};
          resume.kind = Press::RESUME;
          this->send_(resume);
        }
      }
      const uint8_t keys = this->keys_;
      if (keys == static_cast<uint8_t>(concord::BusUnit::Keys::BUSY)) {
        this->keys_seen_ = keys;
        if (this->entered_ && this->holding_) {  // in case the resume came before the hold
          Press resume{};
          resume.kind = Press::RESUME;
          this->send_(resume);
        }
      } else if (this->keys_seen_ != 0xFF || (keys & 0x80)) {
        if (keys == static_cast<uint8_t>(concord::BusUnit::Keys::DONE)) {
          this->clock_step_ = Clock::LEAVING;
          this->clock_ms_ = millis();
        } else if (this->entered_) {
          this->clock_end_("Set panel clock stopped partway: a keypad may still show the programming menu. It "
                           "leaves on its own, or press * then A until EXIT PROGRAMMING, then #");
        } else {
          this->clock_end_("Set panel clock: the panel didn't go into program mode (wrong master code?), "
                           "nothing changed");
        }
        return;
      }
      if (waited > 45000)
        this->clock_end_("Set panel clock: timed out, check a keypad");
      break;
    }
    case Clock::LEAVING:
      if (this->left_ ||
          (this->decoder_->programming_count() != this->seen_programming_ && this->decoder_->programming() != 0)) {
        this->seen_time_ = this->decoder_->panel_time_count();
        Press refresh{};
        refresh.kind = Press::REFRESH;
        this->send_(refresh);
        this->clock_step_ = Clock::CHECKING;
        this->clock_ms_ = millis();
      } else if (this->decoder_->programming_count() != this->seen_programming_) {
        this->seen_programming_ = this->decoder_->programming_count();
      } else if (waited > 8000) {
        this->clock_end_("Set panel clock: keys sent, but the panel didn't report leaving program mode; check a keypad");
      }
      break;
    case Clock::CHECKING:
      if (this->decoder_->panel_time_count() != this->seen_time_) {
        const int after = this->panel_drift_(now);
        if (after >= -1 && after <= 1) {
          this->clock_end_("Panel clock set: it was " + drift_text(this->drift_) + ", now reads " + panel);
        } else {
          this->clock_end_(std::string("Panel clock: keys accepted, but it now reads ") + panel + " (" +
                           drift_text(after) + ")");
        }
      } else if (waited > 15000) {
        this->clock_end_("Set panel clock: done, but the panel didn't send its new time to check");
      }
      break;
  }
}

void SuperbusUnit::report_command_(const char *text) {
  if (this->last_command_ != nullptr)
    this->last_command_->publish_state(text);
}

// ------------------------------------------------------------- main loop: reporting
void SuperbusUnit::loop() {
  this->clock_loop_();
  if (this->alarm_ != nullptr) {
    using namespace alarm_control_panel;
    static const AlarmControlPanelState STATES[] = {ACP_STATE_DISARMED,    ACP_STATE_DISARMED,    ACP_STATE_ARMED_HOME,
                                                    ACP_STATE_ARMED_AWAY,  ACP_STATE_ARMED_NIGHT, ACP_STATE_ARMING,
                                                    ACP_STATE_PENDING,     ACP_STATE_TRIGGERED};
    const auto arm = this->decoder_->arm();
    if (arm != concord::Arm::UNKNOWN && this->alarm_->get_state() != STATES[static_cast<int>(arm)])
      this->alarm_->publish_state(STATES[static_cast<int>(arm)]);
  }
  if (this->asked_ != nullptr) {
    const uint8_t keys = this->keys_;
    if (keys == static_cast<uint8_t>(concord::BusUnit::Keys::BUSY)) {
      this->keys_seen_ = keys;
    } else if (this->keys_seen_ != 0xFF || (keys & 0x80)) {
      const bool done = keys == static_cast<uint8_t>(concord::BusUnit::Keys::DONE);
      ESP_LOGI(TAG, "%s: %s", this->asked_, done ? "the panel accepted it" : "no answer from the panel");
      this->report_command_(
          (std::string(this->asked_) + (done ? ": accepted by the panel" : ": no answer from the panel")).c_str());
      this->asked_ = nullptr;
      if (!done && this->alarm_ != nullptr)
        this->alarm_->publish_state(this->alarm_->get_state());
    }
  }

  auto state = static_cast<concord::Join>(this->state_.load());
  const int number = this->number_;
  std::string text;
  switch (state) {
    case concord::Join::OFF: text = "off"; break;
    case concord::Join::LISTENING: text = "listening"; break;
    case concord::Join::ANNOUNCING: text = "asking to join"; break;
    case concord::Join::JOINED:
      text = (this->shadow_ >= 0 ? "dry run as unit " : "joined as unit ") + std::to_string(number);
      if (this->synced_)
        text += ", status received";
      break;
    case concord::Join::REFUSED: text = "no answer from the panel"; break;
    case concord::Join::FAULT: text = std::string("stopped: ") + this->fault_.load(); break;
  }
  if (text != this->shown_) {
    this->shown_ = text;
    ESP_LOGI(TAG, "Bus: %s", text.c_str());
    if (this->shadow_ < 0)
      this->decoder_->set_own_unit(number);
    if (this->status_ != nullptr)
      this->status_->publish_state(text);
    bool stopped = state == concord::Join::REFUSED || state == concord::Join::FAULT;
    if (stopped && this->join_ != nullptr)
      ESP_LOGW(TAG, "Turn Join off and on to try again");
  }
  if (this->problem_ != nullptr) {
    bool fine = state == concord::Join::JOINED || state == concord::Join::OFF;
    if (fine)
      this->joined_or_off_ms_ = millis();
    bool problem = state == concord::Join::FAULT || state == concord::Join::REFUSED ||
                   millis() - this->joined_or_off_ms_ > 30000;
    if (!this->problem_->has_state() || this->problem_->state != problem)
      this->problem_->publish_state(problem);
  }
  if (millis() - this->report_since_ < REPORT_MS)
    return;
  this->report_since_ = millis();
  uint32_t slowest = this->slowest_.exchange(0), fastest = this->fastest_.exchange(UINT32_MAX);
  if (slowest == 0)
    fastest = 0;
  ESP_LOGI(TAG, "%s: %u replies, %u late, %u gave way; direct replies %u to %u us; %u polls, %u commands, %u unknown, %u rejoins, %u restarts",
           this->shadow_ >= 0 ? "Dry run" : "Live", (unsigned) this->replies_.load(), (unsigned) this->late_.load(),
           (unsigned) this->busy_.load(), (unsigned) fastest, (unsigned) slowest, (unsigned) this->polls_.load(),
           (unsigned) this->commands_.load(), (unsigned) this->unknown_.load(), (unsigned) this->rejoins_.load(),
           (unsigned) this->restarts_.load());
  if (this->slowest_sensor_ != nullptr && slowest != 0)
    this->slowest_sensor_->publish_state(slowest);
  if (this->missed_sensor_ != nullptr)
    this->missed_sensor_->publish_state(this->late_.load());
}

void SuperbusUnit::dump_config() {
  ESP_LOGCONFIG(TAG, "SuperBus unit:");
#ifdef SUPERBUS_UNIT_TRANSMIT
  ESP_LOGCONFIG(TAG, "  CAN TRANSMIT: data GPIO%d, enable GPIO%d, only while Join is on", this->tx_pin_, this->enable_pin_);
#else
  ESP_LOGCONFIG(TAG, "  Dry run: imitates unit %d, never transmits", this->shadow_);
#endif
}

}  // namespace esphome::superbus_unit
