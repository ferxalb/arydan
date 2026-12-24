#include "checked.h"
/* A buffer travels with its length, as an owner does. */
typedef struct {
  uint64_t *at, n;
} Buffer;
static Buffer fresh(uint64_t i) {
  Buffer b = {take(64), 64};
  put(b.at, b.n, rem(i, 64), i);
  return b;
}
static Buffer stamp(Buffer b, uint64_t at, uint64_t value) {
  put(b.at, b.n, at, add(get(b.at, b.n, at), value));
  return b;
}
static uint64_t f2(uint64_t n, uint64_t seed) {
  uint64_t total = 0, i = 0;
  Buffer own = fresh(seed);
  while (i < n) {
    uint64_t at = rem(mul(i, seed), 64);
    own = stamp(own, at, i);
    if (rem(i, 4) == 0) {
      uint64_t left = add(total, get(own.at, own.n, at));
      total = rem(add(left, get(own.at, own.n, sub(63, at))), 1000000007);
      Buffer next = fresh(i);
      give(own.at);
      own = next;
    }
    i = add(i, 1);
  }
  total = add(total, get(own.at, own.n, 0));
  give(own.at);
  return total;
}
int main(void) { return 0; }
