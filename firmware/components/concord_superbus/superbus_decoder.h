#pragma once
// SuperBus receive decoder. Plain C++ with no ESPHome or hardware code, so the same file is tested on
// the Mac against real recordings (tests/test_decoder.py). Receive only: nothing here builds messages.
// Protocol: docs/PROTOCOL.md.

#include <cstddef>
#include <cstdint>
#include <string>

namespace concord {

// ------------------------------------------------------------- edges -> messages
class Decoder {
 public:
  using Callback = void (*)(void *ctx, const uint8_t *data, size_t len, bool reply);
  void begin(uint32_t ticks_per_second, Callback cb, void *ctx);
  // Edge word from the capture hardware: time in ticks, with bit 0 = level after the edge.
  void edge(uint32_t word);
  void finish();  // end of a recording: process what is still held back

  uint32_t messages{0};
  uint32_t stray_bytes{0};

 protected:
  static constexpr size_t MAX_MESSAGE = 64;
  struct Char {
    uint8_t value;
    bool odd;
    bool ok;
  };
  void step_(uint32_t t, bool level);
  void sample_until_(uint32_t t);
  void add_(Char c);
  void parse_(bool more_coming);
  void drop_(size_t n);

  Callback cb_{nullptr};
  void *ctx_{nullptr};
  uint32_t hz_{0};
  uint32_t glitch_{0};
  uint32_t gap_{0};

  uint32_t held_{0};  // newest edge, held back until we know it isn't part of a glitch
  bool have_held_{false};
  bool level_{true};
  bool in_char_{false};
  uint32_t start_{0};
  uint32_t last_end_{0};
  uint8_t sample_{0};
  uint16_t bits_{0};
  Char buf_[MAX_MESSAGE];
  size_t len_{0};
};

// ------------------------------------------------------------- messages -> what happened
enum class Arm : uint8_t { UNKNOWN, DISARMED, HOME, AWAY, NIGHT, ARMING, PENDING, TRIGGERED };
const char *arm_name(Arm a);  // Home Assistant's alarm state names

enum ZoneBits : uint8_t { ZONE_OPEN = 1, ZONE_FAULT = 2, ZONE_ALARM = 4, ZONE_TROUBLE = 8, ZONE_BYPASSED = 16 };

class Listener {
 public:
  virtual ~Listener() = default;
  virtual void on_zone(uint16_t zone, uint8_t bits) = 0;
  virtual void on_arm(Arm state) = 0;
  virtual void on_display(const std::string &text) = 0;
  virtual void on_event(const std::string &text) = 0;  // alarm, trouble, bypass
  virtual void on_chime(bool on) = 0;
  virtual void on_units(int answering, int expected) = 0;
  // The panel's clock (24-hour, two-digit year), sent with status and after programming. Whole minutes only.
  virtual void on_time(uint8_t /*hour*/, uint8_t /*minute*/, uint8_t /*month*/, uint8_t /*day*/, uint8_t /*year*/) {}
  // Program mode: 0 = entered, 1 = left with no change, 2 = left with a change.
  virtual void on_programming(uint8_t /*detail*/) {}
};

// Follows one partition. User codes and key presses are deliberately ignored, never stored or reported.
class Panel {
 public:
  Panel(Listener *listener, uint8_t partition) : out_(listener), partition_(partition) {}
  void message(const uint8_t *d, size_t len, bool reply);
  // Our own unit number, or -1. The receiver is off while we transmit, so our replies never show up here.
  void set_own_unit(int unit);
  void reset();  // bus went quiet: everything is unknown again

 protected:
  static constexpr int UNITS = 16;
  static constexpr uint8_t SETTLE = 100;  // messages, about 1.5 s
  static constexpr uint8_t MISSES = 5;  // unanswered polls before a unit counts as missing
  void automation_(const uint8_t *p, size_t n);
  void alarm_(const uint8_t *p);
  void update_arm_();
  void poll_(uint8_t unit);
  void answered_(uint8_t unit);
  void count_units_();

  Listener *out_;
  uint8_t partition_;
  Arm level_{Arm::UNKNOWN};
  uint8_t settle_{0};  // newly armed: wait this many more messages for an exit delay before saying "armed"
  bool exit_delay_{false};
  bool entry_delay_{false};
  bool alarm_active_{false};
  Arm shown_{Arm::UNKNOWN};
  int own_unit_{-1};
  int polled_{-1};
  uint8_t missed_[UNITS]{};
  bool known_[UNITS]{};
  int last_answering_{-1};
  int last_expected_{-1};
};

std::string token_text(const uint8_t *tokens, size_t n);

}  // namespace concord
