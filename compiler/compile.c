#include "ir/internal.h"
#include <stdlib.h>
Program *compile(const unsigned char *s, size_t n, Error *e) {
  *e = (Error){0};
  if (n > BYTES) {
    *e = (Error){1, {0, 0}, "source too large"};
    return NULL;
  }
  Program *p = calloc(1, sizeof *p);
  if (!p) {
    *e = (Error){4, {0, 0}, "allocation failed"};
    return NULL;
  }
  p->ir.bytes = (unsigned)n;
  if (parse(&p->ir, s, e) && validate(&p->ir))
    return p;
  if (!e->code)
    *e = (Error){301, {0, 0}, "invalid EryIR or expanded work exceeds limit"};
  free(p);
  return NULL;
}
void release(Program *p) { free(p); }
Span entry(const Program *p) { return p->ir.f[p->ir.main_id].name; }
unsigned terms(const Program *p) { return p->ir.terms; }
