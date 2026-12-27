/* SHA-256 is tooling/erydan/revision.ery. The build makes C of it. */
#include "revision_part.c"
#include "sha256.h"
void sha256_hex(const unsigned char *bytes, size_t n, char out[65]) {
  erydan_digest(bytes, n, (unsigned char *)out, 64);
  out[64] = 0;
}
