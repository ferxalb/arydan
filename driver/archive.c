/* An archive is a mark and members, each behind a header of 60 characters and
   at an even place. The first member is the index: how many symbols there are,
   for each where the header of its member is, and their names. Linux and macOS
   write it in two ways. On Linux numbers have their highest byte first. On
   macOS they have it last, a length in bytes stands for the count, each symbol
   also has where its name is, and the names of the members lie before their
   contents, which begin at a multiple of 8.
   tooling/erydan/archive.ery does all of it, and the build makes C of that. It
   takes the bytes that it does not write for zeros. */
#include "archive_part.c"
#include "archive.h"
unsigned char *archive(const Object *o, size_t *size) {
  *size = (size_t)erydan_archive_size(o->bytes, o->size);
  unsigned char *bytes = calloc(1, *size);
  if (bytes)
    erydan_archive_write(o->bytes, o->size, bytes, *size);
  return bytes;
}
const char *global_symbol(const Object *o, size_t k) {
  const uint64_t at = erydan_archive_symbol(o->bytes, o->size, k);
  return at ? (const char *)o->bytes + at : NULL;
}
