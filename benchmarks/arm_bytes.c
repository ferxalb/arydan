/* The operations on bytes of a library that Erydan made for this host, beside
   the same in C++ (bytes_cpp.cpp). C++ compiles this file too. Both sides are
   functions that no compiler sees into, and a call of the library also makes
   the state of one, which the shortest rows show. Every answer is compared. A
   line of the table has the least time of 9 rounds, the order turned after
   each. */
#include "bytes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __cplusplus
extern "C" {
#endif
uint64_t cpp_find_byte(const uint8_t *, uint64_t, uint8_t, uint64_t);
uint64_t cpp_count_byte(const uint8_t *, uint64_t, uint8_t, uint64_t);
uint64_t cpp_eq_bytes(const uint8_t *, uint64_t, const uint8_t *, uint64_t);
uint64_t cpp_prefix_bytes(const uint8_t *, uint64_t, const uint8_t *, uint64_t);
uint64_t cpp_put_bytes(uint8_t *, uint64_t, uint64_t, const uint8_t *,
                       uint64_t);
#ifdef __cplusplus
}
#endif
enum { FIND, COUNT, EQUAL, PREFIX, PUT, KINDS, MOST = 1 << 20, ROUNDS = 9 };
static uint8_t a[MOST + 64], b[MOST + 64], to[2][MOST + 64];
static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
/* What one side says about n bytes that begin `off` bytes behind a vector. */
static uint64_t ask(int kind, int ery, size_t n, size_t off) {
  const uint8_t *x = a + off, *y = b + off;
  uint64_t r = 0;
  bool is = false;
  EryTrap t = {0, 0, 0, 0};
  if (!ery)
    return kind == FIND     ? cpp_find_byte(x, n, 1, 0)
           : kind == COUNT  ? cpp_count_byte(x, n, 'c', 0)
           : kind == EQUAL  ? cpp_eq_bytes(x, n, y, n)
           : kind == PREFIX ? cpp_prefix_bytes(x, n, y, n)
                            : cpp_put_bytes(to[0], n, 0, x, n);
  if (kind == FIND)
    t = ery_find(x, n, 1, 0, &r);
  else if (kind == COUNT)
    t = ery_count(x, n, 'c', 0, &r);
  else if (kind == EQUAL)
    t = ery_equal(x, n, y, n, &is);
  else if (kind == PREFIX)
    t = ery_prefix(x, n, y, n, &is);
  else
    t = ery_put(to[1], n, 0, x, n, &is);
  if (t.code)
    exit(3);
  return kind < EQUAL ? r : is;
}
int main(void) {
  static const char *const name[KINDS] = {"find, no match", "count", "equal",
                                          "prefix", "put"};
  static const size_t size[] = {0, 7, 16, 33, 64, 256, 4096, 65536, MOST};
  for (size_t k = 0; k < sizeof a; k++)
    a[k] = b[k] = (uint8_t)('a' + k % 26);
  for (int kind = 0; kind < KINDS; kind++)
    for (size_t s = 0; s < sizeof size / sizeof *size; s++) {
      const size_t n = size[s], off = s % 2 ? 3 : 0;
      const uint64_t turns = 1 + 4000000 / (n + 40);
      uint64_t best[2] = {UINT64_MAX, UINT64_MAX}, sum[2] = {0, 0};
      for (int round = 0; round < 2 * ROUNDS; round++) {
        const int side = (round ^ round >> 1) & 1;
        const uint64_t from = now();
        for (uint64_t k = 0; k < turns; k++)
          sum[side] += ask(kind, side, n, off);
        const uint64_t took = now() - from;
        best[side] = took < best[side] ? took : best[side];
      }
      if (sum[0] != sum[1] || (kind == PUT && memcmp(to[0], to[1], n)))
        return 2;
      printf("| %s | %zu | %.2f | %.2f | %.2f |\n", name[kind], n,
             (double)best[0] / (double)turns, (double)best[1] / (double)turns,
             (double)best[1] / (double)(best[0] ? best[0] : 1));
    }
  return 0;
}
