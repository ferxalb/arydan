/* The instructions on vectors for arm64_machine.c: 16 bytes at once, compared,
   subtracted, summed or narrowed, and the ways between them and x0 to x30. */
#include "arm64_machine.h"
#include <string.h>
static uint64_t low(const unsigned char *v, unsigned bytes) {
  uint64_t r = 0;
  while (bytes--)
    r = r << 8 | v[bytes];
  return r;
}
static void set(unsigned char *v, uint64_t what) {
  memset(v, 0, 16);
  for (unsigned k = 0; k < 8; k++)
    v[k] = (unsigned char)(what >> 8 * k);
}
bool arm64_vector(uint32_t w, uint64_t x[32], unsigned char v[32][16]) {
  const unsigned d = w & 31, n = w >> 5 & 31, m = w >> 16 & 31;
  unsigned char a[16], b[16];
  memcpy(a, v[n], 16);
  memcpy(b, v[m], 16);
  switch (w & 0xfffffc00) {
  case 0x4e010c00: /* dup v.16b, w */
    memset(v[d], (int)(n == 31 ? 0 : x[n] & 255), 16);
    return true;
  case 0x9e660000: /* fmov x, d */
    if (d != 31)
      x[d] = low(a, 8);
    return true;
  case 0x1e260000: /* fmov w, s */
    if (d != 31)
      x[d] = low(a, 4);
    return true;
  case 0x6e303800: { /* uaddlv h, v.16b */
    uint64_t sum = 0;
    for (unsigned k = 0; k < 16; k++)
      sum += a[k];
    set(v[d], sum);
    return true;
  }
  case 0x6e31a800: { /* uminv b, v.16b */
    unsigned char least = 255;
    for (unsigned k = 0; k < 16; k++)
      least = a[k] < least ? a[k] : least;
    set(v[d], least);
    return true;
  }
  case 0x0f0c8400: { /* shrn v.8b, v.8h, #4 */
    unsigned char r[16] = {0};
    for (unsigned k = 0; k < 8; k++)
      r[k] = (unsigned char)(low(a + 2 * k, 2) >> 4);
    memcpy(v[d], r, 16);
    return true;
  }
  default:
    break;
  }
  if ((w & 0xffffffe0) == 0x6f00e400) { /* movi v.2d, #0 */
    memset(v[d], 0, 16);
    return true;
  }
  const uint32_t three = w & 0xffe0fc00;
  if (three != 0x6e208c00 && three != 0x6e208400)
    return false;
  for (unsigned k = 0; k < 16; k++) /* cmeq and sub, v.16b */
    v[d][k] = (unsigned char)(three == 0x6e208c00 ? (a[k] == b[k] ? 255 : 0)
                                                  : a[k] - b[k]);
  return true;
}
