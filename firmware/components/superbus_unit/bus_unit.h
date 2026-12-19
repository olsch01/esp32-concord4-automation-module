#pragma once
// Decides what a SuperBus automation unit should answer, and when. Plain C++ with no ESPHome or hardware code, so
// tests/test_unit.py runs the same file on the Mac. It can't transmit: the caller does that.
// It can ask the panel for status and lists, and press keys for three commands: arm stay (2), arm away (3) and
// disarm (1, then a four-digit code), plus one fixed sequence that sets the panel clock. Nothing else can be pressed:
// no panic keys, bypass, or any other programming.
// Protocol: docs/PROTOCOL.md.

#include <cstddef>
#include <cstdint>

namespace concord {

enum class Join : uint8_t { OFF, LISTENING, ANNOUNCING, JOINED, REFUSED, FAULT };

struct Reply {
  uint8_t data[24];
  uint8_t len;
  uint16_t delay_us;   // start this long after the end of the panel's message...
  uint16_t latest_us;  // ...or not at all once this much time has passed
};

class BusUnit {
 public:
  void begin(const uint8_t serial[3], uint32_t seed);
  // Dry run: behave as if we were this unit, to compare with the real one. Never use it with a transmitter.
  void shadow(uint8_t unit);
  void enable(bool on, uint32_t now);

  // One received byte, with the time it ended. True: `out` is the answer to the message it completed.
  bool byte(uint8_t b, uint32_t now, Reply *out);
  void tick(uint32_t now);  // call at least every 100 ms
  void sent(uint32_t now);  // the last reply went out (if this isn't called, it didn't)

  // Queue key presses: `keys` first, then `then` once the panel has acknowledged them. Only {2}, {3}, or {1} then four
  // digits are accepted. The code is wiped from memory as soon as it has been sent, or on any failure.
  enum class Keys : uint8_t { IDLE, BUSY, DONE, FAILED };
  bool press(const uint8_t *keys, size_t n, const uint8_t *then, size_t m, uint32_t now);
  Keys keys() const { return this->keys_; }

  // Set the panel clock, as a person would at a keypad:
  //   9, master code, [wait for resume()], #, HHMM #, B, MMDDYY #, *, A, A, #
  // From the top of the system menu (TIME AND DATE), # opens the time and B moves to the date; * goes back to
  // TIME AND DATE, and A twice reaches EXIT PROGRAMMING. One stage per poll, a second apart, each acknowledged.
  // After the code it holds until resume() (the caller saw "program mode entry"), or fails after 5 s.
  // Digits are checked: code 0-9, hour < 24, minute < 60, month 1-12, day 1-31.
  bool set_clock(const uint8_t code[4], const uint8_t hhmm[4], const uint8_t mmddyy[6], uint32_t now);
  void resume(uint32_t now);
  bool holding() const { return this->keys_ == Keys::BUSY && this->held_; }
  void refresh();  // ask the panel for its status (and time) again

  Join state() const { return this->state_; }
  const char *fault() const { return this->fault_; }
  int unit() const { return this->state_ == Join::JOINED ? this->unit_ : -1; }
  bool synced() const { return this->status_done_ && this->zones_done_; }

  uint32_t polls{0};      // times the panel polled us
  uint32_t commands{0};   // automation messages accepted
  uint32_t unknown{0};    // messages to us that we didn't answer
  uint32_t rejoins{0};
  uint32_t restarts{0};  // joined, then the bus went silent or our number went to someone else
  uint8_t last_unknown{0};

  static constexpr uint32_t BYTE_US = 599;  // 11 bits and the usual half-bit pause

 protected:
  static constexpr size_t MAX_MESSAGE = 64;
  enum class Out : uint8_t { NONE, ANNOUNCE, ASSIGNED, CAPABILITIES, SERIAL, HEARTBEAT, STATUS, ZONES, KEYS, OTHER };

  bool message_(const uint8_t *d, size_t len, uint32_t now, Reply *out);
  bool panel_to_us_(const uint8_t *d, size_t n, uint32_t now, Reply *out);
  bool say_(Reply *out, Out kind, uint8_t address, const uint8_t *body, size_t n, bool open_call);
  void restart_(Join state, uint32_t now);
  void fail_(const char *why);
  void keys_end_(Keys result);
  uint32_t random_();

  uint8_t serial_[3]{};
  uint32_t rng_{1};
  int shadow_{-1};
  Join state_{Join::OFF};
  const char *fault_{""};
  int unit_{-1};

  uint8_t buf_[MAX_MESSAGE];
  size_t len_{0};
  bool clean_start_{false};  // the buffer began after a pause, so it starts on a message boundary
  uint32_t last_byte_{0};

  uint32_t heard_{0};  // good messages since we began listening
  uint32_t since_{0};
  uint32_t last_for_us_{0};
  uint8_t conflicts_{0};
  uint8_t announced_{0};
  bool fresh_{false};       // the bus came back after a silence: the panel may be starting and scanning
  bool round_done_{false};  // already acknowledged (or announced) in this roll-call round

  Out pending_{Out::NONE};  // what the last reply was
  Out unacked_{Out::NONE};  // request waiting for the panel's "got it"
  bool capable_{false};     // the panel has asked for our capabilities
  bool status_done_{false};
  bool zones_done_{false};
  uint8_t tries_{0};
  uint32_t asked_{0};
  uint32_t heartbeat_{0};
  uint32_t second_{0};
  uint8_t this_second_{0};

  static constexpr size_t STAGES = 10, STAGE_KEYS = 7;
  Keys keys_{Keys::IDLE};
  uint8_t key_[STAGES][STAGE_KEYS]{};
  uint8_t key_n_[STAGES]{};
  uint8_t key_count_{0};
  uint8_t key_stage_{0};
  uint8_t hold_at_{0xFF};   // stage that waits for resume()
  bool held_{false};
  uint32_t key_gap_{0};     // pause before each later stage
  bool key_out_{false};  // the current stage was sent and awaits the panel's "got it"
  uint32_t key_since_{0};
};

// Microseconds from a byte's last edge to the end of its stop bit. Panel bytes have even parity.
uint32_t tail_us(uint8_t b);

}  // namespace concord
