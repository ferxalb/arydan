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
unsigned functions(const Program *p) { return p->ir.nf; }
static const char *spelling(unsigned type) {
  return type == U64 ? "u64" : type == BOOL ? "bool" : "u64[]";
}
Signature signature(const Program *p, unsigned k) {
  const Function *f = &p->ir.f[k];
  Signature s = {.name = f->name,
                 .arity = f->arity,
                 .returns = spelling(f->returns),
                 .returns_inferred = f->inferred >> ARGS & 1};
  for (unsigned x = 0; x < f->arity; x++) {
    const Inst *i = &p->ir.ins[f->first + x];
    s.parameters[x] = (Parameter){i->at, spelling(i->type),
                                  i->type == LOAN   ? ACCESS_EXCLUSIVE
                                  : i->type == VIEW ? ACCESS_SHARED
                                                    : ACCESS_COPY,
                                  f->inferred >> x & 1};
  }
  return s;
}
