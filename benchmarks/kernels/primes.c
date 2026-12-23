#include "checked.h"
#include <stdbool.h>
static bool f0(uint64_t n) {
  if (n < 2)
    return false;
  if (n < 4)
    return true;
  if (rem(n, 2) == 0)
    return false;
  uint64_t d = 3;
  while (d <= quo(n, d)) {
    if (rem(n, d) == 0)
      return false;
    d = add(d, 2);
  }
  return true;
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint64_t x = seed, count = 0;
  while (x < n) {
    if (f0(x) && rem(x, 10) != 5)
      count = add(count, 1);
    x = add(x, 1);
  }
  return count;
}
