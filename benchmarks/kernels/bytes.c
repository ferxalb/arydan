#include "checked.h"
static uint8_t byte_at(const uint8_t *p, uint64_t n, uint64_t i) {
#ifndef NO_BOUNDS
  if (i >= n)
    trap("E403");
#else
  (void)n;
#endif
  return p[i];
}
static void set_byte(uint8_t *p, uint64_t n, uint64_t i, uint8_t v) {
#ifndef NO_BOUNDS
  if (i >= n)
    trap("E403");
#else
  (void)n;
#endif
  p[i] = v;
}
static uint8_t moved(uint8_t c, int by) {
  int v = c + by;
  if (v < 0 || v > UINT8_MAX)
    trap("E401");
  return (uint8_t)v;
}
static uint64_t turn(uint8_t *text, uint64_t n) {
  uint64_t sum = 0, i = 0;
  while (i < n) {
    uint8_t c = byte_at(text, n, i);
    if (c >= 97) {
      if (c <= 122)
        set_byte(text, n, i, moved(c, -32));
    } else if (c >= 65 && c <= 90)
      set_byte(text, n, i, moved(c, 32));
    sum = add(sum, c);
    i = add(i, 1);
  }
  return sum;
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint8_t *text = (uint8_t *)calloc(65536, 1);
  uint64_t i = 0, total = 0, round = 0;
  if (!text)
    trap("E406");
  held = (uint64_t *)(void *)text;
  while (i < 65536) {
    uint64_t v = add(32, rem(mul(i, seed), 95));
    if (v > UINT8_MAX)
      trap("E401");
    set_byte(text, 65536, i, (uint8_t)v);
    i = add(i, 1);
  }
  while (round < n) {
    total = rem(add(total, turn(text, 65536)), 1000000007);
    round = add(round, 1);
  }
  free(text);
  return total;
}
int main(void) { return 0; }
