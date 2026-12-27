/* An archive is a mark and members, each behind a header of 60 characters and
   at an even place. The first member is the index: how many symbols there are,
   for each where the header of its member is, and their names. Linux and macOS
   write it in two ways. On Linux numbers have their highest byte first. On
   macOS they have it last, a length in bytes stands for the count, each symbol
   also has where its name is, and the names of the members lie before their
   contents, which begin at a multiple of 8.
   tooling/erydan/archive.ery does the format. It sees the first and the last
   piece of an object, which hold all that it reads, since a native entry takes
   no longer slice. It writes what stands before the object, and the copy is
   made here. It takes the bytes that it does not write for zeros. */
#include "archive.h"
#include <stdint.h>
#include <string.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "archive_part.h"
#include "part.h"
static uint64_t erydan_archive_size(const uint8_t *head, size_t h,
                                    const uint8_t *tail, size_t t,
                                    uint64_t size) {
  uint64_t r = 0;
  ran(ery_archive_size(head, h, tail, t, size, &r));
  return r;
}
static uint64_t erydan_archive_lead(const uint8_t *head, size_t h,
                                    const uint8_t *tail, size_t t,
                                    uint64_t size, uint8_t *out, size_t room) {
  uint64_t r = 0;
  ran(ery_archive_lead(head, h, tail, t, size, out, room, &r));
  return r;
}
static uint64_t erydan_archive_pad(const uint8_t *head, size_t h,
                                   uint64_t size) {
  uint64_t r = 0;
  ran(ery_archive_pad(head, h, size, &r));
  return r;
}
static uint64_t erydan_archive_symbol(const uint8_t *head, size_t h,
                                      const uint8_t *tail, size_t t,
                                      uint64_t size, uint64_t k) {
  uint64_t r = 0;
  ran(ery_archive_symbol(head, h, tail, t, size, k, &r));
  return r;
}
#else
#include "archive_part.c"
#endif
enum { PIECE = 1 << 20 }; /* the most elements that an entry takes */
static size_t piece(size_t n) { return n < PIECE ? n : PIECE; }
unsigned char *archive(const Object *o, size_t *size) {
  const size_t n = piece(o->size);
  const unsigned char *tail = o->bytes + (o->size - n);
  *size = (size_t)erydan_archive_size(o->bytes, n, tail, n, o->size);
  unsigned char *bytes = calloc(1, *size);
  if (bytes) {
    const size_t at = (size_t)erydan_archive_lead(o->bytes, n, tail, n, o->size,
                                                  bytes, piece(*size));
    memcpy(bytes + at, o->bytes, o->size);
    memset(bytes + at + o->size, '\n',
           (size_t)erydan_archive_pad(o->bytes, n, o->size));
  }
  return bytes;
}
const char *global_symbol(const Object *o, size_t k) {
  const size_t n = piece(o->size);
  const uint64_t at = erydan_archive_symbol(
      o->bytes, n, o->bytes + (o->size - n), n, o->size, k);
  return at ? (const char *)o->bytes + at : NULL;
}
