/* SHA-256 is tooling/erydan/revision.ery. The build makes machine code of it,
   or C on a host without native libraries. */
#include "sha256.h"
#include <stdint.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "revision_part.h"
#include "part.h"
static void erydan_digest_start(uint32_t *s, size_t n) {
  ran(ery_digest_start(s, n));
}
static void erydan_digest_blocks(uint32_t *s, size_t n, const uint8_t *bytes,
                                 size_t count) {
  ran(ery_digest_blocks(s, n, bytes, count));
}
static void erydan_digest_end(const uint32_t *s, size_t n, const uint8_t *tail,
                              size_t count, uint64_t total, uint8_t *out,
                              size_t room) {
  ran(ery_digest_end(s, n, tail, count, total, out, room));
}
#else
#include "revision_part.c"
#endif
void sha256_hex(const unsigned char *bytes, size_t n, char out[65]) {
  enum { PIECE = 1 << 20 }; /* the most elements that an entry takes */
  uint32_t state[8];
  erydan_digest_start(state, 8);
  size_t at = 0;
  while (n - at >= 64) {
    size_t take = (n - at) / 64 * 64;
    if (take > PIECE)
      take = PIECE;
    erydan_digest_blocks(state, 8, bytes + at, take);
    at += take;
  }
  erydan_digest_end(state, 8, bytes + at, n - at, n, (unsigned char *)out, 64);
  out[64] = 0;
}
