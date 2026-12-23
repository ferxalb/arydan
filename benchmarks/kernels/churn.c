#include "checked.h"
static uint64_t f0(uint64_t n, uint64_t seed) {
  uint64_t total = 0, i = 0;
  while (i < n) {
    uint64_t *b = take(64), at = rem(mul(i, seed), 64);
    put(b, 64, at, i);
    uint64_t left = add(total, get(b, 64, at));
    total = rem(add(left, get(b, 64, sub(63, at))), 1000000007);
    give(b);
    i = add(i, 1);
  }
  return total;
}
int main(void) { return 0; }
