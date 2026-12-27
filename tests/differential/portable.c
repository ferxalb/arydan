/* Gives the requests of a file to `handle` of examples/portable/service.ery as
   native code and writes what comes back, in the form of
   tests/differential/portable.mjs: portable REQUESTS ANSWERS. Compiled with the
   library that `erydan build` makes, or with HANDLE_PART as the C that `stage`
   makes of the same source, on a host without native libraries. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef HANDLE_PART
#include HANDLE_PART
static uint64_t handle(const uint8_t *in, size_t n, uint8_t *out, size_t room) {
  return erydan_handle(in, n, out, room);
}
#else
#include "service.h"
static uint64_t handle(const uint8_t *in, size_t n, uint8_t *out, size_t room) {
  uint64_t result = 0;
  const EryTrap trap = ery_handle(in, n, out, room, &result);
  if (trap.code) {
    fprintf(stderr, "E%u %u %u\n", (unsigned)trap.code, (unsigned)trap.start,
            (unsigned)trap.end);
    exit(1);
  }
  return result;
}
#endif
enum { MOST = 1 << 20 };
static uint8_t in[MOST], out[MOST];
static size_t length(const uint8_t *b) {
  return b[0] | (size_t)b[1] << 8 | (size_t)b[2] << 16 | (size_t)b[3] << 24;
}
int main(int argc, char **argv) {
  FILE *from = argc == 3 ? fopen(argv[1], "rb") : NULL;
  FILE *to = from ? fopen(argv[2], "wb") : NULL;
  uint8_t head[8];
  if (!to)
    return 2;
  while (fread(head, 1, sizeof head, from) == sizeof head) {
    const size_t n = length(head), room = length(head + 4);
    if (n > MOST || room > MOST || fread(in, 1, n, from) != n)
      return 2;
    for (size_t k = 0; k < room; k++)
      out[k] = 0;
    const uint64_t result = handle(in, n, out, room);
    for (unsigned k = 0; k < 8; k++)
      head[k] = (uint8_t)(result >> (8 * k));
    if (fwrite(head, 1, sizeof head, to) != sizeof head ||
        fwrite(out, 1, room, to) != room)
      return 2;
  }
  return fclose(to) || fclose(from) ? 2 : 0;
}
