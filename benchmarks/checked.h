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
