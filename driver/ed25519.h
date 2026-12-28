#ifndef ERYDAN_DRIVER_ED25519_H
#define ERYDAN_DRIVER_ED25519_H
/* Checking an Ed25519 signature, as in RFC 8032. There is no signing here and
   nothing secret, so the time that it takes may depend on the values. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { SIGNED_MOST = 1088 }; /* the most bytes of a message */
bool ed25519_check(const uint8_t signature[64], const uint8_t key[32],
                   const uint8_t *message, size_t n);
#endif
