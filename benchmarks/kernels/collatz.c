#include "checked.h"
static uint64_t f0(uint64_t n, uint64_t seed) {
  uint64_t start = seed, longest = 0;
  while (start < n) {
    uint64_t x = start, steps = 0;
    while (x != 1) {
      if (rem(x, 2) == 0)
        x = quo(x, 2);
      else
        x = add(mul(3, x), 1);
      steps = add(steps, 1);
    }
    if (steps > longest)
      longest = steps;
    start = add(start, 1);
  }
  return longest;
}
