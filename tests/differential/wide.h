/* An oracle for Erydan integer operations that shares no method with the
   compiler: operands become exact sign-and-magnitude integers of 128 bits, the
   operation is done mathematically, and only then is the result compared with
   the range of its type. Values cross the boundary as the 64-bit two's
   complement pattern of the number. */
#ifndef WIDE_H
#define WIDE_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
  bool negative; /* never set for zero */
  uint32_t m[4]; /* magnitude, least significant first */
} Wide;

typedef struct {
  const char *name;
  unsigned bits;
  bool sign;
} Kind;
static const Kind kinds[] = {{"u8", 8, false},   {"u16", 16, false},
                             {"u32", 32, false}, {"u64", 64, false},
                             {"i8", 8, true},    {"i16", 16, true},
                             {"i32", 32, true},  {"i64", 64, true}};
enum { KINDS = 8, U64K = 3 };

typedef enum {
  W_ADD,
  W_SUB,
  W_MUL,
  W_DIV,
  W_REM,
  W_AND,
  W_OR,
  W_XOR,
  W_SHL,
  W_SHR,
  W_WADD,
  W_WSUB,
  W_WMUL,
  W_EQ,
  W_NE,
  W_LT,
  W_LE,
  W_GT,
  W_GE,
  W_NOT,
  W_NEG
} Operation;

static bool w_zero(const Wide *a) {
  return !(a->m[0] | a->m[1] | a->m[2] | a->m[3]);
}
static Wide w_small(uint64_t v) {
  Wide w = {false, {(uint32_t)v, (uint32_t)(v >> 32), 0, 0}};
  return w;
}
static Wide w_negate(Wide a) {
  a.negative = !w_zero(&a) && !a.negative;
  return a;
}
static int w_magnitudes(const Wide *a, const Wide *b) {
  for (int i = 3; i >= 0; i--)
    if (a->m[i] != b->m[i])
      return a->m[i] < b->m[i] ? -1 : 1;
  return 0;
}
static Wide w_add(Wide a, Wide b) {
  Wide r = {false, {0, 0, 0, 0}};
  if (a.negative == b.negative) {
    uint64_t carry = 0;
    for (int i = 0; i < 4; i++) {
      carry += (uint64_t)a.m[i] + b.m[i];
      r.m[i] = (uint32_t)carry;
      carry >>= 32;
    }
    r.negative = a.negative;
  } else {
    if (w_magnitudes(&a, &b) < 0) {
      Wide t = a;
      a = b;
      b = t;
    }
    uint64_t borrow = 0;
    for (int i = 0; i < 4; i++) {
      uint64_t d = (uint64_t)a.m[i] - b.m[i] - borrow;
      r.m[i] = (uint32_t)d;
      borrow = d >> 63;
    }
    r.negative = a.negative;
  }
  if (w_zero(&r))
    r.negative = false;
  return r;
}
static Wide w_mul(Wide a, Wide b) {
  Wide r = {false, {0, 0, 0, 0}};
  for (int i = 0; i < 4; i++) {
    uint64_t carry = 0;
    for (int j = 0; i + j < 4; j++) {
      carry += (uint64_t)a.m[i] * b.m[j] + r.m[i + j];
      r.m[i + j] = (uint32_t)carry;
      carry >>= 32;
    }
  }
  r.negative = a.negative != b.negative && !w_zero(&r);
  return r;
}
/* Long division, one bit at a time. The quotient rounds toward zero and the
   remainder takes the sign of the dividend. The divisor must not be zero. */
static void w_divide(Wide a, Wide b, Wide *quotient, Wide *remainder) {
  Wide q = {false, {0, 0, 0, 0}}, r = {false, {0, 0, 0, 0}}, d = b;
  d.negative = false;
  for (int bit = 127; bit >= 0; bit--) {
    for (int i = 3; i > 0; i--)
      r.m[i] = r.m[i] << 1 | r.m[i - 1] >> 31;
    r.m[0] = r.m[0] << 1 | (a.m[bit / 32] >> (bit % 32) & 1u);
    if (w_magnitudes(&r, &d) >= 0) {
      r = w_add(r, w_negate(d));
      q.m[bit / 32] |= 1u << (bit % 32);
    }
  }
  q.negative = a.negative != b.negative && !w_zero(&q);
  r.negative = a.negative && !w_zero(&r);
  *quotient = q;
  *remainder = r;
}
/* The number a canonical bit pattern of this type denotes. */
static Wide w_value(uint64_t pattern, const Kind *k) {
  if (k->sign && pattern >> 63) {
    Wide w = w_small(~pattern + 1);
    w.negative = true;
    return w;
  }
  return w_small(pattern);
}
/* The canonical pattern of a number that is in range. */
static uint64_t w_pattern(Wide a) {
  uint64_t v = (uint64_t)a.m[1] << 32 | a.m[0];
  return a.negative ? ~v + 1 : v;
}
static Wide w_power(unsigned n) {
  Wide r = w_small(1);
  while (n--)
    r = w_add(r, r);
  return r;
}
static bool w_fits(Wide a, const Kind *k) {
  Wide limit = w_power(k->sign ? k->bits - 1 : k->bits);
  if (a.negative)
    return k->sign && w_magnitudes(&a, &limit) <= 0;
  return w_magnitudes(&a, &limit) < 0;
}
/* Bit i of the two's complement form of a value of this type. */
static unsigned w_bit(Wide a, const Kind *k, unsigned i) {
  if (a.negative)
    a = w_add(a, w_power(k->bits));
  return a.m[i / 32] >> (i % 32) & 1u;
}
/* The value of this type whose low bits are these. */
static Wide w_from_bits(const unsigned char *bit, const Kind *k) {
  Wide r = w_small(0);
  for (unsigned i = k->bits; i-- > 0;) {
    r = w_add(r, r);
    if (bit[i])
      r = w_add(r, w_small(1));
  }
  if (k->sign && bit[k->bits - 1])
    r = w_add(r, w_negate(w_power(k->bits)));
  return r;
}
static Wide w_wrap(Wide a, const Kind *k) {
  Wide q, r, m = w_power(k->bits);
  w_divide(a, m, &q, &r);
  if (r.negative)
    r = w_add(r, m);
  Wide half = w_power(k->bits - 1);
  if (k->sign && w_magnitudes(&r, &half) >= 0)
    r = w_add(r, w_negate(m));
  return r;
}
/* Returns 0 and the result pattern, or the trap code. For shifts y is a u64
   count. Comparisons yield 0 or 1. */
static inline unsigned oracle_apply(Operation op, const Kind *k, uint64_t x,
                                    uint64_t y, uint64_t *out) {
  Wide a = w_value(x, k), b = w_value(y, k), r, q, rest;
  unsigned char bit[64];
  switch (op) {
  case W_ADD:
    r = w_add(a, b);
    break;
  case W_SUB:
    r = w_add(a, w_negate(b));
    break;
  case W_MUL:
    r = w_mul(a, b);
    break;
  case W_DIV:
  case W_REM:
    if (w_zero(&b))
      return 402;
    w_divide(a, b, &q, &rest);
    /* The remainder of an unrepresentable quotient traps with it. */
    if (!w_fits(q, k))
      return 401;
    r = op == W_DIV ? q : rest;
    break;
  case W_NEG:
    r = w_negate(a);
    break;
  case W_AND:
  case W_OR:
  case W_XOR:
  case W_NOT:
    for (unsigned i = 0; i < k->bits; i++) {
      unsigned m = w_bit(a, k, i), n = op == W_NOT ? 0 : w_bit(b, k, i);
      bit[i] = (unsigned char)(op == W_AND   ? m & n
                               : op == W_OR  ? m | n
                               : op == W_XOR ? m ^ n
                                             : !m);
    }
    r = w_from_bits(bit, k);
    break;
  case W_SHL:
    if (y >= k->bits)
      return 408;
    r = w_mul(a, w_power((unsigned)y));
    break;
  case W_SHR:
    if (y >= k->bits)
      return 408;
    /* Division by a power of two, rounded toward negative infinity. */
    w_divide(a, w_power((unsigned)y), &r, &rest);
    if (a.negative && !w_zero(&rest))
      r = w_add(r, w_negate(w_small(1)));
    break;
  case W_WADD:
    r = w_wrap(w_add(a, b), k);
    break;
  case W_WSUB:
    r = w_wrap(w_add(a, w_negate(b)), k);
    break;
  case W_WMUL:
    r = w_wrap(w_mul(a, b), k);
    break;
  default: {
    Wide d = w_add(a, w_negate(b));
    bool less = d.negative, equal = w_zero(&d);
    *out = op == W_EQ   ? equal
           : op == W_NE ? !equal
           : op == W_LT ? less
           : op == W_LE ? less || equal
           : op == W_GT ? !less && !equal
                        : !less;
    return 0;
  }
  }
  if (!w_fits(r, k))
    return 401;
  *out = w_pattern(r);
  return 0;
}
/* Checked conversion between integer types. */
static inline unsigned oracle_cast(const Kind *from, const Kind *to, uint64_t x,
                                   uint64_t *out) {
  Wide a = w_value(x, from);
  if (!w_fits(a, to))
    return 407;
  *out = w_pattern(a);
  return 0;
}
#endif
