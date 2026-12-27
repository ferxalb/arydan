/* Makes C of a part of Erydan that is written in Erydan, while Erydan is built.
   It uses the compiler as a library, so that a C compiler is all that a build
   starts from: stage OUT ROOT [MODULE...]. The name of a module is that of its
   file. */
#include "erydan/ery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { FILES = 8, NAME = 64 };
static unsigned char text[FILES][BYTES];
static char name[FILES][NAME];
static int fail(const char *what, const char *of) {
  fprintf(stderr, "stage: %s: %s\n", of, what);
  return 1;
}
/* The part of a path between its last separator and the ending. */
static bool module_name(const char *path, char out[NAME]) {
  for (const char *s = path; *s; s++)
    if (*s == '/' || *s == '\\')
      path = s + 1;
  const char *end = strrchr(path, '.');
  if (!end || strcmp(end, ".ery") || (size_t)(end - path) >= NAME)
    return false;
  memcpy(out, path, (size_t)(end - path));
  out[end - path] = 0;
  return true;
}
int main(int argc, char **argv) {
  if (argc < 3 || argc - 2 > FILES)
    return fail("OUT ROOT [MODULE...]", "usage");
  Source source[FILES];
  const unsigned count = (unsigned)argc - 2;
  for (unsigned k = 0; k < count; k++) {
    const char *path = argv[k + 2];
    FILE *in = module_name(path, name[k]) ? fopen(path, "rb") : NULL;
    if (!in)
      return fail("cannot read", path);
    const size_t n = fread(text[k], 1, BYTES, in);
    const bool whole = !ferror(in) && fgetc(in) == EOF;
    if (fclose(in) || !whole)
      return fail("cannot read, or too large", path);
    source[k] = (Source){name[k], text[k], n};
  }
  Error e;
  Program *p = compile_modules(source, count, &e);
  if (!p) {
    fprintf(stderr, "E%03u %u %u ", e.code, e.at.start, e.at.end);
    return fail(e.message, e.source < count ? argv[e.source + 2] : "library");
  }
  FILE *out = fopen(argv[1], "wb");
  bool made = out && emit_c_part(p, &source[0], out);
  if (out && fclose(out))
    made = false;
  release(p);
  if (made)
    return 0;
  if (out)
    remove(argv[1]);
  return fail("cannot be made", argv[1]);
}
