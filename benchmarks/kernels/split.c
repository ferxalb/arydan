#include "checked.h"
static void range(uint64_t low, uint64_t high, uint64_t n) {
  if (low > high || high > n)
    trap("E404");
}
static uint64_t blend(uint64_t *left, uint64_t n, uint64_t *right, uint64_t m,
                      uint64_t salt) {
  uint64_t i = 0;
  while (i < n) {
    uint64_t x = get(left, n, i);
    put(left, n, i, rem(add(add(mul(x, 3), get(right, m, i)), salt), 1000003));
    put(right, m, i, x);
    i = add(i, 1);
  }
  return get(left, n, 0);
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint64_t a[1024] = {0}, total = seed, round = 0;
  while (round < n) {
    uint64_t cut = add(256, rem(round, 256));
    range(0, cut, 1024);
    range(cut, add(cut, cut), 1024);
    total = rem(add(total, blend(a, cut, a + cut, add(cut, cut) - cut, round)),
                1000003);
    range(cut, add(cut, cut), 1024);
    range(0, cut, 1024);
    total = rem(add(total, blend(a + cut, add(cut, cut) - cut, a, cut, total)),
                1000003);
    round = add(round, 1);
  }
  return total;
}
int main(void) { return 0; }
