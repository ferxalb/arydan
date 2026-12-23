#include "checked.h"
static uint64_t pass(const uint64_t *xs, uint64_t n, uint64_t salt) {
  uint64_t total = salt, i = 0;
  while (i < n) {
    total = rem(add(total, get(xs, n, i)), 1000000007);
    i = add(i, 1);
  }
  return total;
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint64_t *data = take(65536), i = 0, total = 0, round = 0;
  while (i < 65536) {
    put(data, 65536, i, rem(mul(i, seed), 1009));
    i = add(i, 1);
  }
  while (round < n) {
    total = pass(data, 65536, total);
    round = add(round, 1);
  }
  give(data);
  return total;
}
int main(void) { return 0; }
