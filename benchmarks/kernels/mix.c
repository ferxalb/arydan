#include "checked.h"
static uint64_t f0(uint64_t n, uint64_t seed) {
  uint64_t state = seed, total = 0, i = 0;
  while (i < n) {
    state = rem(add(mul(state, 48271), 1), 2147483647);
    if (rem(state, 2) == 0)
      total = add(total, quo(state, 3));
    else
      total = add(total, rem(state, 1000));
    i = add(i, 1);
  }
  return total;
}
