#include "ed25519.h"
#include "digest64.h"
#include <string.h>
/* A number below 2^256, the lowest word first. In the field it stands for its
   remainder by p = 2^255 - 19, and 2^256 for 38. */
typedef struct {
  uint32_t w[8];
} Number;
static const Number zero = {{0}}, one = {{1}};
static const Number prime = {{0xffffffed, 0xffffffff, 0xffffffff, 0xffffffff,
                              0xffffffff, 0xffffffff, 0xffffffff, 0x7fffffff}};
/* The order of the base point, 2^252 + 27742317777372353535851937790883648493.
 */
static const Number group = {{0x5cf5d3ed, 0x5812631a, 0xa2f79cd6, 0x14def9de, 0,
                              0, 0, 0x10000000}};
static Number read_number(const uint8_t s[32]) {
  Number r = {{0}};
  for (unsigned k = 0; k < 32; k++)
    r.w[k / 4] |= (uint32_t)s[k] << 8 * (k % 4);
  return r;
}
static bool below(const Number *a, const Number *b) {
  for (unsigned k = 8; k--;)
    if (a->w[k] != b->w[k])
      return a->w[k] < b->w[k];
  return false;
}
/* a - b, and whether that is below 0. The result then has 2^256 more. */
static bool take(Number *a, const Number *b) {
  uint64_t borrow = 0;
  for (unsigned k = 0; k < 8; k++) {
    const uint64_t d = (uint64_t)a->w[k] - b->w[k] - borrow;
    a->w[k] = (uint32_t)d;
    borrow = d >> 63;
  }
  return borrow;
}
/* Adds a small number, and gives what goes past 2^256. */
static uint64_t put(Number *a, uint64_t small) {
  for (unsigned k = 0; k < 8; k++) {
    small += a->w[k];
    a->w[k] = (uint32_t)small;
    small >>= 32;
  }
  return small;
}
/* Each round is below 2^256 again unless it began within 38 of it, and then the
   next one ends. */
static void fold(Number *a, uint64_t past) {
  while (past)
    past = put(a, past * 38);
}
static Number add(Number a, Number b) {
  uint64_t carry = 0;
  for (unsigned k = 0; k < 8; k++) {
    carry += (uint64_t)a.w[k] + b.w[k];
    a.w[k] = (uint32_t)carry;
    carry >>= 32;
  }
  fold(&a, carry);
  return a;
}
static Number subtract(Number a, Number b) {
  const Number more = {{38}};
  bool under = take(&a, &b);
  while (under)
    under = take(&a, &more);
  return a;
}
static Number times(Number a, Number b) {
  uint32_t r[16] = {0};
  for (unsigned i = 0; i < 8; i++) {
    uint64_t carry = 0;
    for (unsigned j = 0; j < 8; j++) {
      carry += (uint64_t)a.w[i] * b.w[j] + r[i + j];
      r[i + j] = (uint32_t)carry;
      carry >>= 32;
    }
    r[i + 8] = (uint32_t)carry;
  }
  Number out;
  uint64_t carry = 0;
  for (unsigned k = 0; k < 8; k++) {
    carry += (uint64_t)r[k + 8] * 38 + r[k];
    out.w[k] = (uint32_t)carry;
    carry >>= 32;
  }
  fold(&out, carry);
  return out;
}
/* The remainder itself. */
static Number least(Number a) {
  while (!below(&a, &prime))
    take(&a, &prime);
  return a;
}
static bool same(Number a, Number b) {
  a = least(a);
  b = least(b);
  return !memcmp(&a, &b, sizeof a);
}
/* a to the power 2^bits - less, where less is at most 2^31. */
static Number power(Number a, unsigned bits, uint32_t less) {
  Number e = zero, r = one;
  const Number small = {{less}};
  if (bits < 256)
    e.w[bits / 32] = (uint32_t)1 << bits % 32;
  take(&e, &small);
  for (unsigned k = 256; k--;) {
    r = times(r, r);
    if (e.w[k / 32] >> k % 32 & 1)
      r = times(r, a);
  }
  return r;
}
static Number inverse(Number a) { return power(a, 255, 21); } /* p - 2 */
static Number small(uint32_t n) { return (Number){{n}}; }
/* A point of -x^2 + y^2 = 1 + d x^2 y^2 as X/Z and Y/Z, with T = XY/Z. */
typedef struct {
  Number x, y, z, t;
} Point;
static Number curve(void) { /* d = -121665/121666 */
  return subtract(zero, times(small(121665), inverse(small(121666))));
}
/* This holds for every two points, equal ones too, as d is no square. */
static Point join(const Point *p, const Point *q, const Number *d) {
  const Number a = times(subtract(p->y, p->x), subtract(q->y, q->x)),
               b = times(add(p->y, p->x), add(q->y, q->x)),
               t = times(times(p->t, q->t), *d), c = add(t, t),
               z = times(p->z, q->z), e = subtract(b, a), h = add(b, a),
               f = subtract(add(z, z), c), g = add(add(z, z), c);
  return (Point){times(e, f), times(g, h), times(f, g), times(e, h)};
}
static Point scaled(const Number *by, const Point *p, const Number *d) {
  Point r = {zero, one, one, zero};
  for (unsigned k = 256; k--;) {
    r = join(&r, &r, d);
    if (by->w[k / 32] >> k % 32 & 1)
      r = join(&r, p, d);
  }
  return r;
}
/* The point with this y whose x is odd or not. False if there is none. */
static bool find_point(Number y, bool odd, const Number *d, Point *out) {
  if (!below(&y, &prime))
    return false;
  const Number square = times(y, y);
  const Number xx = times(subtract(square, one),
                          inverse(add(times(*d, square), one)));
  Number x = power(xx, 252, 2); /* (p + 3) / 8 */
  if (!same(times(x, x), xx))
    x = times(x, power(small(2), 253, 5)); /* a root of -1, (p - 1) / 4 */
  if (!same(times(x, x), xx))
    return false;
  x = least(x);
  if (same(x, zero) && odd)
    return false;
  if ((x.w[0] & 1) != odd)
    x = least(subtract(zero, x));
  *out = (Point){x, y, one, times(x, y)};
  return true;
}
/* 512 bits, the lowest byte first, by the order of the group. */
static Number remainder_of(const uint8_t s[64]) {
  Number r = zero;
  for (unsigned k = 512; k--;) {
    uint32_t carry = s[k / 8] >> k % 8 & 1;
    for (unsigned j = 0; j < 8; j++) {
      const uint32_t top = r.w[j] >> 31;
      r.w[j] = r.w[j] << 1 | carry;
      carry = top;
    }
    if (!below(&r, &group))
      take(&r, &group);
  }
  return r;
}
bool ed25519_check(const uint8_t signature[64], const uint8_t key[32],
                   const uint8_t *message, size_t n) {
  uint8_t all[64 + SIGNED_MOST], digest[64];
  const Number d = curve(), s = read_number(signature + 32);
  if (n > SIGNED_MOST || !below(&s, &group))
    return false;
  Number y = read_number(key);
  const bool odd = y.w[7] >> 31;
  y.w[7] &= 0x7fffffff;
  Point a, base;
  if (!find_point(y, odd, &d, &a) ||
      !find_point(least(times(small(4), inverse(small(5)))), false, &d, &base))
    return false;
  memcpy(all, signature, 32);
  memcpy(all + 32, key, 32);
  if (n)
    memcpy(all + 64, message, n);
  sha512(all, 64 + n, digest);
  const Number h = remainder_of(digest);
  /* s B - h A is the first half of the signature, byte for byte. */
  a.x = subtract(zero, a.x);
  a.t = subtract(zero, a.t);
  const Point left = scaled(&s, &base, &d), right = scaled(&h, &a, &d),
              r = join(&left, &right, &d);
  const Number z = inverse(r.z), x = least(times(r.x, z));
  Number made = least(times(r.y, z));
  made.w[7] |= (x.w[0] & 1) << 31;
  const Number given = read_number(signature);
  return !memcmp(&made, &given, sizeof made);
}
