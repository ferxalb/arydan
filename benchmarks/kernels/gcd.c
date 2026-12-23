#include "checked.h"
static uint64_t f0(uint64_t x, uint64_t y) {
  uint64_t a = x, b = y;
  while (b != 0) {
    uint64_t rest = rem(a, b);
    a = b;
    b = rest;
  }
  return a;
}
static uint64_t f1(uint64_t n, uint64_t seed) {
  uint64_t total = 0, i = 1;
  while (i <= n) {
    total = add(total, f0(add(mul(i, seed), 1000003), i));
    i = add(i, 1);
  }
  return total;
}
