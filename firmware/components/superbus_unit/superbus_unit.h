#pragma once
// Hardware side of the responder: a UART on the bus and a high-priority task, because the panel gives up on a silent
// unit after about 7 ms. What to say is decided in bus_unit.cpp.
// In a dry run nothing is transmitted and no pin is driven: it only measures when it would have answered.

#include <atomic>
#include <string>

#include "bus_unit.h"
#include "esphome/components/concord_superbus/concord_superbus.h"
#include "esphome/components/edge_sniffer/edge_sniffer.h"
#include "esphome/components/alarm_control_panel/alarm_control_panel.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/text/text.h"
#include "esphome/components/time/real_time_clock.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace esphome::superbus_unit {

class SuperbusUnit;

class JoinSwitch : public switch_::Switch {
 public:
  explicit JoinSwitch(SuperbusUnit *parent) : parent_(parent) {}

 protected:
  void write_state(bool state) override;
  SuperbusUnit *parent_;
};

// The alarm as Home Assistant sees it: the panel's arming state, and three commands.
class SuperbusAlarm : public alarm_control_panel::AlarmControlPanel {
 public:
  explicit SuperbusAlarm(SuperbusUnit *parent) : parent_(parent) {}
  uint32_t get_supported_features() const override {
    return alarm_control_panel::ACP_FEAT_ARM_HOME | alarm_control_panel::ACP_FEAT_ARM_AWAY;
  }
  bool get_requires_code() const override { return true; }          // to disarm
  bool get_requires_code_to_arm() const override { return false; }  // quick arm is on

 protected:
  void control(const alarm_control_panel::AlarmControlPanelCall &call) override;
  SuperbusUnit *parent_;
};

// The master code for setting the clock. Held in memory for two minutes at most, never shown or stored.
class ClockCode : public text::Text {
 public:
  explicit ClockCode(SuperbusUnit *parent) : parent_(parent) {}

 protected:
  void control(const std::string &value) override;
  SuperbusUnit *parent_;
};

class SetClockButton : public button::Button {
 public:
  explicit SetClockButton(SuperbusUnit *parent) : parent_(parent) {}

 protected:
  void press_action() override;
  SuperbusUnit *parent_;
};

class SuperbusUnit : public Component {
 public:
  SuperbusUnit(edge_sniffer::EdgeSniffer *sniffer, concord_superbus::ConcordSuperbus *decoder)
      : sniffer_(sniffer), decoder_(decoder) {}

  void setup() override;
  void loop() override;
  void dump_config() override;
  void on_shutdown() override { this->want_ = false; }
  float get_setup_priority() const override { return setup_priority::LATE; }  // after the sniffer sets up the input

  void set_rx_pin(int pin) { this->rx_pin_ = pin; }
  void set_output_pins(int tx, int enable) {
    this->tx_pin_ = tx;
    this->enable_pin_ = enable;
  }
  void set_shadow_unit(int unit) { this->shadow_ = unit; }
  void set_serial(uint32_t serial) { this->serial_ = serial; }
  void set_join_switch(JoinSwitch *s) { this->join_ = s; }
  void set_status(text_sensor::TextSensor *s) { this->status_ = s; }
  void set_slowest_reply(sensor::Sensor *s) { this->slowest_sensor_ = s; }
  void set_missed_replies(sensor::Sensor *s) { this->missed_sensor_ = s; }
  void set_problem(binary_sensor::BinarySensor *s) { this->problem_ = s; }
  void want(bool on) { this->want_ = on; }
  void set_alarm(SuperbusAlarm *a) { this->alarm_ = a; }
  void set_last_command(text_sensor::TextSensor *s) { this->last_command_ = s; }
  // From the main loop. Takes a copy of the code and wipes it.
  void command(alarm_control_panel::AlarmControlPanelState want, std::string &code);

  void set_clock_entities(ClockCode *code, SetClockButton *button, time::RealTimeClock *clock) {
    this->clock_code_ = code;
    this->clock_button_ = button;
    this->clock_ = clock;
  }
  void take_clock_code(std::string &code);  // wipes `code`
  void set_clock_pressed();

 protected:
  static void task(void *self) { static_cast<SuperbusUnit *>(self)->run_(); }
  void run_();
  void answer_(const concord::Reply &reply, uint32_t end);
  bool transmit_(const concord::Reply &reply);

  edge_sniffer::EdgeSniffer *sniffer_;
  concord_superbus::ConcordSuperbus *decoder_;
  int rx_pin_{-1};
  int tx_pin_{-1};
  int enable_pin_{-1};
  int shadow_{-1};
  uint32_t serial_{0};

  // Owned by the task.
  concord::BusUnit unit_;
  QueueHandle_t events_{nullptr};
  struct Press {
    enum Kind : uint8_t { KEYS, CLOCK, RESUME, REFRESH } kind;
    uint8_t keys[1];
    uint8_t then[4];  // disarm or clock: the code
    uint8_t m;
    uint8_t hhmm[4];
    uint8_t mmddyy[6];
  };
  QueueHandle_t presses_{nullptr};
  std::atomic<uint8_t> keys_{0};  // concord::BusUnit::Keys
  std::atomic<bool> holding_{false};

  // Task to main loop and back.
  std::atomic<bool> want_{false};
  std::atomic<uint8_t> state_{0};
  std::atomic<int> number_{-1};
  std::atomic<bool> synced_{false};
  std::atomic<const char *> fault_{""};
  std::atomic<uint32_t> replies_{0};
  std::atomic<uint32_t> late_{0};       // ready too late to answer
  std::atomic<uint32_t> busy_{0};       // someone else was talking
  std::atomic<uint32_t> slowest_{0};    // slowest direct reply since the last report
  std::atomic<uint32_t> fastest_{UINT32_MAX};
  std::atomic<uint32_t> polls_{0};
  std::atomic<uint32_t> commands_{0};
  std::atomic<uint32_t> unknown_{0};
  std::atomic<uint32_t> rejoins_{0};
  std::atomic<uint32_t> restarts_{0};

  uint32_t report_since_{0};
  std::string shown_;
  JoinSwitch *join_{nullptr};
  text_sensor::TextSensor *status_{nullptr};
  sensor::Sensor *slowest_sensor_{nullptr};
  sensor::Sensor *missed_sensor_{nullptr};
  binary_sensor::BinarySensor *problem_{nullptr};
  SuperbusAlarm *alarm_{nullptr};
  text_sensor::TextSensor *last_command_{nullptr};
  const char *asked_{nullptr};  // the command waiting for the panel's answer
  uint8_t keys_seen_{0};
  void report_command_(const char *text);
  uint32_t joined_or_off_ms_{0};

  // Setting the panel clock, run from the main loop.
  enum class Clock : uint8_t { IDLE, READING, WAITING, ENTERING, LEAVING, CHECKING };
  void clock_loop_();
  void clock_end_(const std::string &text);
  void wipe_clock_code_();
  bool send_(Press &press);  // wipes `press`
  int panel_drift_(const ESPTime &now) const;  // minutes the panel is ahead of `now`
  ClockCode *clock_code_{nullptr};
  SetClockButton *clock_button_{nullptr};
  time::RealTimeClock *clock_{nullptr};
  uint8_t code_[4]{};
  bool have_code_{false};
  uint32_t code_ms_{0};
  Clock clock_step_{Clock::IDLE};
  uint32_t clock_ms_{0};
  uint32_t seen_time_{0};
  uint32_t seen_programming_{0};
  bool entered_{false};
  bool left_{false};
  int drift_{0};
};

}  // namespace esphome::superbus_unit
