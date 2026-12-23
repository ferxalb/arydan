/* The same checks, in the same order, as the Erydan C backend. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
static inline void trap(const char *code) {
  puts(code);
  exit(1);
}
static inline uint64_t add(uint64_t a, uint64_t b) {
  if (UINT64_MAX - a < b)
    trap("E401");
  return a + b;
}
static inline uint64_t sub(uint64_t a, uint64_t b) {
  if (a < b)
    trap("E401");
  return a - b;
}
static inline uint64_t mul(uint64_t a, uint64_t b) {
  if (b != 0 && a > UINT64_MAX / b)
    trap("E401");
  return a * b;
}
static inline uint64_t quo(uint64_t a, uint64_t b) {
  if (b == 0)
    trap("E402");
  return a / b;
}
static inline uint64_t rem(uint64_t a, uint64_t b) {
  if (b == 0)
    trap("E402");
  return a % b;
}
/* NO_BOUNDS removes only the index checks, to measure what they cost. */
static inline uint64_t get(const uint64_t *p, uint64_t n, uint64_t i) {
#ifndef NO_BOUNDS
  if (i >= n)
    trap("E403");
#else
  (void)n;
#endif
  return p[i];
}
static inline void put(uint64_t *p, uint64_t n, uint64_t i, uint64_t v) {
#ifndef NO_BOUNDS
  if (i >= n)
    trap("E403");
#else
  (void)n;
#endif
  p[i] = v;
}
/* One live buffer at a time. The global keeps the allocation observable, as the
   region bookkeeping of the emitted unit does. */
static uint64_t *held;
static inline uint64_t *take(uint64_t n) {
  if (n > (UINT64_C(1) << 20))
    trap("E405");
  held = calloc((size_t)n, sizeof *held);
  if (!held)
    trap("E406");
  return held;
}
static inline void give(uint64_t *p) { free(p); }
