/* Which storage the arguments of a call reach together, and in what order
   regions open and close. Both are read from EryIR again here, and what the
   validator made of them is not asked for.

   A window ends before another begins if the bound where it ends is at most the
   one where the other begins. Each bound is taken apart into sums and
   differences that trap instead of wrapping, so what is left of both can be
   compared as whole numbers. This needs no path: a value is only known at a
   call if every way there has made it, and the values it was made from were
   known then. */
#include "backend/check/witness.h"
#include <string.h>
/* Most parts of one bound, and most of two. */
enum { PARTS = 16, BOTH = 2 * PARTS };
/* `reg` counted `times`, which may be below 0. */
typedef struct {
  uint32_t reg[BOTH];
  int times[BOTH];
  unsigned n;
  int64_t number;
} Difference;
/* For each LOAD the first of its block that reads the same value. */
static void find_readings(Witness *w) {
  const Function *f = w->f;
  w->read_known = true;
  for (unsigned b = f->block; b < f->block_end; b++) {
    const Block *block = &w->p->blocks[b];
    for (unsigned s = 0; s < f->slot_end - f->slot; s++)
      w->reading[s] = NO_WINDOW;
    for (unsigned r = block->first; r < block->end; r++) {
      const Inst *i = &w->p->ins[r];
      if (i->op != LOAD && i->op != STORE)
        continue;
      uint32_t *now = &w->reading[i->target - f->slot];
      if (i->op == STORE)
        *now = NO_WINDOW;
      else {
        if (*now == NO_WINDOW)
          *now = r;
        w->reads[r - f->first] = *now;
      }
    }
  }
}
static void count_part(Difference *d, uint32_t reg, int times) {
  for (unsigned k = 0; k < d->n; k++)
    if (d->reg[k] == reg) {
      d->times[k] += times;
      return;
    }
  d->reg[d->n] = reg;
  d->times[d->n++] = times;
}
/* Adds `times` a bound. False if that takes too many parts, as one that is made
   from itself always does. */
static bool take_apart(const Witness *w, Difference *d, uint32_t bound,
                       int times) {
  uint32_t left[PARTS];
  int sign[PARTS];
  unsigned n = 1, parts = 1;
  left[0] = bound;
  sign[0] = times;
  while (n) {
    uint32_t reg = left[--n];
    int by = sign[n];
    const Inst *i = &w->p->ins[reg];
    if (i->type == U64 && (i->op == ADD || i->op == SUB)) {
      if (++parts > PARTS)
        return false;
      left[n] = i->arg[1];
      sign[n++] = i->op == SUB ? -by : by;
      left[n] = i->arg[0];
      sign[n++] = by;
    } else if (i->type == U64 && i->op == CONSTANT && i->value <= UINT32_MAX)
      d->number += by * (int64_t)i->value;
    else
      count_part(d, i->op == LOAD ? w->reads[reg - w->f->first] : reg, by);
  }
  return true;
}
/* Whether the first window ends no later than the second begins. */
static bool precedes(const Witness *w, const Inst *first, const Inst *second) {
  Difference d = {.n = 0};
  if (!take_apart(w, &d, second->arg[1], 1) ||
      !take_apart(w, &d, first->arg[2], -1) || d.number < 0)
    return false;
  for (unsigned k = 0; k < d.n; k++)
    if (d.times[k] < 0)
      return false;
  return true;
}
/* The window that an argument is, if its bounds count from where the storage
   itself begins. */
static const Inst *window_of(const Witness *w, unsigned reg) {
  const Inst *i = &w->p->ins[reg];
  bool made = i->op == SLICE || i->op == BORROW;
  return made && i->arg[0] - w->f->first == w->root[reg - w->f->first] ? i
                                                                       : NULL;
}
static bool same_storage(const Witness *w, unsigned a, unsigned b) {
  a -= w->f->first;
  b -= w->f->first;
  return w->root[a] == w->root[b] && w->part[a] == w->part[b];
}
/* Whether windows a and b of a call have nothing in common. Every window has
   been made, so none ends before it begins, and one that ends before a third,
   which ends before b, ends before b. */
static bool disjoint(Witness *w, const Inst *call, unsigned a, unsigned b) {
  if (!w->read_known)
    find_readings(w);
  for (unsigned way = 0; way < 2; way++) {
    unsigned from = way ? b : a, to = way ? a : b;
    uint32_t reached = UINT32_C(1) << from, done = 0;
    while (reached != done) {
      unsigned x = 0;
      while (!((reached & ~done) >> x & 1))
        x++;
      done |= UINT32_C(1) << x;
      const Inst *first = window_of(w, call->arg[x]);
      for (unsigned y = 0; first && y < call->n; y++) {
        if (reached >> y & 1 || !reference(w->p->ins[call->arg[y]].type) ||
            !same_storage(w, call->arg[x], call->arg[y]))
          continue;
        const Inst *second = window_of(w, call->arg[y]);
        if (second && precedes(w, first, second))
          reached |= UINT32_C(1) << y;
      }
    }
    if (reached >> to & 1)
      return true;
  }
  return false;
}
bool kept_apart(Witness *w, const Inst *i, unsigned first) {
  _Static_assert(ARGS <= 32, "a bit for each argument");
  for (unsigned n = 0; n < i->n; n++) {
    unsigned type = w->p->ins[first + n].type, of = i->arg[n];
    bool owner = owner_type(w, type);
    if (type == LOAN && w->p->ins[of].type == VIEW)
      return refuse(w, "a view is lent for writing");
    if (!owner && type != LOAN)
      continue;
    for (unsigned m = 0; m < i->n; m++) {
      unsigned with = i->arg[m], other = w->p->ins[with].type;
      if (m == n)
        continue;
      if (owner_type(w, other) || (owner && reference(other))) {
        if (w->root[with - w->f->first] == w->root[of - w->f->first])
          return refuse(w, "an owner is handed over and used at once");
      } else if (reference(other) && same_storage(w, of, with) &&
                 !disjoint(w, i, n, m))
        return refuse(w, "storage is lent for writing and used at once");
    }
  }
  return true;
}
/* The regions that are open. Each knows the one around it, which is the same
   wherever it is opened. */
static bool in_order(Witness *w, unsigned b) {
  const Function *f = w->f;
  const Block *block = &w->p->blocks[f->block + b];
  uint32_t open = w->open[b];
  for (unsigned r = block->first; r < block->end; r++) {
    const Inst *i = &w->p->ins[r];
    if (i->op == REGION_ENTER) {
      for (uint32_t k = open; k; k = w->around[k])
        if (k == i->target)
          return refuse(w, "a region opens that is open");
      if (w->around[i->target] != NO_WINDOW && w->around[i->target] != open)
        return refuse(w, "a region opens inside of two others");
      w->around[i->target] = open;
      open = i->target;
    } else if (i->op == REGION_EXIT || i->op == ALLOC) {
      if (!open || open != i->target)
        return refuse(w, i->op == ALLOC
                             ? "a buffer is not of the innermost region"
                             : "a region closes before one inside of it");
      open = i->op == ALLOC ? open : w->around[open];
    }
  }
  if (block->term == RETURN)
    return !open || refuse(w, "a function returns and leaves a region open");
  for (unsigned e = 0; e < (block->term == BRANCH ? 2 : 1); e++) {
    uint32_t *next = &w->open[(e ? block->other : block->to) - f->block];
    if (*next != NO_WINDOW && *next != open)
      return refuse(w, "two ways to a block have other regions open");
    *next = open;
  }
  return true;
}
bool regions_nest(Witness *w) {
  const Function *f = w->f;
  unsigned n = f->block_end - f->block;
  bool any = false;
  for (unsigned r = f->first; r < f->end; r++) {
    const Inst *i = &w->p->ins[r];
    if (i->op != REGION_ENTER && i->op != REGION_EXIT && i->op != ALLOC)
      continue;
    if (!i->target || i->target > w->p->nr)
      return refuse(w, "a region does not exist");
    any = true;
    w->around[i->target] = NO_WINDOW;
  }
  if (!any)
    return true;
  memset(w->visited, 0, n);
  for (unsigned b = 0; b < n; b++)
    w->open[b] = b ? NO_WINDOW : 0;
  for (bool again = true; again;) {
    again = false;
    for (unsigned b = 0; b < n; b++)
      if (!w->visited[b] && w->open[b] != NO_WINDOW) {
        w->visited[b] = 1;
        again = true;
        if (!in_order(w, b))
          return false;
      }
  }
  for (unsigned b = 0; b < n; b++) {
    const Block *block = &w->p->blocks[f->block + b];
    for (unsigned r = block->first; !w->visited[b] && r < block->end; r++)
      if (w->p->ins[r].op == REGION_ENTER || w->p->ins[r].op == REGION_EXIT ||
          w->p->ins[r].op == ALLOC)
        return refuse(w, "a region is used where nothing leads");
  }
  return true;
}
