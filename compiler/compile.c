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
static TypeName spelling(const IR *p, unsigned type) {
  static const char *const text[PRIMITIVES] = {
      [U64] = "u64", [BOOL] = "bool", [U8] = "u8",
      [U16] = "u16", [U32] = "u32",   [I8] = "i8",
      [I16] = "i16", [I32] = "i32",   [I64] = "i64"};
  const Type *d = declared(p, type);
  return (TypeName){.builtin = d                   ? NULL
                               : type < PRIMITIVES ? text[type]
                                                   : NULL,
                    .declared = d ? d->name : (Span){0}};
}
Signature signature(const Program *p, unsigned k) {
  const Function *f = &p->ir.f[k];
  Layout layout;
  layout_all(&p->ir, &layout);
  Signature s = {.name = f->name,
                 .arity = f->arity,
                 .returns = spelling(&p->ir, f->elem ? f->elem : f->returns),
                 .returns_inferred = f->inferred >> ARGS & 1};
  s.returns.slice = f->elem;
  s.returns.owned = is_owner(&p->ir, &layout, f->returns);
  if (f->returns == UNIT)
    s.returns.builtin = "()";
  for (unsigned x = 0; x < f->arity; x++) {
    const Inst *i = &p->ir.ins[f->first + x];
    bool slice = i->type == VIEW || i->type == LOAN || i->type == HEAP;
    bool owned = is_owner(&p->ir, &layout, i->type);
    Parameter *a = &s.parameters[x];
    *a = (Parameter){.name = i->at,
                     .type = spelling(&p->ir, slice ? i->elem : i->type),
                     .access = i->type == LOAN   ? ACCESS_EXCLUSIVE
                               : i->type == VIEW ? ACCESS_SHARED
                               : owned           ? ACCESS_MOVE
                                                 : ACCESS_COPY,
                     .inferred = f->inferred >> x & 1};
    a->type.slice = slice;
    a->type.owned = owned;
  }
  return s;
}
