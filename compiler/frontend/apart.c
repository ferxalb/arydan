/* Slices of one storage that one call may be lent together. The bounds are
   compared as the source computes them: names, sums, differences and small
   numbers. Anything else in a bound counts only as itself. The validator makes
   its own proof from EryIR and shares nothing with this one. */
#include "frontend/parser.h"
/* What a bound adds and takes away, once sums and differences are taken apart.
   Checked u64 arithmetic traps instead of wrapping, so the two sides are exact.
 */
typedef struct {
  unsigned nplus, nminus;
  uint16_t plus[BOUND_TERMS], minus[BOUND_TERMS];
  uint64_t add, less; /* the numbers, at most BOUND_TERMS of 32 bits each */
  unsigned parts;
} Bound;
/* The earliest read of this variable that must have given the same value: no
   store and no other path lies between. */
static uint16_t same_read(const Parser *p, uint16_t reg) {
  const Inst *ins = p->ir->ins;
  unsigned b = p->block;
  while (p->ir->blocks[b].first > reg)
    b--;
  uint16_t found = reg;
  for (unsigned j = reg; j > p->ir->blocks[b].first; j--) {
    const Inst *i = &ins[j - 1];
    if (i->op == STORE && i->target == ins[reg].target)
      break;
    if (i->op == LOAD && i->target == ins[reg].target)
      found = (uint16_t)(j - 1);
  }
  return found;
}
static bool take_apart(const Parser *p, unsigned reg, bool negative,
                       Bound *out) {
  const Inst *i = &p->ir->ins[reg];
  if (i->op == ADD || i->op == SUB)
    /* The number of parts bounds the depth. */
    return ++out->parts < BOUND_TERMS &&
           take_apart(p, i->arg[0], negative, out) &&
           take_apart(p, i->arg[1], negative != (i->op == SUB), out);
  if (i->op == CONSTANT && i->value <= UINT32_MAX) {
    *(negative ? &out->less : &out->add) += i->value;
    return true;
  }
  uint16_t name_ = i->op == LOAD ? same_read(p, (uint16_t)reg) : (uint16_t)reg;
  if (negative)
    out->minus[out->nminus++] = name_;
  else
    out->plus[out->nplus++] = name_;
  return true;
}
/* Whether each name in `need` can be paired with one in the two others. Pairs
   are used up. */
static bool covered(const uint16_t *need, unsigned n, uint16_t *a, unsigned na,
                    uint16_t *b, unsigned nb) {
  for (unsigned k = 0; k < n; k++) {
    uint16_t *found = NULL;
    for (unsigned x = 0; x < na && !found; x++)
      found = a[x] == need[k] ? &a[x] : NULL;
    for (unsigned x = 0; x < nb && !found; x++)
      found = b[x] == need[k] ? &b[x] : NULL;
    if (!found)
      return false;
    *found = UINT16_MAX;
  }
  return true;
}
/* Whether high <= low for every value of the names in them. */
static bool below(const Parser *p, unsigned high, unsigned low) {
  Bound h = {0}, l = {0};
  if (!take_apart(p, high, false, &h) || !take_apart(p, low, false, &l) ||
      h.add + l.less > l.add + h.less)
    return false;
  /* low - high = l.plus + h.minus - (l.minus + h.plus) + numbers, and every
     name stands for zero or more. */
  return covered(h.plus, h.nplus, l.plus, l.nplus, h.minus, h.nminus) &&
         covered(l.minus, l.nminus, l.plus, l.nplus, h.minus, h.nminus);
}
void order_slices(Parser *p, const Value *args, unsigned n,
                  unsigned char next[ARGS]) {
  const Inst *slice[ARGS];
  for (unsigned x = 0; x < n; x++) {
    slice[x] = &p->ir->ins[args[x].reg];
    if (settle(&p->types, args[x].type) != VIEW || !args[x].fresh ||
        slice[x]->arg[0] != origin_reg(args[x].root))
      slice[x] = NULL;
  }
  for (unsigned x = 0; x < n; x++) {
    next[x] = 0;
    for (unsigned y = 0; y < n; y++)
      if (y != x && slice[x] && slice[y] && args[x].root == args[y].root &&
          below(p, slice[x]->arg[2], slice[y]->arg[1]))
        next[x] |= (unsigned char)(1u << y);
  }
}
/* Follows "ends before the next begins" from slice a to slice b. No slice ends
   before it begins. */
static bool reaches(const unsigned char *next, unsigned a, unsigned b,
                    unsigned *seen) {
  *seen |= 1u << a;
  if (next[a] >> b & 1)
    return true;
  for (unsigned x = 0; x < ARGS; x++)
    if (next[a] >> x & 1 && !(*seen >> x & 1) && reaches(next, x, b, seen))
      return true;
  return false;
}
bool apart(const unsigned char next[ARGS], unsigned a, unsigned b) {
  unsigned forward = 0, back = 0;
  return reaches(next, a, b, &forward) || reaches(next, b, a, &back);
}
