#ifndef ERYDAN_DRIVER_DIGEST64_H
#define ERYDAN_DRIVER_DIGEST64_H
/* The two hashes of 64-bit words that a minisign signature is made of. */
#include <stddef.h>
#include <stdint.h>
/* SHA-512, as in FIPS 180-4. */
void sha512(const uint8_t *bytes, size_t n, uint8_t out[64]);
/* BLAKE2b with 64 bytes and no key, as in RFC 7693. */
void blake2b(const uint8_t *bytes, size_t n, uint8_t out[64]);
#endif
