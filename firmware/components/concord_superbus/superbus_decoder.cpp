#include "superbus_decoder.h"

#include <cstdio>

#include "superbus_words.h"

namespace concord {

static constexpr uint32_t BAUD = 19200;
static constexpr uint8_t CHAR_BITS = 11;  // start, 8 data, parity, stop

// ------------------------------------------------------------- edges -> characters
void Decoder::begin(uint32_t ticks_per_second, Callback cb, void *ctx) {
  *this = Decoder();
  this->hz_ = ticks_per_second;
  this->glitch_ = ticks_per_second / 500000;                                  // 2 us
  this->gap_ = static_cast<uint64_t>(ticks_per_second) * CHAR_BITS * 2 / BAUD;  // two character times
  this->cb_ = cb;
  this->ctx_ = ctx;
}

void Decoder::edge(uint32_t word) {
  if (this->have_held_) {
    if ((word & 1) == (this->held_ & 1))
      return;  // repeated level: the opposite edge was missed
    if ((word & ~1u) - (this->held_ & ~1u) < this->glitch_) {
      this->have_held_ = false;  // a pulse this short isn't data: drop both its edges
      return;
    }
    this->step_(this->held_ & ~1u, this->held_ & 1);
  }
  this->held_ = word;
  this->have_held_ = true;
}

void Decoder::finish() {
  if (this->have_held_)
    this->step_(this->held_ & ~1u, this->held_ & 1);
  this->have_held_ = false;
  this->sample_until_(this->start_ + this->hz_ / 100);
  this->parse_(false);
}

void Decoder::step_(uint32_t t, bool level) {
  this->sample_until_(t);
  this->level_ = level;
  if (!this->in_char_ && !level) {
    // Signed: a unit with a fast clock can start its next byte just before this one nominally ends.
    if (this->len_ != 0 && static_cast<int32_t>(t - this->last_end_) > static_cast<int32_t>(this->gap_))
      this->parse_(false);
    this->in_char_ = true;
    this->start_ = t;
    this->sample_ = 0;
    this->bits_ = 0;
  }
}

// Take every mid-bit sample that falls before time t, while the line is still at the old level.
void Decoder::sample_until_(uint32_t t) {
  while (this->in_char_) {
    uint32_t at = (static_cast<uint64_t>(2 * this->sample_ + 1) * this->hz_) / (2 * BAUD);
    if (at >= t - this->start_)
      return;
    if (this->sample_ == 0 && this->level_) {
      this->in_char_ = false;  // too short to be a start bit
      return;
    }
    this->bits_ |= static_cast<uint16_t>(this->level_) << this->sample_;
    if (++this->sample_ < CHAR_BITS)
      continue;
    this->in_char_ = false;
    this->last_end_ = this->start_ + static_cast<uint64_t>(this->hz_) * CHAR_BITS / BAUD;
    uint16_t nine = (this->bits_ >> 1) & 0x1FF;
    this->add_({static_cast<uint8_t>(nine), (__builtin_popcount(nine) & 1) != 0, (this->bits_ >> 10) != 0});
  }
}

// ------------------------------------------------------------- characters -> messages
void Decoder::add_(Char c) {
  if (this->len_ == MAX_MESSAGE)
    this->drop_(1);
  this->buf_[this->len_++] = c;
  this->parse_(true);
}

void Decoder::drop_(size_t n) {
  for (size_t i = n; i < this->len_; i++)
    this->buf_[i - n] = this->buf_[i];
  this->len_ -= n;
}

void Decoder::parse_(bool more_coming) {
  while (this->len_ > 0) {
    if (this->len_ < 2 && more_coming)
      return;
    size_t want = this->len_ < 2 ? 0 : this->buf_[1].value;
    bool good = want >= 4 && want <= MAX_MESSAGE;
    if (good && this->len_ < want) {
      if (more_coming)
        return;
      good = false;
    }
    uint8_t data[MAX_MESSAGE];
    uint8_t sum = 1;
    for (size_t i = 0; good && i < want; i++) {
      const Char &c = this->buf_[i];
      data[i] = c.value;
      good = c.ok && c.odd == this->buf_[0].odd && (i + 1 < want || c.value == sum);
      sum += c.value;
    }
    if (!good) {
      this->stray_bytes++;
      this->drop_(1);
      continue;
    }
    bool reply = this->buf_[0].odd;
    this->drop_(want);
    this->messages++;
    this->cb_(this->ctx_, data, want, reply);
  }
}

// ------------------------------------------------------------- text
std::string token_text(const uint8_t *tokens, size_t n) {
  std::string out;
  for (size_t i = 0; i < n; i++) {
    uint8_t t = tokens[i];
    if (t <= 9) {
      out += static_cast<char>('0' + t);
    } else if (t >= 0x0C && t <= 0x10) {
      out += "#:/?."[t - 0x0C];
    } else if (t >= 0x11 && t <= 0x2A) {
      out += static_cast<char>('A' + t - 0x11);
    } else if (t >= 0x2B && t <= 0x2F) {
      out += " '-_*"[t - 0x2B];
    } else if (t >= WORD_FIRST && t <= WORD_LAST) {
      out += WORDS[t - WORD_FIRST];
      out += ' ';
    } else if (t == 0xF9 || t == 0xFB) {
      while (!out.empty() && out.back() == ' ')
        out.pop_back();
      out += '\n';
    } else if (t == 0xFA) {
      out += ' ';
    } else if (t == 0xFD && !out.empty()) {
      out.pop_back();
    }  // 0xFE only makes the next character blink
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '\n'))
    out.pop_back();
  return out;
}

// ------------------------------------------------------------- panel state
const char *arm_name(Arm a) {
  static const char *const NAMES[] = {"unknown",     "disarmed", "armed_home", "armed_away",
                                      "armed_night", "arming",   "pending",    "triggered"};
  return NAMES[static_cast<uint8_t>(a)];
}

void Panel::reset() {
  this->level_ = Arm::UNKNOWN;
  this->exit_delay_ = this->entry_delay_ = this->alarm_active_ = false;
  this->settle_ = 0;
  this->shown_ = Arm::UNKNOWN;
  this->polled_ = -1;
  for (int i = 0; i < UNITS; i++) {
    this->known_[i] = false;
    this->missed_[i] = 0;
  }
  this->last_answering_ = this->last_expected_ = -1;
}

void Panel::message(const uint8_t *d, size_t len, bool reply) {
  uint8_t unit = d[0], command = d[2];
  if (this->settle_ != 0 && --this->settle_ == 0)
    this->update_arm_();
  const uint8_t *p = d + 3;
  size_t n = len - 4;
  if (reply) {
    if (unit == this->polled_)
      this->answered_(unit);
    this->polled_ = -1;
    return;  // replies carry key presses and the module's own requests: not our business
  }
  if (this->polled_ >= 0) {
    this->poll_(this->polled_);
    this->polled_ = -1;
  }
  if (command == 0x15 && n == 1 && p[0] == 0xFF && unit < UNITS) {
    this->polled_ = unit;
  } else if (command == 0x30 && n >= 3 && p[0] == 0x09 && p[1] == n - 2) {
    this->automation_(p + 2, n - 2);
  } else if (command == 0x24 && unit == 0xFF && n >= 5 && p[3] == 0x4B && p[4] == 0x11) {
    uint16_t mask = p[1] << 8 | p[2];
    if (mask >> (this->partition_ - 1) & 1)
      this->out_->on_display(token_text(p + 5, n - 5));
  }
}

// ---- which units are answering
void Panel::set_own_unit(int unit) {
  this->own_unit_ = unit;
  if (unit < 0 || unit >= UNITS)
    return;  // not joined: if the panel knows our unit, its silence is a real failure and is reported
  // Joined: forget the misses counted while we were silent, since our replies never reach the decoder.
  this->known_[unit] = false;
  this->missed_[unit] = 0;
  this->count_units_();
}

void Panel::poll_(uint8_t unit) {  // a poll went unanswered
  if (unit == this->own_unit_)
    return;
  this->known_[unit] = true;
  if (this->missed_[unit] < MISSES && ++this->missed_[unit] == MISSES)
    this->count_units_();
}

void Panel::answered_(uint8_t unit) {
  bool changed = !this->known_[unit] || this->missed_[unit] >= MISSES;
  this->known_[unit] = true;
  this->missed_[unit] = 0;
  if (changed)
    this->count_units_();
}

void Panel::count_units_() {
  int answering = 0, expected = 0;
  for (int i = 0; i < UNITS; i++) {
    expected += this->known_[i];
    answering += this->known_[i] && this->missed_[i] < MISSES;
  }
  if (answering == this->last_answering_ && expected == this->last_expected_)
    return;
  this->last_answering_ = answering;
  this->last_expected_ = expected;
  this->out_->on_units(answering, expected);
}

// ---- automation messages
void Panel::automation_(const uint8_t *p, size_t n) {
  if (p[0] == 0x22 && p[1] == 0x0E && n == 7) {  // time and date: not per partition
    if (p[2] < 24 && p[3] < 60 && p[4] >= 1 && p[4] <= 12 && p[5] >= 1 && p[5] <= 31 && p[6] < 100)
      this->out_->on_time(p[2], p[3], p[4], p[5], p[6]);
    return;
  }
  if (p[0] == 0x03 && n >= 8 && p[1] == this->partition_) {
    this->out_->on_zone(p[4] << 8 | p[5], p[7]);
  } else if (p[0] == 0x21 && n == 6 && p[1] == this->partition_) {
    this->out_->on_zone(p[3] << 8 | p[4], p[5]);
  } else if (p[0] == 0x22 && n >= 4 && p[2] == this->partition_) {
    if (p[1] == 0x01 && n == 7) {
      static const Arm LEVELS[] = {Arm::UNKNOWN, Arm::DISARMED, Arm::HOME, Arm::AWAY, Arm::NIGHT};
      this->level_ = p[6] < 5 ? LEVELS[p[6]] : Arm::UNKNOWN;
      // The exit delay is announced about half a second after the arming level. Don't flash "armed" in between.
      bool armed = this->level_ == Arm::HOME || this->level_ == Arm::AWAY || this->level_ == Arm::NIGHT;
      this->settle_ = armed && (this->shown_ == Arm::DISARMED || this->shown_ == Arm::UNKNOWN) ? SETTLE : 0;
      if (this->level_ == Arm::DISARMED)
        this->exit_delay_ = this->entry_delay_ = this->alarm_active_ = false;
      this->update_arm_();
    } else if (p[1] == 0x02 && n == 12) {
      this->alarm_(p);
    } else if (p[1] == 0x03 && n == 7) {
      // Bit 6 = exit (else entry), bit 7 = delay ended, bits 5-4 = extended. An extended exit period (240 s here)
      // starts as the normal one ends, but the alarm is armed by then: a door already starts the entry delay.
      bool ended = p[4] & 0x80;
      if (p[4] & 0x40) {
        this->exit_delay_ = !ended && (p[4] & 0x30) == 0;
        this->settle_ = 0;
      } else {
        this->entry_delay_ = !ended;
      }
      this->update_arm_();
    } else if (p[1] == 0x0C && n == 5) {
      this->out_->on_chime(p[4] & 0x01);
    }
  }
}

void Panel::alarm_(const uint8_t *p) {
  uint8_t general = p[8], detail = p[9];
  if (general >= 1 && general <= 3 && silent_alarm(detail))
    return;  // duress or holdup: never show it on a screen the intruder may be looking at
  if (general == 1)
    this->alarm_active_ = true;
  if (general == 2)
    this->alarm_active_ = false;
  this->update_arm_();
  if (general == 17)
    this->out_->on_programming(detail);
  if (general < 1 || (general > 9 && general != 15 && general != 16))
    return;  // openings, tests and settings changes aren't worth an event

  const EventType &type = EVENTS[general];
  std::string text = type.name;
  char tail[40];
  if (detail < type.count && type.detail[detail] != nullptr) {
    text += ": ";
    text += type.detail[detail];
  } else {
    snprintf(tail, sizeof(tail), ": type %u.%u", general, detail);
    text += tail;
  }
  if (p[4] == 2) {
    snprintf(tail, sizeof(tail), ", zone %u", static_cast<unsigned>(p[5] << 16 | p[6] << 8 | p[7]));
    text += tail;
  }
  this->out_->on_event(text);
}

void Panel::update_arm_() {
  Arm now = this->level_;
  if (this->settle_ != 0 && !this->alarm_active_ && !this->entry_delay_ && !this->exit_delay_)
    return;
  if (this->alarm_active_) {
    now = Arm::TRIGGERED;
  } else if (this->entry_delay_) {
    now = Arm::PENDING;
  } else if (this->exit_delay_) {
    now = Arm::ARMING;
  }
  if (now == this->shown_)
    return;
  this->shown_ = now;
  this->out_->on_arm(now);
}

}  // namespace concord
