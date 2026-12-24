/* What one call may be given together. Storage that a callee can write, or
   keep, is reached by no other argument. Two windows of one origin may still be
   given together when the instructions that compute their bounds show that one
   ends before the other begins. Nothing in EryIR claims so: the proof is made
   here, from those instructions, and a pair without one is rejected.

   The proof does not depend on paths. A bound is defined on every path to its
   window and the window on every path to the call, so whenever the call runs,
   every register the proof mentions still holds the value the window was made
   from. The path conditions establish that separately. */
#include "ir/validator.h"
#include <string.h>
/* The first LOAD of a block that has read the value a LOAD reads, itself if
   there is none. A slot changes only by STORE, and a block runs in one go. */
static void name_loads(const Flow *o) {
  const IR *p = o->p;
  uint32_t last[SLOTS]; /* by the function's own slot */
  for (unsigned s = 0; s < o->f->slot_end - o->f->slot; s++)
    last[s] = NONE;
  for (unsigned b = o->f->block; b < o->f->block_end; b++)
    for (unsigned j = p->blocks[b].first; j < p->blocks[b].end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == STORE)
        last[i->target - o->f->slot] = NONE;
      else if (i->op == LOAD) {
        /* Another block's LOAD does not count. */
        uint32_t *first = &last[i->target - o->f->slot];
        if (*first == NONE || *first < p->blocks[b].first)
          *first = j;
        o->extent[j] = *first;
      }
    }
}
/* A sum of registers, each counted with a sign, and a number. */
typedef struct {
  unsigned n;
  uint32_t reg[2 * BOUND_TERMS];
  int count[2 * BOUND_TERMS];
  int64_t number;
} Sum;
static void collect(Sum *s, unsigned reg, int sign) {
  unsigned k = 0;
  while (k < s->n && s->reg[k] != reg)
    k++;
  if (k == s->n) {
    s->reg[s->n] = reg;
    s->count[s->n++] = 0;
  }
  s->count[k] += sign;
}
/* Adds a bound, or subtracts it. Checked u64 addition and subtraction trap
   instead of wrapping, so the sum is exact. False if the bound has more than
   BOUND_TERMS parts, which also ends a cycle of registers that define each
   other. */
static bool expand(const Flow *o, Sum *s, unsigned bound, int sign) {
  struct {
    uint32_t reg;
    int sign;
  } part[BOUND_TERMS] = {{bound, sign}};
  for (unsigned n = 1, k = 0; k < n;) {
    const Inst *i = &o->p->ins[part[k].reg];
    if ((i->op == ADD || i->op == SUB) && i->type == U64) {
      if (n == BOUND_TERMS)
        return false;
      part[n].reg = i->arg[1];
      part[n++].sign = i->op == ADD ? part[k].sign : -part[k].sign;
      part[k].reg = i->arg[0];
      continue;
    }
    if (i->op == CONSTANT && i->type == U64 && i->value <= UINT32_MAX)
      s->number += part[k].sign * (int64_t)i->value;
    else
      collect(s, i->op == LOAD ? o->extent[part[k].reg] : part[k].reg,
              part[k].sign);
    k++;
  }
  return true;
}
/* A register made by slicing storage directly. */
static bool window(const Inst *i) { return i->op == SLICE || i->op == BORROW; }
/* Whether window a ends where window b begins, or before: the low bound of b
   less the high bound of a has no negative part. */
static bool before(const Flow *o, const Inst *a, const Inst *b) {
  Sum s = {0};
  if (!expand(o, &s, b->arg[1], 1) || !expand(o, &s, a->arg[2], -1))
    return false;
  bool least = s.number >= 0;
  for (unsigned k = 0; k < s.n; k++)
    least &= s.count[k] >= 0;
  return least;
}
/* Which arguments with this origin end before which others begin, by bit. Every
   window of the call has been made when it runs, so each has a low bound not
   above its high one, and "ends before" may be followed from one window to the
   next. */
static void order(const Flow *o, const Inst *call, unsigned origin,
                  unsigned after[ARGS]) {
  const Inst *in[ARGS] = {NULL};
  memset(after, 0, ARGS * sizeof *after);
  for (unsigned x = 0; x < call->n; x++) {
    const Inst *i = &o->p->ins[call->arg[x]];
    /* Ranges are comparable if they count from the same register. */
    in[x] = window(i) && o->root[call->arg[x]] == origin &&
                    i->arg[0] == (origin & ORIGIN_REG)
                ? i
                : NULL;
  }
  for (unsigned x = 0; x < call->n; x++)
    for (unsigned y = 0; y < call->n; y++)
      if (x != y && in[x] && in[y] && before(o, in[x], in[y]))
        after[x] |= 1u << y;
  for (unsigned m = 0; m < call->n; m++)
    for (unsigned x = 0; x < call->n; x++)
      if (after[x] >> m & 1)
        after[x] |= after[m];
}
bool valid_separation(Flow *o) {
  const IR *p = o->p;
  bool named = false;
  for (unsigned j = o->f->first; j < o->f->end; j++) {
    const Inst *i = &p->ins[j];
    if (i->op != CALL)
      continue;
    const Inst *parameter = &p->ins[p->f[i->target].first];
    unsigned ordered = NONE, after[ARGS];
    for (unsigned a = 0; a < i->n; a++) {
      bool taken = is_owner(p, o->layout, parameter[a].type);
      if (!taken && parameter[a].type != LOAN)
        continue;
      unsigned origin = o->root[i->arg[a]];
      for (unsigned b = 0; b < i->n; b++) {
        bool other = is_owner(p, o->layout, parameter[b].type);
        if (b == a || (!other && !reference(parameter[b].type)))
          continue;
        unsigned also = o->root[i->arg[b]];
        /* An owner goes as a whole, and with it every buffer it has. */
        if (taken || other) {
          if ((origin & ORIGIN_REG) == (also & ORIGIN_REG))
            return false;
          continue;
        }
        if (origin != also)
          continue;
        if (!named)
          name_loads(o);
        named = true;
        if (ordered != origin)
          order(o, i, origin, after);
        ordered = origin;
        if (!((after[a] >> b | after[b] >> a) & 1))
          return false;
      }
    }
  }
  return true;
}
