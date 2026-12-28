#include "ir/internal.h"
#include <stdlib.h>
Program *compile(const unsigned char *s, size_t n, Error *e) {
  return compile_modules(&(Source){.text = s, .bytes = n}, 1, e);
}
Program *compile_modules(const Source *source, unsigned count, Error *e) {
  return compile_as(source, count, &(Dialect){0}, e);
}
Program *compile_as(const Source *source, unsigned count, const Dialect *how,
                    Error *e) {
  *e = (Error){0};
  IR *built = calloc(1, sizeof *built);
  if (!built) {
    *e = (Error){4, {0, 0}, "allocation failed", 0};
    return NULL;
  }
  Program *p = NULL;
  Error rejected = {301, {0, 0}, "invalid EryIR or expanded work exceeds limit",
                    0};
  if (parse(built, source, count, how, e)) {
    p = ir_compact(built);
    Verdict verdict = p ? check_ir(&p->ir) : IR_NO_MEMORY;
    if (verdict != IR_VALID) {
      *e = verdict == IR_NO_MEMORY
               ? (Error){4, {0, 0}, "allocation failed", 0}
               : rejected;
      free(p);
      p = NULL;
    }
  } else if (!e->code)
    *e = rejected;
  ir_discard(built);
  free(built);
  return p;
}
void release(Program *p) { free(p); }
Span entry(const Program *p) { return p->ir.f[p->ir.main_id].name; }
unsigned terms(const Program *p) { return p->ir.terms; }
unsigned functions(const Program *p) { return p->ir.nf; }
unsigned modules(const Program *p) { return module_count(&p->ir); }
unsigned module_source(const Program *p, unsigned m) {
  return module_count(&p->ir) > 1 ? p->ir.mod[m].source : 0;
}
bool module_imports(const Program *p, unsigned m, unsigned other) {
  unsigned n = module_count(&p->ir);
  return n > 1 && m < n && other < n && imported(&p->ir, m, other);
}
static TypeName spelling(const IR *p, unsigned type) {
  static const char *const text[PRIMITIVES] = {
      [U64] = "u64", [BOOL] = "bool", [U8] = "u8",
      [U16] = "u16", [U32] = "u32",   [I8] = "i8",
      [I16] = "i16", [I32] = "i32",   [I64] = "i64"};
  const Type *d = declared(p, type);
  return (TypeName){.builtin = d                   ? NULL
                               : type < PRIMITIVES ? text[type]
                                                   : NULL,
                    .declared = d ? d->name : (Span){0},
                    .module = d ? d->module : 0u};
}
Signature signature(const Program *p, unsigned k) {
  const Function *f = &p->ir.f[k];
  Layout layout;
  layout_all(&p->ir, &layout);
  Signature s = {.name = f->name,
                 .module = f->module,
                 .public = f->shared,
                 .specialized = f->specialized,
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
