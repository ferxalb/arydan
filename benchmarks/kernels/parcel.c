#include "checked.h"
/* Two buffers and two numbers travel together, as an owning struct does. */
typedef struct {
  uint64_t *at, n;
} Buffer;
typedef struct {
  uint64_t id, hops;
  Buffer load, seal;
} Parcel;
static Buffer zeroed(uint64_t n) { return (Buffer){take(n), n}; }
static Parcel fresh(uint64_t i) {
  Parcel p = {i, 0, zeroed(64), {0}};
  p.seal = zeroed(8);
  put(p.load.at, p.load.n, rem(i, 64), i);
  return p;
}
static Parcel stamp(Parcel p, uint64_t at, uint64_t value) {
  p.hops = add(p.hops, 1);
  put(p.load.at, p.load.n, at, add(get(p.load.at, p.load.n, at), value));
  return p;
}
static uint64_t f2(uint64_t n, uint64_t seed) {
  uint64_t total = 0, i = 0;
  Parcel held_ = fresh(seed);
  while (i < n) {
    uint64_t at = rem(mul(i, seed), 64);
    held_ = stamp(held_, at, i);
    if (rem(i, 4) == 0) {
      uint64_t left =
          add(add(total, get(held_.load.at, held_.load.n, at)), held_.hops);
      total = rem(add(left, get(held_.seal.at, held_.seal.n, rem(i, 8))),
                  1000000007);
      if (rem(i, 8) == 0) {
        Parcel next = fresh(i);
        give(held_.seal.at);
        give(held_.load.at);
        held_ = next;
      } else {
        Buffer next = zeroed(8);
        give(held_.seal.at);
        held_.seal = next;
        put(held_.seal.at, held_.seal.n, rem(i, 8), i);
      }
    }
    i = add(i, 1);
  }
  total = add(add(total, get(held_.load.at, held_.load.n, 0)), held_.id);
  give(held_.seal.at);
  give(held_.load.at);
  return total;
}
int main(void) { return 0; }
