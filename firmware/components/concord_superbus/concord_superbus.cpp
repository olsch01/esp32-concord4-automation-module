#include "concord_superbus.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::concord_superbus {

static const char *const TAG = "concord_superbus";
static constexpr uint32_t OFFLINE_MS = 10000;  // the panel normally talks every 25 ms

void ConcordSuperbus::setup() {
  if (this->sniffer_->is_failed() || this->sniffer_->resolution_hz() == 0) {
    this->mark_failed();
    return;
  }
  this->decoder_.begin(
      this->sniffer_->resolution_hz(),
      [](void *ctx, const uint8_t *data, size_t len, bool reply) {
        static_cast<ConcordSuperbus *>(ctx)->message_(data, len, reply);
      },
      this);
  this->go_offline_();  // nothing is known until the panel says so
  this->sniffer_->set_edge_callback(
      [](void *ctx, uint32_t word) { static_cast<ConcordSuperbus *>(ctx)->decoder_.edge(word); }, this);
}

void ConcordSuperbus::loop() {
  if (this->online_ && millis() - this->last_message_ms_ > OFFLINE_MS) {
    ESP_LOGW(TAG, "No valid messages for 10 s; marking everything unknown");
    this->go_offline_();
  }
}

void ConcordSuperbus::message_(const uint8_t *data, size_t len, bool reply) {
  this->last_message_ms_ = millis();
  if (!this->online_) {
    this->online_ = true;
    ESP_LOGI(TAG, "Receiving the SuperBus");
    if (this->bus_online_ != nullptr)
      this->bus_online_->publish_state(true);
  }
  this->panel_.message(data, len, reply);
}

// Old state is worse than none on an alarm: show unknown rather than the last thing we heard.
void ConcordSuperbus::go_offline_() {
  this->online_ = false;
  this->panel_.reset();
  this->problems_.clear();
  for (auto &zone : this->zones_)
    zone.sensor->invalidate_state();
  for (auto *s : {this->chime_, this->unit_problem_}) {
    if (s != nullptr)
      s->invalidate_state();
  }
  for (auto *s : {this->alarm_state_, this->display_, this->zone_problems_}) {
    if (s != nullptr)
      s->publish_state("unknown");
  }
  if (this->bus_online_ != nullptr)
    this->bus_online_->publish_state(false);
}

void ConcordSuperbus::on_zone(uint16_t zone, uint8_t bits) {
  for (auto &z : this->zones_) {
    if (z.number == zone)
      z.sensor->publish_state((bits & (concord::ZONE_OPEN | concord::ZONE_ALARM)) != 0);
  }
  uint8_t other = bits & ~concord::ZONE_OPEN;
  if (other != 0) {
    this->problems_[zone] = other;
  } else {
    this->problems_.erase(zone);
  }
  this->publish_problems_();
}

void ConcordSuperbus::publish_problems_() {
  if (this->zone_problems_ == nullptr)
    return;
  std::string text;
  for (auto &p : this->problems_) {
    if (text.size() > 200) {  // Home Assistant states stop at 255 characters
      text += ", ...";
      break;
    }
    if (!text.empty())
      text += ", ";
    text += "zone " + std::to_string(p.first);
    if (p.second & concord::ZONE_ALARM)
      text += " alarm";
    if (p.second & concord::ZONE_FAULT)
      text += " faulted";
    if (p.second & concord::ZONE_TROUBLE)
      text += " trouble";
    if (p.second & concord::ZONE_BYPASSED)
      text += " bypassed";
  }
  if (text.empty())
    text = "none";
  if (!this->zone_problems_->has_state() || this->zone_problems_->state != text)
    this->zone_problems_->publish_state(text);
}

void ConcordSuperbus::on_arm(concord::Arm state) {
  this->arm_ = state;
  if (this->alarm_state_ != nullptr)
    this->alarm_state_->publish_state(concord::arm_name(state));
}

void ConcordSuperbus::on_display(const std::string &text) {
  if (this->display_ != nullptr && (!this->display_->has_state() || this->display_->state != text))
    this->display_->publish_state(text);
}

void ConcordSuperbus::on_event(const std::string &text) {
  ESP_LOGI(TAG, "%s", text.c_str());
  if (this->last_event_ != nullptr)
    this->last_event_->publish_state(text);
}

void ConcordSuperbus::on_chime(bool on) {
  if (this->chime_ != nullptr)
    this->chime_->publish_state(on);
}

void ConcordSuperbus::on_units(int answering, int expected) {
  ESP_LOGI(TAG, "%d of %d bus units answering", answering, expected);
  if (this->unit_problem_ != nullptr)
    this->unit_problem_->publish_state(answering < expected);
}

void ConcordSuperbus::dump_config() {
  ESP_LOGCONFIG(TAG, "Concord SuperBus (receive only): %u zones", (unsigned) this->zones_.size());
}

}  // namespace esphome::concord_superbus
