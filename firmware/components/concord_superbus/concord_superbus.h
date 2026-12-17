#pragma once
// Publishes what the SuperBus decoder sees to Home Assistant. Receive only.

#include <map>
#include <string>
#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/edge_sniffer/edge_sniffer.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "superbus_decoder.h"

namespace esphome::concord_superbus {

class ConcordSuperbus : public Component, public concord::Listener {
 public:
  ConcordSuperbus(edge_sniffer::EdgeSniffer *sniffer, uint8_t partition)
      : sniffer_(sniffer), panel_(this, partition) {}

  void setup() override;
  void loop() override;
  void dump_config() override;
  // After the sniffer, which owns the input pin and the capture clock.
  float get_setup_priority() const override { return setup_priority::LATE; }

  void add_zone(uint16_t number, binary_sensor::BinarySensor *s) { this->zones_.push_back({number, s}); }
  void set_alarm_state(text_sensor::TextSensor *s) { this->alarm_state_ = s; }
  void set_display(text_sensor::TextSensor *s) { this->display_ = s; }
  void set_last_event(text_sensor::TextSensor *s) { this->last_event_ = s; }
  void set_zone_problems(text_sensor::TextSensor *s) { this->zone_problems_ = s; }
  void set_chime(binary_sensor::BinarySensor *s) { this->chime_ = s; }
  void set_bus_online(binary_sensor::BinarySensor *s) { this->bus_online_ = s; }
  void set_unit_problem(binary_sensor::BinarySensor *s) { this->unit_problem_ = s; }

  void on_zone(uint16_t zone, uint8_t bits) override;
  void on_arm(concord::Arm state) override;
  void on_display(const std::string &text) override;
  void on_event(const std::string &text) override;
  void on_chime(bool on) override;
  void on_units(int answering, int expected) override;

 protected:
  struct Zone {
    uint16_t number;
    binary_sensor::BinarySensor *sensor;
  };
  void message_(const uint8_t *data, size_t len, bool reply);
  void go_offline_();
  void publish_problems_();

  edge_sniffer::EdgeSniffer *sniffer_;
  concord::Decoder decoder_;
  concord::Panel panel_;
  std::vector<Zone> zones_;
  std::map<uint16_t, uint8_t> problems_;  // zones with any state beyond open/closed
  uint32_t last_message_ms_{0};
  bool online_{false};

  text_sensor::TextSensor *alarm_state_{nullptr};
  text_sensor::TextSensor *display_{nullptr};
  text_sensor::TextSensor *last_event_{nullptr};
  text_sensor::TextSensor *zone_problems_{nullptr};
  binary_sensor::BinarySensor *chime_{nullptr};
  binary_sensor::BinarySensor *bus_online_{nullptr};
  binary_sensor::BinarySensor *unit_problem_{nullptr};
};

}  // namespace esphome::concord_superbus
