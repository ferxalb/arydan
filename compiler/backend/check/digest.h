#ifndef DIGEST_H
#define DIGEST_H
#include <stddef.h>
#include <stdint.h>
/* digest.c. SHA-256, by which the witness knows the bytes of a runtime. */
void digest(const unsigned char *bytes, size_t n, uint32_t out[8]);
#endif
