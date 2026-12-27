/* Constants that a loop asks for again and again and that no instruction can
   carry, in registers that no value needs there. Each would be ten bytes of
   code in every turn. Values come first: only what the allocator left over is
   used, so nothing goes to the frame for a constant. The registers are set by
   the one block that leads into the loop, and the claim says for each block of
   the loop that they still hold what they did. */
#include "backend/native/reciprocal.h"
#include "backend/native/x64/build.h"
enum { LOOPS_MOST = 64, WANTED = 6, MACHINE_REGISTERS = 27 };
/* The constant that select.c needs in a register for an instruction, besides
   operands that it cannot carry. */
static bool wants(const Work *w, unsigned at, uint64_t *v) {
  const Inst *i = &w->p->ins[at];
  uint64_t c;
  Reciprocal by;
  if (i->type != U64 && !(is_integer(i->type) && !is_signed(i->type)))
    return false;
  if (i->n != 2 || w->role[value_of(w, at)] == ROLE_ALIAS ||
      divided_before(w, at))
    return false;
  unsigned lhs = i->arg[0], rhs = i->arg[1];
  const bool comm = i->op == ADD || i->op == MUL ||
                    (i->op >= BAND && i->op <= BXOR);
  if (comm && constant_value(w, lhs, &c) && !constant_value(w, rhs, &c)) {
    unsigned swap = lhs;
    lhs = rhs;
    rhs = swap;
  }
  if (constant_value(w, lhs, &c) || !constant_value(w, rhs, &c))
    return false;
  if (i->op == DIV || i->op == REM) {
    if (!reciprocal(64, c, &by))
      return false;
    *v = by.multiplier;
    return !encodes(*v);
  }
  if (i->op == MUL && i->type == U64 && !leaves(w, at, OMIT_FIRST) &&
      limits_product(c)) {
    *v = UINT64_MAX / c;
    return !encodes(*v);
  }
  *v = c;
  return (i->op == ADD || i->op == SUB || (i->op >= BAND && i->op <= BXOR)) &&
         !encodes(c);
}
/* The most wanted of the blocks from `first` to `last`, the earliest first
   among equals. */
static unsigned most_wanted(const Work *w, uint32_t first, uint32_t last,
                            uint64_t out[WANTED]) {
  enum { SEEN = 16 };
  uint64_t value[SEEN], v;
  unsigned count[SEEN], n = 0, chosen = 0;
  const Block *block = &w->p->blocks[w->f->block];
  for (uint32_t b = first; b <= last; b++)
    for (unsigned at = block[b].first; at < block[b].end; at++) {
      if (!wants(w, at, &v))
        continue;
      unsigned k = 0;
      while (k < n && value[k] != v)
        k++;
      if (k == SEEN)
        continue;
      if (k == n) {
        value[n] = v;
        count[n++] = 0;
      }
      count[k]++;
    }
  while (chosen < WANTED) {
    unsigned best = SEEN;
    for (unsigned k = 0; k < n; k++)
      if (count[k] && (best == SEEN || count[k] > count[best]))
        best = k;
    if (best == SEEN)
      break;
    out[chosen++] = value[best];
    count[best] = 0;
  }
  return chosen;
}
static uint32_t position(const Work *w, unsigned instruction) {
  return 2 * (instruction - w->f->first) + 1;
}
/* Puts them where nothing lives from the end of the block before the loop to
   the end of the loop. */
static void settle(Work *w, const Registers *r, uint32_t before, uint32_t first,
                   uint32_t last) {
  uint64_t value[WANTED];
  unsigned n = most_wanted(w, first, last, value), chosen = 0;
  if (!n)
    return;
  const Block *block = &w->p->blocks[w->f->block];
  const uint32_t from = position(w, block[before].end),
                 to = position(w, block[last].end);
  bool busy[MACHINE_REGISTERS] = {false};
  for (uint32_t v = 0; v < w->values; v++)
    if (w->role[v] == ROLE_PLACE && w->place[v] >= PLACE_REG &&
        w->place[v] < PLACE_FRAME && w->from[v] <= to && w->to[v] >= from)
      busy[w->place[v] - PLACE_REG] = true;
  const bool calls = w->calls[block[last].end - w->f->first] !=
                     w->calls[block[first].first - w->f->first];
  for (unsigned k = calls ? r->nscratch : 0;
       k < r->nscratch + r->nkept && chosen < n && w->nsteady < STEADY; k++) {
    unsigned reg = k < r->nscratch ? r->scratch[k] : r->kept[k - r->nscratch];
    if (busy[reg])
      continue;
    w->steady[w->nsteady++] = (Steady){.first = first,
                                       .last = last,
                                       .before = before,
                                       .reg = reg,
                                       .value = value[chosen++]};
  }
}
void x64_steady(Work *w, const Registers *r) {
  const Block *block = &w->p->blocks[w->f->block];
  const uint32_t base = w->f->block;
  w->nsteady = 0;
  if (w->every_check)
    return;
  /* The ways back, by where they end, for the innermost loops only: the last
     one that was closed must not lie within this one. */
  uint32_t done = 0; /* no block below this one is looked at again */
  unsigned loops = 0;
  for (uint32_t b = 0; b < w->blocks && loops < LOOPS_MOST; b++) {
    uint32_t to[2] = {block[b].to - base, block[b].other - base};
    unsigned n = block[b].term == JUMP ? 1 : block[b].term == BRANCH ? 2 : 0;
    uint32_t head = NOWHERE;
    for (unsigned k = 0; k < n; k++)
      if (to[k] <= b && (head == NOWHERE || to[k] < head))
        head = to[k];
    if (head == NOWHERE)
      continue;
    const bool inner = head >= done && head;
    done = b + 1;
    if (!inner)
      continue;
    loops++;
    /* The loop is entered at its head, from one block before it, and all that
       leads into it from elsewhere is that. */
    uint32_t before = NOWHERE;
    bool simple = true;
    for (uint32_t j = 0; j < w->blocks && simple; j++) {
      const bool within = j >= head && j <= b;
      const unsigned ways = block[j].term == JUMP     ? 1
                            : block[j].term == BRANCH ? 2
                                                      : 0;
      for (unsigned k = 0; k < ways && !within; k++) {
        const uint32_t there = (k ? block[j].other : block[j].to) - base;
        if (there < head || there > b)
          continue;
        simple =
            there == head && j < head && (before == NOWHERE || before == j);
        before = j;
        if (!simple)
          break;
      }
    }
    if (simple && before != NOWHERE)
      settle(w, r, before, head, b);
  }
}
