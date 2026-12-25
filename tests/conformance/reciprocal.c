/* Division by a constant as a multiplication. For narrow widths everything is
   tried: each divisor and dividend, and each multiplier and shift that code
   could claim to divide by. For 64 bits the dividends are those where a
   quotient changes, and random ones. What is right comes from the division of C
   and from long division here, which share nothing with either side. */
#include "backend/check/reciprocal.h"
#include "../differential/run.h"
#include "backend/check/term.h"
#include "backend/native/reciprocal.h"
#include "once.h"
#include <inttypes.h>
#include <stdlib.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static uint64_t seed = 23;
static unsigned below(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1442695040888963407u;
  return (unsigned)(seed >> 33) % n;
}
static uint64_t bits_of(unsigned n) { /* random, of at most n bits */
  uint64_t v = 0;
  for (unsigned k = 0; k < 3; k++) {
    seed = seed * UINT64_C(6364136223846793005) + 1442695040888963407u;
    v = v << 27 ^ seed >> 33;
  }
  return n ? v >> (64 - n) : 0;
}
/* The upper half of x * y, a bit of y at a time. */
static uint64_t high(uint64_t x, uint64_t y) {
  uint64_t r = 0;
  for (unsigned k = 0; k < 64; k++) {
    uint64_t was = r;
    bool carry = false;
    if (y >> k & 1) {
      r += x;
      carry = r < was;
    }
    r = r >> 1 | (uint64_t)carry << 63;
  }
  return r;
}
/* What the two instruction sequences make of x. */
static uint64_t runs(unsigned bits, uint64_t x, uint64_t m, bool extra,
                     unsigned shift) {
  uint64_t h = bits == 64 ? high(x, m) : x * m >> bits;
  return extra         ? (h + ((x - h) >> 1)) >> (shift - 1)
         : shift == 64 ? 0
                       : h >> shift;
}
/* Every divisor and every dividend. */
static void divisors(unsigned bits) {
  uint64_t past = UINT64_C(1) << bits;
  for (uint64_t d = 0; d < past; d++) {
    Reciprocal r;
    bool found = reciprocal(bits, d, &r);
    REQUIRE(found == (d > 2 && d & (d - 1)));
    if (!found)
      continue;
    REQUIRE(r.multiplier < past && r.shift > 0 && r.shift <= bits);
    REQUIRE(reciprocal_divisor(bits, r.multiplier, r.extra, r.shift) == d);
    for (uint64_t x = 0; x < past; x++)
      REQUIRE(runs(bits, x, r.multiplier, r.extra, r.shift) == x / d);
  }
}
/* Every multiplier and shift: what is taken for a division is one. */
static unsigned long taken, refused;
static void multipliers(unsigned bits) {
  uint64_t past = UINT64_C(1) << bits;
  for (uint64_t m = 0; m < past; m++)
    for (unsigned form = 0; form < 2; form++)
      for (unsigned shift = form; shift <= bits + 1; shift++) {
        uint64_t d = reciprocal_divisor(bits, m, form, shift);
        for (uint64_t x = 0; d && x < past; x++)
          REQUIRE(runs(bits, x, m, form, shift) == x / d);
        taken += d != 0;
        refused += !d;
      }
  REQUIRE(!reciprocal_divisor(bits, past, false, 1));
}
/* The dividends that decide: around multiples of d. */
static uint64_t dividend(uint64_t d, unsigned k) {
  uint64_t most = UINT64_MAX / d;
  if (k < 4)
    return UINT64_MAX - k;
  if (k < 8)
    return k - 4;
  uint64_t times = k < 14   ? most - (k - 8) / 3
                   : k < 80 ? most >> (k - 14) / 3 % 64
                            : bits_of(64) % most + 1;
  return times * d + k % 3 - 1;
}
static void agrees(uint64_t d, uint64_t m, bool extra, unsigned shift) {
  for (unsigned k = 0; k < 120; k++) {
    uint64_t x = dividend(d, k);
    REQUIRE(runs(64, x, m, extra, shift) == x / d);
  }
}
/* The terms of the two sequences for one that is named x. */
static Term sequence(Terms *t, Term x, uint64_t m, bool extra, unsigned shift) {
  Term h = t_make(t, T_HIGH, t_constant(t, m), x);
  if (extra) {
    Term half = t_make(t, T_SHR, t_make(t, T_SUB, x, h), t_constant(t, 1));
    h = t_make(t, T_ADD, h, half);
  }
  return t_make(t, T_SHR, h, t_constant(t, shift - extra));
}
static uint64_t term_divides(uint64_t m, bool extra, unsigned shift) {
  static Node node[64];
  static uint32_t bucket[64], list[64];
  static Terms t = {node, bucket, list, 0, 63, 63, false};
  terms_clear(&t);
  Term x = t_name(&t, NAME_VALUE, 0), q = sequence(&t, x, m, extra, shift);
  REQUIRE(q);
  if (t.node[q].kind != T_UDIV)
    return 0;
  REQUIRE(t.node[q].a == x);
  return t.node[t.node[q].b].value;
}
static unsigned long longer;
static void full(uint64_t d) {
  Reciprocal r;
  REQUIRE(reciprocal(64, d, &r) == (d > 2 && d & (d - 1)));
  if (d < 3 || !(d & (d - 1)))
    return;
  longer += r.extra;
  REQUIRE(reciprocal_divisor(64, r.multiplier, r.extra, r.shift) == d);
  REQUIRE(term_divides(r.multiplier, r.extra, r.shift) == d);
  agrees(d, r.multiplier, r.extra, r.shift);
  /* What lies next to it divides by the same number, by another, or by none
     that is known. */
  for (unsigned k = 0; k < 8; k++) {
    static const uint64_t off[8] = {1, UINT64_MAX, 2, UINT64_MAX - 1};
    uint64_t m = r.multiplier + off[k];
    unsigned shift = r.shift + (k == 4) - (k == 5);
    bool extra = r.extra != (k == 6);
    if (k == 7)
      m ^= UINT64_C(1) << below(64);
    if (extra && !shift)
      continue;
    uint64_t by = reciprocal_divisor(64, m, extra, shift);
    if (shift > extra && shift - extra < 64)
      REQUIRE(term_divides(m, extra, shift) == by ||
              /* a power of two is a shift */ (by && !(by & (by - 1))));
    if (by)
      agrees(by, m, extra, shift);
  }
}
#if RUNS_NATIVE
/* The code for / and %, which the witness has accepted. */
static Loaded loaded;
static unsigned long calls;
static void code(const uint64_t *d, unsigned n) {
  static char text[BYTES];
  size_t at = 0;
  for (unsigned k = 0; k < n; k++)
    at += (size_t)snprintf(text + at, sizeof text - at,
                           "fn q%u(x:u64)->u64{x/%" PRIu64 "}"
                           "fn r%u(x:u64)->u64{x%%%" PRIu64 "}"
                           "fn b%u(a:u64,b:u64,c:u64,d:u64,x:u64)->u64{"
                           "wrapping_add(wrapping_mul(x/%" PRIu64
                           ",31),x%%%" PRIu64 ")^a^b^c^d}",
                           k, d[k], k, d[k], k, d[k], d[k]);
  at += (size_t)snprintf(text + at, sizeof text - at, "fn main()->u64{0}");
  Error e;
  Program *p = compile((const unsigned char *)text, at, &e);
  REQUIRE(p);
  Object o;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
  REQUIRE(run_load(&loaded, &o, NULL, 0));
  for (unsigned k = 0; k < n; k++)
    for (unsigned j = 0; j < 120; j++) {
      uint64_t x = dividend(d[k], j), arguments[8] = {x},
               more[8] = {1, 2, 4, 8, x};
      Outcome q = run_call(&loaded, loaded.entry[3 * k], arguments),
              r = run_call(&loaded, loaded.entry[3 * k + 1], arguments),
              b = run_call(&loaded, loaded.entry[3 * k + 2], more);
      REQUIRE(!q.trapped && !r.trapped && !b.trapped && !q.broken &&
              !r.broken && !b.broken);
      REQUIRE(q.value == x / d[k] && r.value == x % d[k]);
      REQUIRE(b.value == ((x / d[k] * 31 + x % d[k]) ^ 15));
      calls += 3;
    }
  free_object(&o);
  release(p);
}
#endif
int main(void) {
  for (unsigned bits = 2; bits <= 11; bits++)
    divisors(bits);
  for (unsigned bits = 2; bits <= 7; bits++)
    multipliers(bits);
  for (unsigned k = 0; k < 20000; k++) {
    uint64_t x = bits_of(k % 65), y = bits_of(k / 65 % 65);
    REQUIRE(upper_product(x, y) == high(x, y));
    REQUIRE(upper_product(~x, ~y) == high(~x, ~y));
  }
  for (uint64_t d = 0; d < 3000; d++)
    full(d);
  for (unsigned k = 1; k < 64; k++)
    for (unsigned n = 0; n < 64; n++) {
      full((UINT64_C(1) << k) + n);
      full((UINT64_C(1) << k) - 1 - n);
      full(UINT64_MAX - (UINT64_C(1) << k) + n);
    }
  for (unsigned k = 0; k < 60000; k++)
    full(bits_of(2 + k % 63));
  REQUIRE(taken > 300 && refused > taken && longer > 5000);
  /* Out of range, and no multiplier at all. */
  REQUIRE(!reciprocal_divisor(1, 1, true, 1));
  REQUIRE(!reciprocal_divisor(65, UINT64_MAX, true, 1));
  REQUIRE(!reciprocal_divisor(64, UINT64_MAX, true, 65));
  REQUIRE(!reciprocal_divisor(64, 0, false, 0));
#if RUNS_NATIVE
  static const uint64_t some[] = {
      3,          5,          6,       7,           9,
      10,         11,         14,      19,          21,
      100,        641,        1000003, 1000000007,  UINT32_MAX,
      4294967291, 4294967297, 6700417, 1u << 31 | 1};
  code(some, sizeof some / sizeof *some);
  for (unsigned round = 0; round < 40; round++) {
    uint64_t d[20];
    for (unsigned k = 0; k < 20; k++)
      d[k] = round % 4 ? bits_of(2 + below(63)) | 1
                       : UINT64_MAX - bits_of(below(63));
    for (unsigned k = 0; k < 20; k++)
      d[k] += d[k] < 3 ? 2 : 0;
    code(d, 20);
  }
  REQUIRE(calls > 250000);
#endif
  return 0;
}
