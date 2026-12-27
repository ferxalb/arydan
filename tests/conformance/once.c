#include "once.h"
#include "backend/native/native.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static bool same_function(const IR *p, const IR *a, const IR *b, unsigned k) {
  const Function *f = &a->f[k], *g = &b->f[k];
  if (f->first != g->first || f->end != g->end || f->end - f->first > OPS)
    return false;
  for (unsigned n = f->block; n < p->f[k].block_end; n++) {
    const Block *x = &a->blocks[n], *y = &b->blocks[n];
    if (x->first != y->first || x->end != y->end || x->term != y->term ||
        x->value != y->value || x->to != y->to || x->other != y->other)
      return false;
  }
  for (unsigned n = f->first; n < f->end; n++) {
    const Inst *x = &a->ins[n], *y = &b->ins[n];
    if (x->op != y->op || x->type != y->type || x->n != y->n ||
        x->elem != y->elem || x->target != y->target ||
        x->at.start != y->at.start || x->at.end != y->at.end ||
        memcmp(x->arg, y->arg, x->n * sizeof *x->arg) ||
        (!x->n && x->value != y->value))
      return false;
  }
  return true;
}
typedef enum { AGREED, DIFFERENT, NO_MEMORY } Expansion;
static Expansion expand(const Program *p, Program **expanded) {
  IR *a, *b;
  *expanded = NULL;
  if (!inline_calls(&p->ir, &a))
    return NO_MEMORY;
  if (!witness_reading(&p->ir, &b)) {
    free(a);
    return NO_MEMORY;
  }
  bool ok = !a == !b;
  if (ok && a) {
    ok = a->count == b->count &&
         !memcmp(a->operands, b->operands,
                 p->ir.noperands * sizeof *a->operands) &&
         validate(a);
    for (unsigned k = 0; ok && k < p->ir.nf; k++)
      ok = same_function(&p->ir, a, b, k);
  }
  free(b);
  if (ok)
    *expanded = (Program *)(void *)a;
  else
    free(a);
  return ok ? AGREED : DIFFERENT;
}
bool expand_once(const Program *p, Program **expanded) {
  return expand(p, expanded) == AGREED;
}
bool emit_once(const Program *p, const Target *t, Object *o, Error *e) {
  Program *expanded;
  const Expansion both = expand(p, &expanded);
  if (both != AGREED) {
    *o = (Object){0};
    *e = both == NO_MEMORY
             ? (Error){4, {0, 0}, "allocation failed", 0}
             : (Error){505, {0, 0}, "two expansions of calls differ", 0};
    return false;
  }
  free(expanded);
  Observer watch = {0};
  bool ok = emit_observed(p, t, o, e, &watch);
  if (!watch.repeated)
    return ok;
  fprintf(stderr, "%u functions made again: %s\n", watch.repeated,
          watch.reason ? watch.reason : "");
  free_object(o);
  *e = (Error){505, {0, 0}, "the generator and the witness disagree", 0};
  return false;
}
