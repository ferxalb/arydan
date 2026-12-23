#include "ir/internal.h"
#include <stdlib.h>
Program *compile(const unsigned char *s, size_t n, Error *e) {
  *e = (Error){0};
  if (n > BYTES) {
    *e = (Error){1, {0, 0}, "source too large"};
    return NULL;
  }
  /* Not cleared: parse sets the counts and writes every record below them, and
     nothing reads past a count. */
  Program *p = malloc(sizeof *p);
  if (!p) {
    *e = (Error){4, {0, 0}, "allocation failed"};
    return NULL;
  }
  p->ir.bytes = (unsigned)n;
  if (parse(&p->ir, s, e)) {
    Verdict verdict = check_ir(&p->ir);
    if (verdict == IR_VALID)
      return p;
    *e = verdict == IR_NO_MEMORY
             ? (Error){4, {0, 0}, "allocation failed"}
             : (Error){
                   301, {0, 0}, "invalid EryIR or expanded work exceeds limit"};
  } else if (!e->code)
    *e = (Error){301, {0, 0}, "invalid EryIR or expanded work exceeds limit"};
  free(p);
  return NULL;
}
void release(Program *p) { free(p); }
Span entry(const Program *p) { return p->ir.f[p->ir.main_id].name; }
unsigned terms(const Program *p) { return p->ir.terms; }
