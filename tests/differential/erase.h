/* Blanks every annotation in the function headers of a source, so that each
   remaining byte keeps its offset. A program whose uses decide its types must
   then compile to the same C. */
#ifndef ERASE_H
#define ERASE_H
#include "erydan/ery.h"
#include <string.h>
static inline void erase(char *s) {
  for (char *f = strstr(s, "fn "); f; f = strstr(f, "fn ")) {
    bool dropping = false;
    for (; *f && *f != '{'; f++) {
      if (*f == ':' || (*f == '-' && f[1] == '>'))
        dropping = true;
      else if (*f == ',' || *f == ')')
        dropping = false;
      if (dropping && *f != '\n')
        *f = ' ';
    }
  }
}
/* Do two valid programs emit the same C? */
static inline bool same_c(const Program *a, const Program *b, FILE *x,
                          FILE *y) {
  rewind(x);
  rewind(y);
  if (!emit_c(a, x) || !emit_c(b, y) || ftell(x) != ftell(y))
    return false;
  long n = ftell(x);
  rewind(x);
  rewind(y);
  while (n--)
    if (getc(x) != getc(y))
      return false;
  return true;
}
#endif
