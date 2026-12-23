/* Monomorphic inference by unification over a fixed set of variables. A
   constraint costs one or two finds, and elaborate one pass over the IR. */
#include "semantic/infer.h"
enum { CANDIDATES = 0x8000 };
uint16_t term_of(unsigned function, unsigned position) {
  return (uint16_t)(OPEN + function * (ARGS + 1) + position);
}
uint16_t variable(Types *t, unsigned function, unsigned position,
                  unsigned candidates) {
  uint16_t term = term_of(function, position);
  t->cell[term - OPEN] = (uint16_t)(CANDIDATES | candidates);
  t->used = true;
  return term;
}
static unsigned find(Types *t, unsigned v) {
  uint16_t *c = t->cell;
  while (!(c[v] & CANDIDATES)) {
    unsigned up = c[v];
    if (!(c[up] & CANDIDATES))
      c[v] = c[up];
    v = up;
  }
  return v;
}
uint16_t settle(Types *t, uint16_t term) {
  if (term < OPEN)
    return term;
  unsigned v = find(t, term - OPEN), set = t->cell[v] & ~(unsigned)CANDIDATES;
  switch (set) {
  case 1 << U64:
    return U64;
  case 1 << BOOL:
    return BOOL;
  case 1 << VIEW:
    return VIEW;
  default:
    return (uint16_t)(OPEN + v);
  }
}
unsigned char decided(Types *t, uint16_t term) {
  term = settle(t, term);
  return term < OPEN ? (unsigned char)term : 0;
}
static unsigned candidates_of(const Types *t, uint16_t settled) {
  return settled < OPEN ? 1u << settled
                        : t->cell[settled - OPEN] & ~(unsigned)CANDIDATES;
}
bool possible(Types *t, uint16_t term, unsigned type) {
  return candidates_of(t, settle(t, term)) >> type & 1;
}
bool constrain(Types *t, uint16_t term, unsigned candidates) {
  term = settle(t, term);
  unsigned left = candidates_of(t, term) & candidates;
  if (left && term >= OPEN)
    t->cell[term - OPEN] = (uint16_t)(CANDIDATES | left);
  return left;
}
bool unify(Types *t, uint16_t a, uint16_t b) {
  a = settle(t, a);
  b = settle(t, b);
  if (a == b)
    return true;
  if (!constrain(t, a, candidates_of(t, b)))
    return false;
  if (a < OPEN)
    return constrain(t, b, 1u << a);
  if (b >= OPEN) {
    /* The earlier declaration represents both. */
    unsigned x = a - OPEN, y = b - OPEN;
    uint16_t set = t->cell[x];
    t->cell[x < y ? x : y] = set;
    t->cell[x < y ? y : x] = (uint16_t)(x < y ? x : y);
  }
  return true;
}
bool elaborate(Types *t, IR *p, Span *open) {
  if (!t->used)
    return true;
  for (unsigned k = 0; k < p->nf; k++) {
    Function *f = &p->f[k];
    for (unsigned x = 0; x < f->arity; x++) {
      Inst *i = &p->ins[f->first + x];
      if (!i->type && !(i->type = decided(t, term_of(k, x)))) {
        *open = i->at;
        return false;
      }
    }
    if (!f->returns && !(f->returns = decided(t, term_of(k, RESULT)))) {
      *open = f->name;
      return false;
    }
    /* A callee is earlier, an operand is earlier, and the first instruction to
       name a slot of open type stores its initial value. */
    for (unsigned j = f->first; j < f->end; j++) {
      Inst *i = &p->ins[j];
      if (i->op == CALL)
        i->type = p->f[i->target].returns;
      else if (i->op == LOAD)
        i->type = p->slots[i->target];
      else if (i->op == STORE && !p->slots[i->target])
        p->slots[i->target] = p->ins[i->arg[0]].type;
    }
  }
  return true;
}
