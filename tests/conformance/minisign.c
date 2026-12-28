/* The hashes, the curve and the format behind `ery update`, against values of
   their standards, a signature that minisign made and the signer of the tests.

     minisign_test                         checks them
     minisign_test public SEED             prints a public key
     minisign_test sign SEED COMMENT FILE  makes FILE.minisig
     minisign_test check KEY FILE          reads FILE.minisig */
#include "../../driver/minisign.h"
#include "../../driver/digest64.h"
#include "../../driver/ed25519.h"
#include "../signer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NEED(x)                                                                \
  do                                                                           \
    if (!(x)) {                                                                \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x);                  \
      exit(1);                                                                 \
    }                                                                          \
  while (0)
static size_t bytes_of(const char *hex, uint8_t *out) {
  size_t n = 0;
  for (; hex[2 * n]; n++) {
    unsigned v;
    NEED(sscanf(hex + 2 * n, "%2x", &v) == 1);
    out[n] = (uint8_t)v;
  }
  return n;
}
/* The first eight bytes for n times 'a', around the ends of a block. Another
   tool gave them. */
static void hashes(void) {
  static const struct {
    size_t n;
    const char *sha512, *blake2b;
  } known[] = {{0, "cf83e1357eefb8bd", "786a02f742015903"},
               {1, "1f40fc92da241694", "333fcb4ee1aa7c11"},
               {111, "fa9121c7b32b9e01", "4b7f5437a69577c9"},
               {112, "c01d080efd492776", "e1201705a397d6ef"},
               {127, "828613968b501dc0", "94596b9d6199c807"},
               {128, "b73d1929aa615934", "fc6c71f688f43ea7"},
               {129, "4f681e0bd53cda4b", "55e6e0eb418149a8"},
               {255, "d8b5a659e365f704", "792ea4793169359d"},
               {256, "6a9169eb662f136d", "0eee13d0c73a2710"},
               {257, "17fa1d01865805f9", "0d686cbcff66401a"},
               {1000000, "e718483d0ce76964", "98fb3efb7206fd19"}};
  static uint8_t many[1000000];
  memset(many, 'a', sizeof many);
  for (size_t k = 0; k < sizeof known / sizeof *known; k++) {
    uint8_t got[64], want[64];
    NEED(bytes_of(known[k].sha512, want) == 8);
    sha512(many, known[k].n, got);
    NEED(!memcmp(got, want, 8));
    NEED(bytes_of(known[k].blake2b, want) == 8);
    blake2b(many, known[k].n, got);
    NEED(!memcmp(got, want, 8));
  }
}
/* The first three examples of RFC 8032, for the check and for the signer. */
static void curve(void) {
  static const struct {
    const char *seed, *key, *message, *signature;
  } known[] = {
      {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
       "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
       "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
       "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
      {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
       "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
       "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
       "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
      {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
       "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
       "af82",
       "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
       "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"}};
  for (size_t k = 0; k < sizeof known / sizeof *known; k++) {
    uint8_t seed[32], key[32], message[2], signature[64], made[64], of[32];
    bytes_of(known[k].seed, seed);
    bytes_of(known[k].key, key);
    bytes_of(known[k].signature, signature);
    const size_t n = bytes_of(known[k].message, message);
    NEED(ed25519_check(signature, key, message, n));
    signer_ed25519(seed, message, n, of, made);
    NEED(!memcmp(of, key, 32) && !memcmp(made, signature, 64));
    const unsigned step = k ? 7 : 1; /* every bit of the first */
    for (unsigned b = 0; b < 64 * 8; b += step) {
      signature[b / 8] ^= (uint8_t)(1 << b % 8);
      NEED(!ed25519_check(signature, key, message, n));
      signature[b / 8] ^= (uint8_t)(1 << b % 8);
    }
    for (unsigned b = 0; b < 32 * 8; b += step) {
      key[b / 8] ^= (uint8_t)(1 << b % 8);
      NEED(!ed25519_check(signature, key, message, n));
      key[b / 8] ^= (uint8_t)(1 << b % 8);
    }
    NEED(!n || !ed25519_check(signature, key, message, n - 1));
  }
  /* The same signature with the order added to its second half is another
     spelling, and none is accepted. */
  static const uint8_t order[32] = {
      0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
      0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
      0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};
  uint8_t key[32], signature[64];
  bytes_of(known[0].key, key);
  bytes_of(known[0].signature, signature);
  unsigned carry = 0;
  for (unsigned k = 0; k < 32; k++) {
    carry += signature[32 + k] + (unsigned)order[k];
    signature[32 + k] = (uint8_t)carry;
    carry >>= 8;
  }
  NEED(!ed25519_check(signature, key, NULL, 0));
  /* A message longer than there is room for is refused and not read. */
  NEED(!ed25519_check(signature, key, NULL, SIGNED_MOST + 1));
}
static Checked check(const char *key, const char *bytes, const char *text,
                       size_t length) {
  PublicKey k[2];
  static char other[57]; /* made once, as the signer is slow */
  size_t by = 9;
  if (!*other)
    signer_public(9, other);
  NEED(read_public_key(other, 56, &k[0]) && read_public_key(key, 56, &k[1]));
  /* A copy of exactly these bytes, so that a sanitizer sees one too many. */
  uint8_t *copy = malloc(length ? length : 1);
  NEED(copy);
  memcpy(copy, text, length);
  const Checked s = check_signature(k, 2, (const uint8_t *)bytes,
                                      strlen(bytes), copy, length, &by);
  free(copy);
  NEED((s == SIGNATURE_GOOD) == (by == 1));
  return s;
}
/* What minisign made for a file of the four bytes "hola". Its key signs
   nothing else. */
static void format(void) {
  static const char
      key[] = "RWS3cAzEe+fccPQPb9WJEfczMqbPq31W1D6HUwA2X16MNbb8DP5IScSL",
      made[] =
          "untrusted comment: signature from minisign secret key\n"
          "RUS3cAzEe+fccCClodtdH7VdDqcSXLa+IRtkgAP679qCq3EPE2aad2uH+iOCmKkB9Hr5"
          "nldRk03raBne+vWgFcGu6PWkxer8oQw=\n"
          "trusted comment: erydan test\n"
          "93gej4bRK+Z7RI5ZT+rHdHiCvPBxunDKbR5iZQjyfvRSsKrUJVUHoR8bAGKY3+Jyu803"
          "IPBAeRJcveGeIkQdCg==\n";
  const size_t n = sizeof made - 1;
  PublicKey k;
  char name[17];
  NEED(read_public_key(key, 56, &k));
  name_key(&k, name);
  NEED(!strcmp(name, "70DCE77BC40C70B7"));
  NEED(check(key, "hola", made, n) == SIGNATURE_GOOD);
  NEED(check(key, "hola", made, n - 1) == SIGNATURE_GOOD); /* the last end */
  NEED(check(key, "hole", made, n) == SIGNATURE_WRONG);
  NEED(check(key, "hola ", made, n) == SIGNATURE_WRONG);
  char text[sizeof made + 1];
  for (size_t cut = 0; cut + 1 < n; cut++)
    NEED(check(key, "hola", made, cut) != SIGNATURE_GOOD);
  memcpy(text, made, n);
  text[n] = '\n';
  NEED(check(key, "hola", text, n + 1) == SIGNATURE_MALFORMED);
  /* No other byte in any place but the comment that is called untrusted. */
  const size_t from = strlen("untrusted comment: "),
               to = (size_t)(strchr(made, '\n') - made);
  for (size_t at = 0; at < n; at++) {
    memcpy(text, made, n);
    text[at] = (char)((unsigned char)text[at] ^ 1U << at % 7);
    const Checked s = check(key, "hola", text, n);
    if (at < from || at >= to)
      NEED(s != SIGNATURE_GOOD);
    else if (text[at] != '\n')
      NEED(s == SIGNATURE_GOOD);
  }
  /* The kind that signs the file itself is not accepted: "RWS" for "RUS". */
  memcpy(text, made, n);
  text[to + 2] = 'W';
  NEED(check(key, "hola", text, n) == SIGNATURE_MALFORMED);
  /* A key has one spelling. */
  char bad[57];
  for (size_t at = 0; at < 56; at++) {
    memcpy(bad, key, 57);
    bad[at] = '=';
    NEED(!read_public_key(bad, 56, &k));
  }
  NEED(!read_public_key(key, 55, &k) && !read_public_key(key, 0, &k));
}
/* Signatures of the signer, over each length of a small file and up to the
   longest comment. */
static void agreement(void) {
  char key[57], text[2048], comment[1026], bytes[140];
  signer_public(3, key);
  static const size_t lengths[] = {0, 1, 129};
  for (size_t k = 0; k < 3; k++) {
    const size_t n = lengths[k];
    memset(bytes, 'b', n);
    bytes[n] = 0;
    signer_sign(3, (const uint8_t *)bytes, n, n ? "a comment" : "", text,
                sizeof text);
    NEED(check(key, bytes, text, strlen(text)) == SIGNATURE_GOOD);
    signer_sign(4, (const uint8_t *)bytes, n, "", text, sizeof text);
    NEED(check(key, bytes, text, strlen(text)) == SIGNATURE_UNKNOWN);
  }
  memset(comment, 'c', 1024);
  comment[1024] = 0;
  signer_sign(3, (const uint8_t *)"x", 1, comment, text, sizeof text);
  NEED(check(key, "x", text, strlen(text)) == SIGNATURE_GOOD);
  char *end = strrchr(text, 'c'); /* one byte more than there is room for */
  while (end[1] != '\n')
    end--;
  memmove(end + 1, end, strlen(end) + 1);
  NEED(check(key, "x", text, strlen(text)) == SIGNATURE_MALFORMED);
}
static uint8_t *whole(const char *path, size_t *n) {
  enum { MOST = 1 << 20 };
  uint8_t *all = malloc(MOST);
  FILE *f = fopen(path, "rb");
  NEED(all && f);
  *n = fread(all, 1, MOST, f);
  NEED(*n < MOST && !fclose(f));
  return all;
}
int main(int argc, char **argv) {
  char path[4096];
  size_t n, m;
  if (argc == 3 && !strcmp(argv[1], "public")) {
    char key[57];
    signer_public((uint8_t)atoi(argv[2]), key);
    puts(key);
  } else if (argc == 5 && !strcmp(argv[1], "sign")) {
    char text[2048];
    uint8_t *all = whole(argv[4], &n);
    signer_sign((uint8_t)atoi(argv[2]), all, n, argv[3], text, sizeof text);
    free(all);
    snprintf(path, sizeof path, "%s.minisig", argv[4]);
    FILE *f = fopen(path, "wb");
    NEED(f && fputs(text, f) >= 0 && !fclose(f));
  } else if (argc == 4 && !strcmp(argv[1], "check")) {
    PublicKey key;
    size_t by;
    snprintf(path, sizeof path, "%s.minisig", argv[3]);
    uint8_t *all = whole(argv[3], &n), *text = whole(path, &m);
    const bool good = read_public_key(argv[2], strlen(argv[2]), &key) &&
                      check_signature(&key, 1, all, n, text, m, &by) ==
                          SIGNATURE_GOOD;
    free(all);
    free(text);
    puts(good ? "good" : "refused");
    return !good;
  } else {
    NEED(argc == 1);
    hashes();
    curve();
    format();
    agreement();
  }
  return 0;
}
