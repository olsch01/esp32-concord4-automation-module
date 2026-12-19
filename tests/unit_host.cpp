// Runs the board's responder on the Mac. argv: serial (hex), shadow unit or -1.
// stdin lines: "m <end_us> <hex> <sent 0|1>" feeds a message; "t <us>" ticks; "e <us> <0|1>" enables.
// "k <us> <hex> <hex or ->" presses keys and prints "<1|0>".
// Each "m" prints "<hex or -> <delay> <latest> <state> <unit> <synced> <keys> <fault>".
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../firmware/components/superbus_unit/bus_unit.h"

int main(int argc, char **argv) {
  if (argc < 3) return 1;
  unsigned long s = strtoul(argv[1], nullptr, 16);
  uint8_t serial[3] = {uint8_t(s >> 16), uint8_t(s >> 8), uint8_t(s)};
  concord::BusUnit u;
  u.begin(serial, 12345);
  if (atoi(argv[2]) >= 0) u.shadow(atoi(argv[2]));
  char line[512], hex[256];
  unsigned long long t;
  int flag;
  while (fgets(line, sizeof line, stdin)) {
    if (sscanf(line, "t %llu", &t) == 1) { u.tick(uint32_t(t)); continue; }
    if (sscanf(line, "e %llu %d", &t, &flag) == 2) { u.enable(flag, uint32_t(t)); continue; }
    if (sscanf(line, "r %llu", &t) == 1) { u.resume(uint32_t(t)); continue; }
    if (strncmp(line, "f", 1) == 0) { u.refresh(); continue; }
    if (strncmp(line, "q", 1) == 0) { printf("%d\n", u.holding()); fflush(stdout); continue; }
    char c1[16], c2[16], c3[16];
    if (sscanf(line, "c %llu %15s %15s %15s", &t, c1, c2, c3) == 4) {
      uint8_t code[4], hm[4], date[6];
      for (int i = 0; i < 4; i++) { code[i] = c1[i] - '0'; hm[i] = c2[i] - '0'; }
      for (int i = 0; i < 6; i++) date[i] = c3[i] - '0';
      printf("%d\n", u.set_clock(code, hm, date, uint32_t(t)));
      fflush(stdout);
      continue;
    }
    char a[64], b[64];
    if (sscanf(line, "k %llu %63s %63s", &t, a, b) == 3) {
      uint8_t ka[16], kb[16];
      size_t na = strlen(a) / 2, nb = b[0] == '-' ? 0 : strlen(b) / 2;
      for (size_t i = 0; i < na; i++) { unsigned v; sscanf(a + 2 * i, "%2x", &v); ka[i] = v; }
      for (size_t i = 0; i < nb; i++) { unsigned v; sscanf(b + 2 * i, "%2x", &v); kb[i] = v; }
      printf("%d\n", u.press(ka, na, kb, nb, uint32_t(t)));
      fflush(stdout);
      continue;
    }
    if (sscanf(line, "m %llu %255s %d", &t, hex, &flag) != 3) return 2;
    size_t n = strlen(hex) / 2;
    concord::Reply r{};
    bool got = false;
    for (size_t i = 0; i < n; i++) {
      unsigned b;
      sscanf(hex + 2 * i, "%2x", &b);
      got = u.byte(b, uint32_t(t - (n - 1 - i) * concord::BusUnit::BYTE_US), &r);
    }
    if (got) {
      for (int i = 0; i < r.len; i++) printf("%02x", r.data[i]);
      if (flag) u.sent(uint32_t(t + r.delay_us + r.len * concord::BusUnit::BYTE_US));
    } else {
      putchar('-');
    }
    printf(" %d %d %d %d %d %d %s\n", got ? r.delay_us : 0, got ? r.latest_us : 0, int(u.state()), u.unit(), u.synced(),
           int(u.keys()), u.fault());
    fflush(stdout);
  }
}
