#include "bus_unit.h"

#include <cstring>

namespace concord {

static constexpr uint8_t ALL = 0xFF;
static constexpr uint8_t NEW_UNIT = 0xFA;
static constexpr uint8_t AUTOMATION = 0x09;
static constexpr uint32_t LISTEN_US = 5000000;    // watch a healthy bus this long before speaking
static constexpr uint32_t LISTEN_MESSAGES = 100;
static constexpr uint32_t SILENT_US = 2000000;    // the panel normally talks every 25 ms
static constexpr uint32_t FORGOTTEN_US = 5000000;  // polls come every 0.6 s
static constexpr uint32_t HEARTBEAT_US = 2000000;
static constexpr uint32_t RETRY_US = 20000000;
static constexpr uint8_t MAX_ANNOUNCE = 40;       // one per roll-call round: about a minute
static constexpr uint8_t MAX_REJOINS = 5;
static constexpr uint8_t MAX_PER_SECOND = 40;
static constexpr uint32_t KEY_SEND_US = 5000000;  // polls come every 0.6 s
static constexpr uint32_t KEY_ACK_US = 2000000;   // the panel took 0.14 s for the Alula's
static constexpr uint32_t KEY_GAP_US = 1000000;   // between clock-setting stages, like a person at a keypad
static constexpr uint32_t KEY_HOLD_US = 5000000;  // for the caller to see program mode

static bool after(uint32_t now, uint32_t then, uint32_t us) { return static_cast<int32_t>(now - then - us) >= 0; }

uint32_t tail_us(uint8_t b) {
  // Start bit 0, data LSB first, even parity, stop bit 1. The last edge is the rise after the last 0.
  uint16_t bits = static_cast<uint16_t>(b) << 1 | (__builtin_popcount(b) & 1) << 9 | 1 << 10;
  int last_zero = 0;
  for (int i = 0; i < 10; i++) {
    if (!(bits >> i & 1))
      last_zero = i;
  }
  return (10 - last_zero) * 1000000u / 19200;
}

void BusUnit::begin(const uint8_t serial[3], uint32_t seed) {
  *this = BusUnit();
  memcpy(this->serial_, serial, 3);
  this->rng_ = seed | 1;
}

void BusUnit::shadow(uint8_t unit) { this->shadow_ = unit; }

void BusUnit::enable(bool on, uint32_t now) {
  this->rejoins = 0;
  this->fault_ = "";
  this->restart_(on ? Join::LISTENING : Join::OFF, now);
}

void BusUnit::restart_(Join state, uint32_t now) {
  this->state_ = state;
  this->unit_ = -1;
  this->heard_ = 0;
  this->since_ = this->last_for_us_ = now;
  this->conflicts_ = this->announced_ = this->tries_ = 0;
  this->round_done_ = this->capable_ = this->status_done_ = this->zones_done_ = this->fresh_ = false;
  this->pending_ = this->unacked_ = Out::NONE;
  if (this->keys_ == Keys::BUSY)
    this->keys_end_(Keys::FAILED);
}

void BusUnit::fail_(const char *why) {
  this->state_ = Join::FAULT;
  this->fault_ = why;
  this->pending_ = Out::NONE;
  if (this->keys_ == Keys::BUSY)
    this->keys_end_(Keys::FAILED);
}

void BusUnit::keys_end_(Keys result) {
  volatile uint8_t *k = &this->key_[0][0];  // volatile, so the wipe isn't optimised away
  for (size_t i = 0; i < sizeof(this->key_); i++)
    k[i] = 0;
  for (auto &n : this->key_n_)
    n = 0;
  this->key_count_ = this->key_stage_ = 0;
  this->hold_at_ = 0xFF;
  this->held_ = false;
  this->key_gap_ = 0;
  this->key_out_ = false;
  if (this->unacked_ == Out::KEYS)
    this->unacked_ = Out::NONE;
  this->keys_ = result;
}

bool BusUnit::press(const uint8_t *keys, size_t n, const uint8_t *then, size_t m, uint32_t now) {
  if (this->state_ != Join::JOINED || !this->capable_ || this->shadow_ >= 0 || this->keys_ == Keys::BUSY)
    return false;
  bool arm = n == 1 && (keys[0] == 2 || keys[0] == 3) && m == 0;
  bool disarm = n == 1 && keys[0] == 1 && m == 4;
  for (size_t i = 0; disarm && i < m; i++)
    disarm = then[i] <= 9;
  if (!arm && !disarm)
    return false;
  memcpy(this->key_[0], keys, n);
  this->key_n_[0] = n;
  if (m != 0)
    memcpy(this->key_[1], then, m);
  this->key_n_[1] = m;
  this->key_count_ = m != 0 ? 2 : 1;
  this->hold_at_ = 0xFF;
  this->held_ = false;
  this->key_gap_ = 0;
  this->key_stage_ = 0;
  this->key_out_ = false;
  this->key_since_ = now;
  this->keys_ = Keys::BUSY;
  return true;
}

bool BusUnit::set_clock(const uint8_t code[4], const uint8_t hhmm[4], const uint8_t mmddyy[6], uint32_t now) {
  if (this->state_ != Join::JOINED || !this->capable_ || this->shadow_ >= 0 || this->keys_ == Keys::BUSY)
    return false;
  bool ok = true;
  for (int i = 0; i < 4; i++)
    ok = ok && code[i] <= 9 && hhmm[i] <= 9;
  for (int i = 0; i < 6; i++)
    ok = ok && mmddyy[i] <= 9;
  const int hour = hhmm[0] * 10 + hhmm[1], minute = hhmm[2] * 10 + hhmm[3];
  const int month = mmddyy[0] * 10 + mmddyy[1], day = mmddyy[2] * 10 + mmddyy[3];
  if (!ok || hour > 23 || minute > 59 || month < 1 || month > 12 || day < 1 || day > 31)
    return false;
  static constexpr uint8_t STAR = 0x0A, HASH = 0x0B, A = 0x2C, B = 0x30;
  const uint8_t nine = 9;
  const uint8_t time[5] = {hhmm[0], hhmm[1], hhmm[2], hhmm[3], HASH};
  const uint8_t date[7] = {mmddyy[0], mmddyy[1], mmddyy[2], mmddyy[3], mmddyy[4], mmddyy[5], HASH};
  const struct {
    const uint8_t *k;
    uint8_t n;
  } stages[STAGES] = {{&nine, 1}, {code, 4}, {&HASH, 1}, {time, 5}, {&B, 1},
                      {date, 7},  {&STAR, 1}, {&A, 1},   {&A, 1},   {&HASH, 1}};
  for (size_t i = 0; i < STAGES; i++) {
    memcpy(this->key_[i], stages[i].k, stages[i].n);
    this->key_n_[i] = stages[i].n;
  }
  this->key_count_ = STAGES;
  this->hold_at_ = 2;  // after the code: only go on once the panel is in program mode
  this->held_ = false;
  this->key_gap_ = KEY_GAP_US;
  this->key_stage_ = 0;
  this->key_out_ = false;
  this->key_since_ = now;
  this->keys_ = Keys::BUSY;
  return true;
}

void BusUnit::resume(uint32_t now) {
  if (this->keys_ == Keys::BUSY && this->held_) {
    this->held_ = false;
    this->key_since_ = now;
  }
}

void BusUnit::refresh() {
  if (this->state_ == Join::JOINED && this->capable_ && this->shadow_ < 0 && this->unacked_ != Out::STATUS) {
    this->status_done_ = false;
    this->tries_ = 0;
  }
}

uint32_t BusUnit::random_() {  // xorshift32: only used to spread replies out
  this->rng_ ^= this->rng_ << 13;
  this->rng_ ^= this->rng_ >> 17;
  this->rng_ ^= this->rng_ << 5;
  return this->rng_;
}

void BusUnit::tick(uint32_t now) {
  if (this->state_ == Join::OFF || this->state_ == Join::FAULT || this->state_ == Join::REFUSED)
    return;
  if (after(now, this->last_byte_, SILENT_US)) {
    // The panel stopped or restarted. Our number may be gone, so listen again before speaking.
    if (this->state_ == Join::JOINED)
      this->restarts++;
    if (this->state_ != Join::LISTENING || this->heard_ != 0)
      this->restart_(Join::LISTENING, now);
    this->since_ = now;
    this->fresh_ = true;
    return;
  }
  if (this->state_ == Join::LISTENING) {
    if (this->heard_ < LISTEN_MESSAGES || !after(now, this->since_, LISTEN_US))
      return;
    if (this->shadow_ >= 0) {
      this->state_ = Join::JOINED;
      this->unit_ = this->shadow_;
      this->capable_ = true;
    } else {
      this->state_ = Join::ANNOUNCING;
    }
    this->last_for_us_ = now;
  } else if (this->state_ == Join::JOINED && this->keys_ == Keys::BUSY &&
             after(now, this->key_since_,
                   this->held_ ? KEY_HOLD_US : this->key_out_ ? KEY_ACK_US : KEY_SEND_US + this->key_gap_)) {
    this->keys_end_(Keys::FAILED);  // never repeated: a second "1" or code could do something else
  } else if (this->state_ == Join::JOINED && after(now, this->last_for_us_, FORGOTTEN_US)) {
    if (++this->rejoins > MAX_REJOINS) {
      this->fail_("the panel keeps dropping us");
    } else {
      this->restart_(Join::LISTENING, now);
    }
  }
}

bool BusUnit::byte(uint8_t b, uint32_t now, Reply *out) {
  // Bytes are stamped back from when the board read them, so after a stall a batch can be stamped
  // a little before the end of the last one. That is no gap at all, never a 71-minute one.
  const int32_t behind = static_cast<int32_t>(now - this->last_byte_);
  if (behind < 0 && behind > -1000000)  // a batch of 64 bytes spans under 40 ms
    now = this->last_byte_;
  uint32_t gap = now - this->last_byte_;
  this->last_byte_ = now;
  if (gap > SILENT_US && this->state_ != Join::OFF && this->state_ != Join::FAULT && this->state_ != Join::REFUSED) {
    if (this->state_ == Join::JOINED)
      this->restarts++;
    this->restart_(Join::LISTENING, now);  // tick() may not have seen the silence
    this->fresh_ = true;
  }
  if (this->len_ != 0 && gap > 3000)
    this->len_ = 0;  // the rest of that message never came
  if (this->len_ == 0)
    this->clean_start_ = gap > 900;
  this->buf_[this->len_++] = b;
  while (this->len_ >= 2) {
    size_t want = this->buf_[1];
    bool good = want >= 4 && want <= MAX_MESSAGE;
    if (good && this->len_ < want)
      return false;
    uint8_t sum = 1;
    for (size_t i = 0; good && i + 1 < want; i++)
      sum += this->buf_[i];
    if (good && this->buf_[want - 1] == sum) {
      // Only a message that began cleanly and ended with this very byte may be answered.
      bool clean = this->clean_start_ && this->len_ == want;
      uint8_t d[MAX_MESSAGE];
      memcpy(d, this->buf_, want);
      this->len_ -= want;
      memmove(this->buf_, this->buf_ + want, this->len_);
      this->clean_start_ = false;
      this->heard_++;
      bool answer = this->message_(d, want, now, out);
      if (!clean || !answer)
        this->pending_ = Out::NONE;
      return clean && answer;
    }
    this->len_--;
    memmove(this->buf_, this->buf_ + 1, this->len_);
    this->clean_start_ = false;
  }
  return false;
}

bool BusUnit::say_(Reply *out, Out kind, uint8_t address, const uint8_t *body, size_t n, bool open_call) {
  out->len = n + 3;
  out->data[0] = address;
  out->data[1] = out->len;
  memcpy(out->data + 2, body, n);
  uint8_t sum = 1;
  for (size_t i = 0; i < n + 2u; i++)
    sum += out->data[i];
  out->data[n + 2] = sum;
  // To us: answer at once, like the keypads. Open calls: pick a random moment, like the Alula, to avoid collisions.
  out->delay_us = open_call ? 1100 + this->random_() % 8000 : 1000;
  out->latest_us = open_call ? 9600 : 2200;
  this->pending_ = kind;
  return true;
}

void BusUnit::sent(uint32_t now) {
  if (after(now, this->second_, 1000000)) {
    this->second_ = now;
    this->this_second_ = 0;
  }
  if (++this->this_second_ > MAX_PER_SECOND) {
    this->fail_("too many replies");
    return;
  }
  switch (this->pending_) {
    case Out::ANNOUNCE:
      this->round_done_ = true;
      if (++this->announced_ >= MAX_ANNOUNCE)
        this->state_ = Join::REFUSED;
      break;
    case Out::CAPABILITIES:
      this->capable_ = true;
      break;
    case Out::HEARTBEAT:
      this->heartbeat_ = now;
      break;
    case Out::KEYS: {
      // Sent: wipe this stage at once and wait for the panel's "got it".
      volatile uint8_t *k = this->key_[this->key_stage_];
      for (size_t i = 0; i < sizeof(this->key_[0]); i++)
        k[i] = 0;
      this->key_out_ = true;
      this->key_since_ = now;
      this->unacked_ = Out::KEYS;
      break;
    }
    case Out::STATUS:
    case Out::ZONES:
      this->unacked_ = this->pending_;
      this->asked_ = now;
      this->tries_++;
      break;
    default:
      break;
  }
  this->pending_ = Out::NONE;
}

bool BusUnit::message_(const uint8_t *d, size_t len, uint32_t now, Reply *out) {
  const uint8_t address = d[0], command = d[2];
  const uint8_t *p = d + 3;
  const size_t n = len - 4;
  // The panel learns new units when it scans the bus at power-up (installation manual, printed p. 30 and 37). After
  // a silence, join the first roll call instead of waiting for the usual 5 s.
  if (this->state_ == Join::LISTENING && this->fresh_ && this->shadow_ < 0 && address == ALL && command == 0x27) {
    this->state_ = Join::ANNOUNCING;
    this->fresh_ = false;
    this->round_done_ = false;
    this->last_for_us_ = now;
    return false;
  }
  if (this->state_ != Join::ANNOUNCING && this->state_ != Join::JOINED)
    return false;

  if (command >= 0x80) {  // a unit talking, not the panel
    if (this->state_ == Join::JOINED && address == this->unit_ && this->shadow_ < 0 && ++this->conflicts_ >= 2)
      this->fail_("another device uses our unit number");
    return false;
  }
  if (address == ALL) {
    // Like the Alula (keypads leave out the last byte).
    const uint8_t announce[5] = {0x8F, this->serial_[0], this->serial_[1], this->serial_[2], 0x00};
    const uint8_t here[4] = {0x82, this->serial_[0], this->serial_[1], this->serial_[2]};
    const uint8_t beat[3] = {0x82, AUTOMATION, 0x01};
    switch (command) {
      case 0x27:  // a new roll-call round begins
        this->round_done_ = false;
        return false;
      case 0x26:
        if (n != 0 || this->round_done_)
          return false;
        if (this->state_ == Join::ANNOUNCING)
          return this->say_(out, Out::ANNOUNCE, NEW_UNIT, announce, 5, true);
        return this->say_(out, Out::SERIAL, this->unit_, here, 4, true);
      case 0x25:
        if (n == 0 && this->capable_ && after(now, this->heartbeat_, HEARTBEAT_US))
          return this->say_(out, Out::HEARTBEAT, this->unit_, beat, 3, true);
        return false;
      case 0x29: {
        if (n != 4 || this->shadow_ >= 0)
          return false;
        bool ours = memcmp(p, this->serial_, 3) == 0;
        if (!ours) {
          if (this->state_ == Join::JOINED && p[3] == this->unit_) {
            this->restarts++;
            this->restart_(Join::LISTENING, now);  // the panel gave our number away
          }
          return false;
        }
        if (p[3] > 15) {
          this->fail_("the panel gave us an odd unit number");
          return false;
        }
        this->state_ = Join::JOINED;
        this->unit_ = p[3];
        this->last_for_us_ = now;
        this->conflicts_ = 0;
        const uint8_t accepted = 0x80;
        return this->say_(out, Out::ASSIGNED, this->unit_, &accepted, 1, false);
      }
      default:
        return false;
    }
  }
  if (this->state_ != Join::JOINED || address != this->unit_)
    return false;
  this->last_for_us_ = now;
  return this->panel_to_us_(d, n, now, out);
}

bool BusUnit::panel_to_us_(const uint8_t *d, size_t n, uint32_t now, Reply *out) {
  const uint8_t command = d[2];
  const uint8_t *p = d + 3;
  const uint8_t accepted = 0x80, nothing = 0x81;

  if (command == 0x04) {  // "got it"
    if (n == 3)
      this->round_done_ = true;
    if (n == 1 && p[0] == AUTOMATION && this->unacked_ == Out::KEYS) {
      if (this->key_stage_ + 1 < this->key_count_) {
        this->key_stage_++;  // e.g. now the code
        this->key_out_ = false;
        this->key_since_ = now;
        this->held_ = this->key_stage_ == this->hold_at_;
        this->unacked_ = Out::NONE;
      } else {
        this->keys_end_(Keys::DONE);
      }
      return false;
    }
    if (n == 1 && p[0] == AUTOMATION) {
      if (this->unacked_ == Out::STATUS) {
        this->status_done_ = true;
        this->tries_ = 0;
      }
      this->unacked_ = Out::NONE;
    }
    return false;
  }
  if (command == 0x15 && n == 1 && p[0] == ALL) {
    this->polls++;
    if (this->unacked_ == Out::KEYS)
      return this->say_(out, Out::OTHER, this->unit_, &nothing, 1, false);
    if (this->keys_ == Keys::BUSY && !this->key_out_ && !this->held_ && this->capable_ && this->shadow_ < 0 &&
        (this->key_stage_ == 0 || after(now, this->key_since_, this->key_gap_))) {
      const size_t k = this->key_n_[this->key_stage_];
      uint8_t press[7 + STAGE_KEYS] = {0x82, AUTOMATION, 0, static_cast<uint8_t>(k + 3), 0x40, 0x01, 0x00};  // partition 1, area 0
      memcpy(press + 7, this->key_[this->key_stage_], k);
      bool said = this->say_(out, Out::KEYS, this->unit_, press, 7 + k, false);
      volatile uint8_t *v = press;
      for (size_t i = 0; i < sizeof(press); i++)
        v[i] = 0;
      return said;
    }
    if (this->capable_ && this->shadow_ < 0 && this->tries_ < 5) {
      const uint8_t status[5] = {0x82, AUTOMATION, 0, 1, 0x20};
      const uint8_t zones[6] = {0x82, AUTOMATION, 0, 2, 0x02, 0x03};
      if (!this->status_done_)
        return this->say_(out, Out::STATUS, this->unit_, status, 5, false);
      // The panel sends the zone list, then "end of list". Ask again if that never came.
      if (!this->zones_done_ && (this->unacked_ == Out::ZONES || this->tries_ == 0 || after(now, this->asked_, RETRY_US)))
        return this->say_(out, Out::ZONES, this->unit_, zones, 6, false);
    }
    return this->say_(out, Out::OTHER, this->unit_, &nothing, 1, false);
  }
  if (command == 0x15 && n == 1 && p[0] == AUTOMATION) {
    const uint8_t beat[3] = {0x82, AUTOMATION, 0x01};
    return this->say_(out, Out::HEARTBEAT, this->unit_, beat, 3, false);
  }
  if (command == 0x02 && n == 1 && p[0] == ALL) {
    const uint8_t can[6] = {0x82, ALL, 0x00, 0x80 >> (AUTOMATION % 8), 0x00, 0x00};
    return this->say_(out, Out::CAPABILITIES, this->unit_, can, 6, false);
  }
  if (command == 0x03 && n == 0) {
    const uint8_t here[4] = {0x82, this->serial_[0], this->serial_[1], this->serial_[2]};
    return this->say_(out, Out::SERIAL, this->unit_, here, 4, false);
  }
  if (command == 0x30 && n >= 3 && p[0] == AUTOMATION && p[1] == n - 2) {
    this->commands++;
    if (p[2] == 0x08 && this->status_done_ && this->tries_ != 0) {
      this->zones_done_ = true;
    } else if (p[2] == 0x20 && (this->status_done_ || this->zones_done_)) {  // "start over"
      this->status_done_ = this->zones_done_ = false;
      this->tries_ = 0;
      this->unacked_ = Out::NONE;
    }
    return this->say_(out, Out::OTHER, this->unit_, &accepted, 1, false);
  }
  this->unknown++;
  this->last_unknown = command;
  return false;
}

}  // namespace concord
