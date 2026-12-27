/* The check of a dynamic library, against the one that the linker of this system
   made: it is taken, and nothing of its code, kind or name can be changed. The
   object and the library are files that the driver made. */
#include "erydan/ery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum { MOST = 1 << 21, TEXT = 320 }; /* where an object has its code */
static unsigned char object[MOST], image[MOST];
static size_t load(const char *path, unsigned char *to) {
  FILE *f = fopen(path, "rb");
  REQUIRE(f);
  const size_t n = fread(to, 1, MOST, f);
  REQUIRE(n && n < MOST && !ferror(f) && !fclose(f));
  return n;
}
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)at[k] << (8 * k);
  return v;
}
int main(int argc, char **argv) {
  REQUIRE(argc == 4);
  const Object o = {object, load(argv[1], object)};
  const size_t n = load(argv[2], image);
  const char *install = argv[3];
  REQUIRE(matches_library(&o, image, n, install));
  REQUIRE(!matches_library(&o, image, n, "@rpath/other.dylib"));
  REQUIRE(!matches_object(&o, image, n));
  /* The code: its size is in the object, and it starts as the object's does,
     before the first call of the system. */
  const size_t size = (size_t)get(object + 64, 8);
  size_t at = 0;
  while (at + size <= n && memcmp(image + at, object + TEXT, 32))
    at++;
  REQUIRE(at + size <= n);
  for (size_t k = 0; k < size; k++) {
    image[at + k] ^= 1;
    REQUIRE(!matches_library(&o, image, n, install));
    image[at + k] ^= 1;
  }
  /* Magic, machine, kind of file and its flags. */
  static const unsigned header[] = {0, 4, 8, 12, 16, 20, 24, 28};
  for (unsigned k = 0; k < sizeof header / sizeof *header; k++) {
    image[header[k]] ^= 1;
    REQUIRE(!matches_library(&o, image, n, install));
    image[header[k]] ^= 1;
  }
  /* A change anywhere else may or may not matter, and is never followed out of
     the file. The copy ends where the file does. */
  for (size_t k = 0; k < n; k += k < 4096 ? 1 : 7) {
    image[k] ^= 0xff;
    (void)matches_library(&o, image, n, install);
    image[k] ^= 0xff;
  }
  for (size_t short_by = 1; short_by < n; short_by += 251) {
    unsigned char *copy = malloc(n - short_by);
    REQUIRE(copy);
    memcpy(copy, image, n - short_by);
    (void)matches_library(&o, copy, n - short_by, install);
    free(copy);
  }
  REQUIRE(matches_library(&o, image, n, install));
  puts("ok");
  return 0;
}
