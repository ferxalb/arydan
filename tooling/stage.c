/* Makes a part of Erydan that is written in Erydan, while Erydan is built. It
   uses the compiler as a library, so that a C compiler is all that a build
   starts from:
     stage OUT.c ROOT [MODULE...]                   C of the part
     stage --native TARGET OUT.o OUT.h ROOT [MODULE...]
   The second makes a verified object with the entries of a library, and their
   declarations. The name of a module is that of its file. */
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
static int report_error(const Error *e, unsigned count, char **path) {
  fprintf(stderr, "E%03u %u %u ", e->code, e->at.start, e->at.end);
  return fail(e->message, e->source < count ? path[e->source] : "library");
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
static int finish(FILE *out, bool made, const char *path) {
  if (out && fclose(out))
    made = false;
  if (made)
    return 0;
  if (out)
    remove(path);
  return fail("cannot be made", path);
}
int main(int argc, char **argv) {
  const bool direct = argc > 1 && !strcmp(argv[1], "--native");
  const int first = direct ? 5 : 2;
  if (argc <= first || argc - first > FILES)
    return fail("[--native TARGET OUT.o OUT.h | OUT.c] ROOT [MODULE...]",
                "usage");
  Source source[FILES];
  const unsigned count = (unsigned)(argc - first);
  for (unsigned k = 0; k < count; k++) {
    const char *path = argv[first + (int)k];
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
  if (!p)
    return report_error(&e, count, argv + first);
  int status;
  if (!direct) {
    FILE *out = fopen(argv[1], "wb");
    status = finish(out, out && emit_c_part(p, &source[0], out), argv[1]);
  } else {
    const Target *target = find_target(argv[2]);
    Object o;
    if (!target || !emit_library(p, target, source, &o, &e)) {
      if (!target)
        e = (Error){503, {0, 0}, "native target is unknown", 0};
      status = report_error(&e, count, argv + first);
    } else {
      FILE *out = fopen(argv[3], "wb");
      status = finish(out, out && fwrite(o.bytes, 1, o.size, out) == o.size,
                      argv[3]);
      free_object(&o);
      if (!status) {
        out = fopen(argv[4], "wb");
        status = finish(out, out && emit_header(p, &source[0], out, &e),
                        argv[4]);
      }
    }
  }
  release(p);
  return status;
}
