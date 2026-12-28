#include "../signer.h"
#include "../../driver/digest64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {
  uint8_t b[32];
} Big;
typedef struct {
  Big x, y, z;
} Place;
static const Big P = {{0xed, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                       0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f}};
static const Big L = {{0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
                       0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                       0,    0,    0,    0,    0,    0,    0,    0,
                       0,    0,    0,    0,    0,    0,    0,    0x10}};
static Big number(unsigned n) {
  return (Big){{(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16)}};
}
static Big less(Big a, const Big *b, int *under) {
  int borrow = 0;
  for (int k = 0; k < 32; k++) {
    const int d = a.b[k] - b->b[k] - borrow;
    a.b[k] = (uint8_t)(d & 255);
    borrow = d < 0;
  }
  *under = borrow;
  return a;
}
/* Both are below m, which is below 2^255, so the sum fits. */
static Big plus(Big a, Big b, const Big *m) {
  int carry = 0, under;
  for (int k = 0; k < 32; k++) {
    carry += a.b[k] + b.b[k];
    a.b[k] = (uint8_t)(carry & 255);
    carry >>= 8;
  }
  const Big r = less(a, m, &under);
  return under ? a : r;
}
static Big minus(Big a, Big b) {
  int under;
  return plus(a, less(P, &b, &under), &P);
}
static int bit(const uint8_t *s, int k) { return s[k / 8] >> k % 8 & 1; }
static Big product(Big a, Big b, const Big *m) {
  Big r = {{0}};
  for (int k = 256; k--;) {
    r = plus(r, r, m);
    if (bit(b.b, k))
      r = plus(r, a, m);
  }
  return r;
}
static Big mul(Big a, Big b) { return product(a, b, &P); }
static Big inverted(Big a) {
  int under;
  const Big two = number(2), e = less(P, &two, &under);
  Big r = number(1);
  for (int k = 255; k--;) {
    r = mul(r, r);
    if (bit(e.b, k))
      r = mul(r, a);
  }
  return r;
}
static Place sum(const Place *p, const Place *q, Big d) {
  const Big a = mul(p->z, q->z), b = mul(a, a), c = mul(p->x, q->x),
            e = mul(p->y, q->y), f = mul(d, mul(c, e)), g = minus(b, f),
            h = plus(b, f, &P);
  const Big cross =
      minus(minus(mul(plus(p->x, p->y, &P), plus(q->x, q->y, &P)), c), e);
  return (Place){mul(a, mul(g, cross)), mul(a, mul(h, plus(e, c, &P))),
                 mul(g, h)};
}
/* n times the base point, as its 32 bytes. */
static void times_base(Big n, uint8_t out[32]) {
  static const Big x = {{0x1a, 0xd5, 0x25, 0x8f, 0x60, 0x2d, 0x56, 0xc9,
                         0xb2, 0xa7, 0x25, 0x95, 0x60, 0xc7, 0x2c, 0x69,
                         0x5c, 0xdc, 0xd6, 0xfd, 0x31, 0xe2, 0xa4, 0xc0,
                         0xfe, 0x53, 0x6e, 0xcd, 0xd3, 0x36, 0x69, 0x21}};
  const Big d =
      minus(number(0), mul(number(121665), inverted(number(121666))));
  const Place base = {x, mul(number(4), inverted(number(5))), number(1)};
  Place r = {number(0), number(1), number(1)};
  for (int k = 0; k < 256; k++) {
    r = sum(&r, &r, d);
    if (bit(n.b, 255 - k))
      r = sum(&r, &base, d);
  }
  const Big z = inverted(r.z), px = mul(r.x, z), py = mul(r.y, z);
  memcpy(out, py.b, 32);
  out[31] |= (uint8_t)(px.b[0] << 7);
}
static Big by_order(const uint8_t s[64]) {
  Big r = {{0}};
  for (int k = 512; k--;) {
    r = plus(r, r, &L);
    if (bit(s, k))
      r = plus(r, number(1), &L);
  }
  return r;
}
void signer_ed25519(const uint8_t seed[32], const uint8_t *message, size_t n,
                    uint8_t key[32], uint8_t signature[64]) {
  uint8_t secret[64], digest[64], wide[64] = {0};
  uint8_t *all = malloc(64 + n);
  if (!all)
    abort();
  sha512(seed, 32, secret);
  secret[0] &= 248;
  secret[31] = (uint8_t)((secret[31] & 127) | 64);
  Big a;
  memcpy(a.b, secret, 32);
  times_base(a, key);
  memcpy(wide, secret, 32);
  a = by_order(wide);
  memcpy(all + 32, secret + 32, 32);
  if (n)
    memcpy(all + 64, message, n);
  sha512(all + 32, 32 + n, digest);
  const Big r = by_order(digest);
  times_base(r, signature);
  memcpy(all, signature, 32);
  memcpy(all + 32, key, 32);
  sha512(all, 64 + n, digest);
  const Big s = plus(r, product(by_order(digest), a, &L), &L);
  memcpy(signature + 32, s.b, 32);
  free(all);
}
static size_t base64(const uint8_t *s, size_t n, char *out) {
  static const char digits[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t at = 0;
  for (size_t k = 0; k < n; k += 3) {
    const unsigned long v = (unsigned long)s[k] << 16 |
                            (k + 1 < n ? (unsigned long)s[k + 1] << 8 : 0) |
                            (k + 2 < n ? s[k + 2] : 0);
    out[at++] = digits[v >> 18];
    out[at++] = digits[v >> 12 & 63];
    out[at++] = k + 1 < n ? digits[v >> 6 & 63] : '=';
    out[at++] = k + 2 < n ? digits[v & 63] : '=';
  }
  out[at] = 0;
  return at;
}
static void whole_seed(uint8_t seed, uint8_t out[32]) { memset(out, seed, 32); }
void signer_public(uint8_t seed, char out[57]) {
  uint8_t raw[42] = {'E', 'd'}, all[32], signature[64];
  whole_seed(seed, all);
  memset(raw + 2, seed, 8);
  signer_ed25519(all, NULL, 0, raw + 10, signature);
  base64(raw, sizeof raw, out);
}
void signer_sign(uint8_t seed, const uint8_t *bytes, size_t n,
                 const char *comment, char *out, size_t room) {
  uint8_t raw[74] = {'E', 'D'}, all[32], digest[64], key[32], second[64];
  uint8_t bound[64 + 1024];
  char one[104], two[92];
  const size_t said = strlen(comment);
  if (said > 1024)
    abort();
  whole_seed(seed, all);
  memset(raw + 2, seed, 8);
  blake2b(bytes, n, digest);
  signer_ed25519(all, digest, 64, key, raw + 10);
  memcpy(bound, raw + 10, 64);
  memcpy(bound + 64, comment, said);
  signer_ed25519(all, bound, 64 + said, key, second);
  base64(raw, sizeof raw, one);
  base64(second, sizeof second, two);
  const int length =
      snprintf(out, room,
               "untrusted comment: made by a test\n%s\ntrusted comment: "
               "%s\n%s\n",
               one, comment, two);
  if (length < 0 || (size_t)length >= room)
    abort();
}
