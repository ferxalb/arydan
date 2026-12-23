#include "checked.h"
static uint64_t f0(uint64_t n, uint64_t seed) {
  uint64_t a[1024] = {0}, round = 0;
  while (round < n) {
    uint64_t i = 0, j = 1;
    while (i < 1024) {
      put(a, 1024, i,
          rem(add(add(get(a, 1024, i), mul(i, seed)), round), 1000003));
      i = add(i, 1);
    }
    while (j < 1024) {
      uint64_t here = get(a, 1024, j);
      put(a, 1024, j, rem(add(here, get(a, 1024, sub(j, 1))), 1000003));
      j = add(j, 1);
    }
    round = add(round, 1);
  }
  return get(a, 1024, 1023);
}
int main(void) { return 0; }
