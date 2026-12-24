#ifndef ERYDAN_DRIVER_SHA256_H
#define ERYDAN_DRIVER_SHA256_H
#include <stddef.h>
/* The SHA-256 of `n` bytes as 64 hexadecimal digits and a null. */
void sha256_hex(const unsigned char *bytes, size_t n, char out[65]);
#endif
