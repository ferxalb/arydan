#include "digest64.h"
#include <string.h>
/* Both hashes start from these. */
static const uint64_t start[8] = {
    0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b,
    0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f,
    0x1f83d9abfb41bd6b, 0x5be0cd19137e2179};
static uint64_t turn(uint64_t x, unsigned by) {
  return x >> by | x << (64 - by);
}
static const uint64_t K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f,
    0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019,
    0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242,
    0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2,
    0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235,
    0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3,
    0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275,
    0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
    0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f,
    0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc,
    0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df,
    0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6,
    0x92722c851482353b, 0xa2bfe8a14cf10364, 0xa81a664bbc423001,
    0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218,
    0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
    0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99,
    0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb,
    0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc,
    0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915,
    0xc67178f2e372532b, 0xca273eceea26619c, 0xd186b8c721c0c207,
    0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba,
    0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b,
    0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc,
    0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a,
    0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
static void sha512_block(uint64_t h[8], const uint8_t *p) {
  uint64_t w[80], s[8];
  for (unsigned k = 0; k < 16; k++) {
    w[k] = 0;
    for (unsigned b = 0; b < 8; b++)
      w[k] = w[k] << 8 | p[8 * k + b];
  }
  for (unsigned k = 16; k < 80; k++) {
    const uint64_t a = w[k - 15], b = w[k - 2];
    w[k] = w[k - 16] + (turn(a, 1) ^ turn(a, 8) ^ a >> 7) + w[k - 7] +
           (turn(b, 19) ^ turn(b, 61) ^ b >> 6);
  }
  memcpy(s, h, sizeof s);
  for (unsigned k = 0; k < 80; k++) {
    const uint64_t e = s[4], a = s[0];
    const uint64_t one = s[7] + (turn(e, 14) ^ turn(e, 18) ^ turn(e, 41)) +
                         ((e & s[5]) ^ (~e & s[6])) + K[k] + w[k];
    const uint64_t two = (turn(a, 28) ^ turn(a, 34) ^ turn(a, 39)) +
                         ((a & s[1]) ^ (a & s[2]) ^ (s[1] & s[2]));
    memmove(s + 1, s, 7 * sizeof *s);
    s[4] += one;
    s[0] = one + two;
  }
  for (unsigned k = 0; k < 8; k++)
    h[k] += s[k];
}
void sha512(const uint8_t *bytes, size_t n, uint8_t out[64]) {
  uint64_t h[8];
  uint8_t last[256] = {0};
  memcpy(h, start, sizeof h);
  const size_t rest = n % 128, room = rest < 112 ? 128 : 256;
  for (size_t at = 0; at < n - rest; at += 128)
    sha512_block(h, bytes + at);
  if (rest)
    memcpy(last, bytes + (n - rest), rest);
  last[rest] = 128;
  /* The length in bits has 128 of them, of which size_t fills at most 67. */
  const uint64_t count = n;
  last[room - 9] = (uint8_t)(count >> 61);
  for (unsigned b = 0; b < 8; b++)
    last[room - 1 - b] = (uint8_t)(count << 3 >> 8 * b);
  sha512_block(h, last);
  if (room == 256)
    sha512_block(h, last + 128);
  for (unsigned k = 0; k < 64; k++)
    out[k] = (uint8_t)(h[k / 8] >> (56 - 8 * (k % 8)));
}
static const uint8_t order[10][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
    {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
    {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
    {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0}};
static void mix(uint64_t v[16], unsigned a, unsigned b, unsigned c, unsigned d,
                uint64_t x, uint64_t y) {
  v[a] += v[b] + x;
  v[d] = turn(v[d] ^ v[a], 32);
  v[c] += v[d];
  v[b] = turn(v[b] ^ v[c], 24);
  v[a] += v[b] + y;
  v[d] = turn(v[d] ^ v[a], 16);
  v[c] += v[d];
  v[b] = turn(v[b] ^ v[c], 63);
}
static void blake2b_block(uint64_t h[8], const uint8_t *p, uint64_t count,
                          int final) {
  uint64_t m[16], v[16];
  for (unsigned k = 0; k < 16; k++) {
    m[k] = 0;
    for (unsigned b = 8; b--;)
      m[k] = m[k] << 8 | p[8 * k + b];
  }
  memcpy(v, h, 8 * sizeof *v);
  memcpy(v + 8, start, 8 * sizeof *v);
  v[12] ^= count;
  if (final)
    v[14] = ~v[14];
  for (unsigned r = 0; r < 12; r++) {
    const uint8_t *s = order[r % 10];
    for (unsigned k = 0; k < 4; k++)
      mix(v, k, 4 + k, 8 + k, 12 + k, m[s[2 * k]], m[s[2 * k + 1]]);
    for (unsigned k = 0; k < 4; k++)
      mix(v, k, 4 + (k + 1) % 4, 8 + (k + 2) % 4, 12 + (k + 3) % 4,
          m[s[8 + 2 * k]], m[s[9 + 2 * k]]);
  }
  for (unsigned k = 0; k < 8; k++)
    h[k] ^= v[k] ^ v[k + 8];
}
void blake2b(const uint8_t *bytes, size_t n, uint8_t out[64]) {
  uint64_t h[8];
  uint8_t last[128] = {0};
  memcpy(h, start, sizeof h);
  h[0] ^= 0x01010040; /* 64 bytes of result, no key, one leaf */
  size_t at = 0;
  for (; n - at > 128; at += 128)
    blake2b_block(h, bytes + at, at + 128, 0);
  if (n > at)
    memcpy(last, bytes + at, n - at);
  blake2b_block(h, last, n, 1);
  for (unsigned k = 0; k < 64; k++)
    out[k] = (uint8_t)(h[k / 8] >> 8 * (k % 8));
}
