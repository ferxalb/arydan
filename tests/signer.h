#ifndef ERYDAN_TESTS_SIGNER_H
#define ERYDAN_TESTS_SIGNER_H
/* Makes minisign signatures for the tests. The driver only checks them, by
   other arithmetic: here every number is 32 bytes, a product is made by
   doubling, and points are added by the formulas without T. It is slow, and its
   keys are public, as a seed is one byte repeated. */
#include <stddef.h>
#include <stdint.h>
/* The text of a public key and of a signature, each with its end. */
void signer_public(uint8_t seed, char out[57]);
void signer_sign(uint8_t seed, const uint8_t *bytes, size_t n,
                 const char *comment, char *out, size_t room);
/* Ed25519 by itself. */
void signer_ed25519(const uint8_t seed[32], const uint8_t *message, size_t n,
                    uint8_t key[32], uint8_t signature[64]);
#endif
