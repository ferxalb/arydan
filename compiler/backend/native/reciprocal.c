/* The multiplier that divides by a constant, for the generator alone. The
   witness finds the divisor again from it and does not see this. */
#include "backend/native/reciprocal.h"
/* 2^(bits + k) / d, for 2^k below d, by long division. The quotient has at most
   `bits` bits. */
static uint64_t divide(unsigned bits, unsigned k, uint64_t d, uint64_t *rest) {
  uint64_t q = 0, r = UINT64_C(1) << k;
  if (bits == 64 && d <= UINT32_MAX) /* two digits of 32 bits */
    for (unsigned n = 0; n < 2; n++) {
      r <<= 32;
      q = q << 32 | r / d;
      r %= d;
    }
  else
    for (unsigned n = 0; n < bits; n++) {
      bool top = r >> 63;
      r <<= 1;
      q <<= 1;
      if (top || r >= d) {
        r -= d;
        q |= 1;
      }
    }
  *rest = r;
  return q;
}
bool reciprocal(unsigned bits, uint64_t d, Reciprocal *out) {
  if (d < 3 || !(d & (d - 1)))
    return false;
  unsigned k = 0;
  while (k < 63 && UINT64_C(2) << k < d)
    k++;
  uint64_t rest, q = divide(bits, k, d, &rest);
  /* Rounding up costs d - rest, of which 2^k is allowed. */
  if (d - rest <= UINT64_C(1) << k) {
    *out = (Reciprocal){.multiplier = q + 1, .shift = k};
    return true;
  }
  /* One bit more, which always suffices: what is allowed is now 2^(k+1), and
     that is above d. The next digit of the quotient is 0, since the rest is
     below d - 2^k and so below d / 2. The top bit is left out of the number.
   */
  *out = (Reciprocal){.multiplier = (2 * q + 1) & UINT64_MAX >> (64 - bits),
                      .shift = k + 1,
                      .extra = true};
  return true;
}
