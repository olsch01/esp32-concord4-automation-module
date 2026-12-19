// Runs the board's decoder on the Mac. stdin: uint32 ticks per second, then uint32 edge words.
// "messages" prints each message; "events" prints what Home Assistant would be told.
#include <cstdio>
#include <cstring>
#include "../firmware/components/concord_superbus/superbus_decoder.h"

struct Print : concord::Listener {
  void on_zone(uint16_t z, uint8_t b) override { printf("zone %u %u\n", z, b); }
  void on_arm(concord::Arm a) override { printf("arm %s\n", concord::arm_name(a)); }
  void on_display(const std::string &t) override {
    if (t == last) return;
    last = t;
    std::string s = t;
    for (auto &c : s) if (c == '\n') c = '|';
    printf("display %s\n", s.c_str());
  }
  void on_event(const std::string &t) override { printf("event %s\n", t.c_str()); }
  void on_chime(bool on) override { printf("chime %d\n", on); }
  void on_units(int a, int e) override { printf("units %d/%d\n", a, e); }
  void on_time(uint8_t h, uint8_t m, uint8_t mo, uint8_t d, uint8_t y) override {
    printf("time 20%02u-%02u-%02u %02u:%02u\n", y, mo, d, h, m);
  }
  void on_programming(uint8_t d) override { printf("programming %u\n", d); }
  std::string last;
};
struct Ctx { Print out; concord::Panel panel{&out, 1}; bool raw; };

int main(int argc, char **argv) {
  Ctx ctx;
  ctx.raw = argc > 1 && !strcmp(argv[1], "messages");
  uint32_t hz, buf[4096];
  if (fread(&hz, 4, 1, stdin) != 1) return 1;
  concord::Decoder dec;
  dec.begin(hz, [](void *c, const uint8_t *d, size_t n, bool reply) {
    auto *x = static_cast<Ctx *>(c);
    if (!x->raw) return x->panel.message(d, n, reply);
    putchar(reply ? 'r' : 'p');
    for (size_t i = 0; i < n; i++) printf("%02x", d[i]);
    putchar('\n');
  }, &ctx);
  size_t n;
  while ((n = fread(buf, 4, 4096, stdin)) > 0)
    for (size_t i = 0; i < n; i++) dec.edge(buf[i]);
  dec.finish();
  fprintf(stderr, "%u messages, %u stray bytes\n", dec.messages, dec.stray_bytes);
}
