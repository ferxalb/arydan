#include "minisign.h"
#include "digest64.h"
#include "ed25519.h"
#include <string.h>
/* Exactly `room` bytes from base64 with its padding. Each value has one
   spelling. */
static bool decode(const uint8_t *s, size_t n, uint8_t *out, size_t room) {
  static const char digits[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (n != (room + 2) / 3 * 4)
    return false;
  const size_t pads = (3 - room % 3) % 3;
  uint32_t bits = 0;
  unsigned have = 0;
  size_t at = 0;
  for (size_t k = 0; k < n; k++) {
    if (k >= n - pads) {
      if (s[k] != '=')
        return false;
      continue;
    }
    const char *digit = s[k] ? strchr(digits, s[k]) : NULL;
    if (!digit)
      return false;
    bits = (bits << 6 | (uint32_t)(digit - digits)) & 0xffff;
    have += 6;
    if (have >= 8) {
      have -= 8;
      out[at++] = (uint8_t)(bits >> have);
    }
  }
  return at == room && !(bits & (((uint32_t)1 << have) - 1));
}
bool read_public_key(const char *text, size_t n, PublicKey *key) {
  uint8_t raw[42];
  if (!decode((const uint8_t *)text, n, raw, sizeof raw) || raw[0] != 'E' ||
      raw[1] != 'd')
    return false;
  memcpy(key->id, raw + 2, 8);
  memcpy(key->point, raw + 10, 32);
  return true;
}
/* The next line without its end, which every line but the last has to have. */
static bool line(const uint8_t **at, size_t *left, const uint8_t **s,
                 size_t *n) {
  const uint8_t *end = *left ? memchr(*at, '\n', *left) : NULL;
  *s = *at;
  *n = end ? (size_t)(end - *at) : *left;
  *at += *n + (end != NULL);
  *left -= *n + (end != NULL);
  return *n > 0;
}
static bool begins(const uint8_t **s, size_t *n, const char *with) {
  const size_t length = strlen(with);
  if (*n < length || memcmp(*s, with, length))
    return false;
  *s += length;
  *n -= length;
  return true;
}
Checked check_signature(const PublicKey *keys, size_t count,
                        const uint8_t *bytes, size_t n, const uint8_t *text,
                        size_t length, size_t *by) {
  const uint8_t *s;
  size_t m;
  uint8_t one[74], all[64], digest[64], whole[SIGNED_MOST];
  if (!line(&text, &length, &s, &m) || !begins(&s, &m, "untrusted comment: ") ||
      !line(&text, &length, &s, &m) || !decode(s, m, one, sizeof one) ||
      one[0] != 'E' || one[1] != 'D')
    return SIGNATURE_MALFORMED;
  const uint8_t *comment;
  size_t said;
  if (!line(&text, &length, &comment, &said) ||
      !begins(&comment, &said, "trusted comment: ") ||
      said > sizeof whole - 64 || !line(&text, &length, &s, &m) ||
      !decode(s, m, all, sizeof all) || length)
    return SIGNATURE_MALFORMED;
  size_t k = 0;
  while (k < count && memcmp(keys[k].id, one + 2, 8))
    k++;
  if (k == count)
    return SIGNATURE_UNKNOWN;
  blake2b(bytes, n, digest);
  /* The second signature holds the comment to the first. */
  memcpy(whole, one + 10, 64);
  memcpy(whole + 64, comment, said);
  if (!ed25519_check(one + 10, keys[k].point, digest, sizeof digest) ||
      !ed25519_check(all, keys[k].point, whole, 64 + said))
    return SIGNATURE_WRONG;
  *by = k;
  return SIGNATURE_GOOD;
}
void name_key(const PublicKey *key, char out[17]) {
  static const char digits[] = "0123456789ABCDEF";
  for (unsigned k = 0; k < 8; k++) {
    out[2 * k] = digits[key->id[7 - k] >> 4];
    out[2 * k + 1] = digits[key->id[7 - k] & 15];
  }
  out[16] = 0;
}
