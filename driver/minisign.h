#ifndef ERYDAN_DRIVER_MINISIGN_H
#define ERYDAN_DRIVER_MINISIGN_H
/* Signatures in the format of minisign. Only the kind that signs the BLAKE2b of
   a file is accepted, which is what minisign makes. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
  uint8_t id[8], point[32];
} PublicKey;
typedef enum {
  SIGNATURE_GOOD,
  SIGNATURE_MALFORMED,
  SIGNATURE_UNKNOWN, /* by none of these keys */
  SIGNATURE_WRONG    /* by one of them, over something else */
} Checked;
/* The 56 characters of a public key. False if they are none. */
bool read_public_key(const char *text, size_t n, PublicKey *);
/* Whether `text`, the bytes of a .minisig file, signs `bytes` by one of the
   keys, and its trusted comment too. `by` is then the index of the key. */
Checked check_signature(const PublicKey *keys, size_t count,
                        const uint8_t *bytes, size_t n, const uint8_t *text,
                        size_t length, size_t *by);
/* The number of a key as minisign writes it. */
void name_key(const PublicKey *, char out[17]);
#endif
