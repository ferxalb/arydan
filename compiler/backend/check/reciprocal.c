/* Which division a multiplication stands for. Nothing here knows how such a
   multiplier is chosen: the divisor is found from it, and the bound that makes
   the quotient exact is worked out in full width.

   For x and d below 2^N and a multiplier m, x * m >> N >> s is x / d for every
   x if
     2^(N+s) <= m * d <= 2^(N+s) + 2^s.
   With e = m * d - 2^(N+s) the product is x * 2^(N+s) / d + x * e / d, and the
   second part is below 2^(N+s) / d, since x * e < 2^N * 2^s. That is less than
   what the quotient x / d lacks to the next whole number. The multiplier may
   have one bit more than a word: `extra` says that 2^N is a part of it. */
#include "backend/check/reciprocal.h"
/* A number of three words, the lowest first. Large enough for every product
   here, which stay below 2^130. */
typedef struct {
  uint64_t word[3];
} Wide;
uint64_t upper_product(uint64_t x, uint64_t y) {
  uint64_t low = UINT32_MAX, a = x >> 32, b = x & low, c = y >> 32, d = y & low,
           middle = a * d + (b * d >> 32), other = b * c + (middle & low);
  return a * c + (middle >> 32) + (other >> 32);
}
static Wide sum(Wide a, Wide b) {
  Wide r;
  uint64_t carry = 0;
  for (unsigned k = 0; k < 3; k++) {
    uint64_t part = a.word[k] + carry;
    carry = part < carry;
    r.word[k] = part + b.word[k];
    carry += r.word[k] < part;
  }
  return r;
}
static bool above(Wide a, Wide b) {
  for (unsigned k = 3; k-- > 0;)
    if (a.word[k] != b.word[k])
      return a.word[k] > b.word[k];
  return false;
}
static Wide power(unsigned bit) { /* below 192 */
  Wide r = {{0}};
  r.word[bit / 64] = UINT64_C(1) << bit % 64;
  return r;
}
/* d times the multiplier. */
static Wide multiple(unsigned bits, uint64_t m, bool extra, uint64_t d) {
  Wide r = {{m * d, upper_product(m, d), 0}};
  if (extra) {
    Wide more = {{bits < 64 ? d << bits : 0, bits < 64 ? d >> (64 - bits) : d}};
    r = sum(r, more);
  }
  return r;
}
uint64_t reciprocal_divisor(unsigned bits, uint64_t m, bool extra,
                            unsigned shift) {
  if (bits < 2 || bits > 64 || shift > bits)
    return 0;
  /* Without its top bit a multiplier is not the one for any shift, and with it
     no divisor needs more than shift + 2 bits. */
  if (m > UINT64_MAX >> (64 - bits) || !(extra || m >> (bits - 1)))
    return 0;
  Wide least = power(bits + shift), most = sum(least, power(shift));
  uint64_t d = 0;
  unsigned k = shift + 2 < bits ? shift + 2 : bits;
  if (bits == 64 && shift < 30) {
    /* From the upper half of the multiplier, rounded up, so not too large and
       for a number of this size too small by one or two. */
    uint64_t upper = (m >> 32) + 1 + ((uint64_t)extra << 32);
    d = (UINT64_C(1) << (32 + shift)) / upper;
    for (k = 0; k < 4 && !above(multiple(bits, m, extra, d + 1), most); k++)
      d++;
    k = 0;
  }
  while (k-- > 0) {
    uint64_t more = d | UINT64_C(1) << k;
    if (!above(multiple(bits, m, extra, more), most))
      d = more;
  }
  /* The largest that is not above it. A smaller one would miss by all of m. */
  return above(least, multiple(bits, m, extra, d)) ? 0 : d;
}
