/* Owned buffers. A buffer has one owner, a binding or a temporary, and moves
   only where the source says so. The parser knows on every path which bindings
   still own one: joins keep what every branch kept, and a branch that kept more
   releases the rest at its end. So no flag exists at run time. */
#include "frontend/parser.h"
static void gain(Parser *p, unsigned k) {
  p->kept.bits[k / 64] |= UINT64_C(1) << (k % 64);
}
static void lose(Parser *p, unsigned k) {
  p->kept.bits[k / 64] &= ~(UINT64_C(1) << (k % 64));
}
/* Makes a register the buffer of a new visible owner. The atom limit bounds how
   many there can be. */
uint16_t enroll(Parser *p, uint16_t reg) {
  unsigned k = p->nowners++;
  p->owner[k] = reg;
  gain(p, k);
  return (uint16_t)k;
}
static bool drop(Parser *p, unsigned k, Span at) {
  Inst i = {.op = DROP, .at = at, .n = 1};
  i.arg[0] = p->owner[k];
  return push(p, i, NULL);
}
/* A register of its own for the buffer of a new binding. A temporary already
   has one. */
bool take_owner(Parser *p, const Value *v, uint16_t *reg) {
  *reg = v->reg;
  if (v->fresh)
    return true;
  Inst i = {
      .op = MOVE, .type = HEAP, .elem = fixed(p, v->elem), .at = v->at, .n = 1};
  i.arg[0] = v->reg;
  return push(p, i, reg);
}
/* name = value, for an owner. What it still holds is released after the value
   has been computed. */
bool refill(Parser *p, const Bind *b, Span at, const Value *v) {
  unsigned k = b->root;
  if (keeps(p, k)) {
    if (viewed(p, b->index))
      return fail(p, 228, at, "buffer is in use");
    if (!drop(p, k, at))
      return false;
  }
  gain(p, k);
  if (v->reg == b->index) /* x = move(x) */
    return true;
  Inst i = {.op = REFILL, .elem = fixed(p, b->elem), .at = at, .n = 2};
  i.arg[0] = b->index;
  i.arg[1] = v->reg;
  return push(p, i, NULL);
}
/* Releases every owner from this position on, the last declared first. The
   caller ends the path or the scope. */
bool drop_owners(Parser *p, unsigned from, Span at) {
  for (unsigned k = p->nowners; k > from; k--)
    if (keeps(p, k - 1) && !drop(p, k - 1, at))
      return false;
  return true;
}
/* Ends the scope of every owner from this position on. */
void forget_owners(Parser *p, unsigned from) {
  while (p->nowners > from)
    lose(p, --p->nowners);
}
/* Releases the owners that another path into the same join has given up. */
bool drop_except(Parser *p, const Kept *other, Span at) {
  for (unsigned k = p->nowners; k > 0; k--)
    if (keeps(p, k - 1) && !(other->bits[(k - 1) / 64] >> ((k - 1) % 64) & 1)) {
      if (!drop(p, k - 1, at))
        return false;
      lose(p, k - 1);
    }
  return true;
}
bool moved_away(Parser *p, const Bind *b, Span at) {
  return b->type == HEAP && !keeps(p, b->root) &&
         !fail(p, 226, at, "use after move");
}
/* move(name), with the '(' consumed. A parameter without a type that is moved
   is an owner. Its earlier uses were read as uses of a slice, so the function
   is read again with that known. */
bool transfer(Parser *p, Span at, Value *out) {
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, where, "unknown local");
  if (b.type != HEAP) {
    uint16_t t = settle(&p->types, b.type);
    unsigned x = b.index - p->fn->first;
    /* Only parameters are marked lend, so index is one of their registers. */
    if (b.lend && p->fn->inferred >> x & 1) {
      if (!constrain(&p->types, t, WINDOW))
        return fail(p, 208, where, "type mismatch");
      p->owned |= 1u << x;
      p->again = true;
      return false;
    }
    if (t == OWN || t == VIEW)
      return fail(p, 227, where, "storage has no owner of its own to move");
    return fail(p, 208, where, "type mismatch");
  }
  if (moved_away(p, &b, where))
    return false;
  bool used = viewed(p, b.index);
  for (unsigned h = 0; h < p->nheld && !used; h++)
    used = p->held[h] == b.index;
  if (used)
    return fail(p, 228, where, "buffer is in use");
  lose(p, b.root);
  p->moved[b.root] = (uint16_t)at.start;
  *out = (Value){.reg = b.index,
                 .type = HEAP,
                 .elem = b.elem,
                 .root = b.index,
                 .at = out->at};
  return need(p, ')');
}
