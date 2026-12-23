#include "checked.h"
static uint64_t step(uint64_t *to, uint64_t n, const uint64_t *from, uint64_t m,
                     uint64_t salt) {
  uint64_t last = sub(m, 1), i = 0;
  while (i < last) {
    uint64_t here = mul(get(from, m, i), 3);
    put(to, n, i, rem(add(add(here, get(from, m, add(i, 1))), salt), 1000003));
    i = add(i, 1);
  }
  put(to, n, last, get(from, m, 0));
  return get(to, n, 0);
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint64_t a[1024] = {0}, b[1024] = {0}, total = seed, round = 0;
  while (round < n) {
    total = rem(add(total, step(b, 1024, a, 1024, round)), 1000003);
    total = rem(add(total, step(a, 1024, b, 1024, total)), 1000003);
    round = add(round, 1);
  }
  return total;
}
int main(void) { return 0; }
