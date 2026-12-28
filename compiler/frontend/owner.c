/* Owned buffers, and structs that have some, which are owned as a whole. Each
   has one owner, a binding or a temporary, and moves only where the source says
   so. The parser knows on every path which bindings
   still own one: joins keep what every branch kept, and a branch that kept more
   releases the rest at its end. So no flag exists at run time. */
#include "frontend/parser.h"
static void gain(Parser *p, unsigned k) {
  p->kept.bits[k / 64] |= UINT64_C(1) << (k % 64);
}
static void lose(Parser *p, unsigned k) {
  p->kept.bits[k / 64] &= ~(UINT64_C(1) << (k % 64));
}
/* Makes a register the home of a new visible owner. The atom limit bounds how
   many there can be. */
uint16_t enroll(Parser *p, uint32_t reg) {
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
/* A register of its own for what a new binding owns. A temporary already has
   one. */
bool take_owner(Parser *p, const Value *v, uint32_t *reg) {
  *reg = v->reg;
  if (v->fresh)
    return true;
  Inst i = {.op = MOVE, .type = fixed(p, v->type), .at = v->at, .n = 1};
  i.elem = i.type == HEAP ? fixed(p, v->elem) : 0;
  i.arg[0] = v->reg;
  return push(p, i, reg);
}
bool receives(Parser *p, const Value *v, unsigned member_type) {
  if (member_type < BUFFER)
    return is(p, v, (uint16_t)member_type);
  return is(p, v, HEAP) &&
         unify(&p->types, v->elem, (uint16_t)(member_type - BUFFER));
}
/* name.member = value, for a member of an owner. A buffer or an owning struct
   that is replaced is released once the value has been computed. */
bool replace(Parser *p, const Bind *b, Span at, const Path *path_,
             const Value *v) {
  unsigned leaf, part;
  unsigned char type_ = path_->type[path_->n];
  locate(p, path_, &leaf, &part);
  unsigned n = shape_of(p->ir, &p->layout, type_).buffers;
  if (n && viewed_parts(p, b->index, part, n))
    return fail(p, 228, at, "buffer is in use");
  Inst i = {
      .op = REPLACE, .elem = type_, .at = at, .n = 2, .target = leaf};
  i.arg[0] = b->index;
  i.arg[1] = v->reg;
  return push(p, i, NULL);
}
/* name = value, for an owner. What it still holds is released after the value
   has been computed. */
bool refill(Parser *p, const Bind *b, Span at, const Value *v) {
  unsigned k = b->root;
  if (keeps(p, k)) {
    if (viewed_parts(p, b->index, 0, HANDLES))
      return fail(p, 228, at, "buffer is in use");
    if (!drop(p, k, at))
      return false;
  }
  gain(p, k);
  if (v->reg == b->index) /* x = move(x) */
    return true;
  Inst i = {.op = REFILL, .at = at, .n = 2};
  if (fixed(p, b->type) == HEAP)
    i.elem = fixed(p, b->elem);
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
  return b->owner && !keeps(p, b->root) && !fail(p, 226, at, "use after move");
}
bool drop_temps(Parser *p, unsigned from, Span at) {
  while (p->ntemps > from) {
    Inst i = {.op = DROP, .at = at, .n = 1};
    i.arg[0] = p->temp[--p->ntemps];
    if (!push(p, i, NULL))
      return false;
  }
  return true;
}
bool lend(Parser *p, Value *v) {
  const bool text = v->text;
  const Span at = v->at;
  if (v->implied) {
    if (settle(&p->types, v->type) >= TYPE_FIRST)
      return fail(p, 213, at, "owning storage cannot be copied or passed");
    if (!whole(p, v->implied - 1, at, NULL, v))
      return false;
  } else if (v->owner) {
    if (!constrain(&p->types, v->type, BUFFERED))
      return fail(p, 208, at, "type mismatch");
    if (p->ntemps == sizeof p->temp / sizeof *p->temp)
      return fail(p, 2, at, "nesting limit");
    p->temp[p->ntemps++] = v->reg;
    Access a = {.base = v->reg,
                .at = at,
                .elem = v->elem,
                .root = v->reg,
                .lend = true};
    if (!all_of(p, &a, at, v))
      return false;
  } else if (!constrain(&p->types, v->type, WINDOW))
    return fail(p, 208, at, "type mismatch");
  v->text = text;
  v->at = at;
  return true;
}
bool hand_over(Parser *p, Value *v) {
  Bind b = p->bind[v->implied - 1];
  if (!b.owner)
    return fail(p, 213, v->at, "owning storage cannot be copied or passed");
  if (moved_away(p, &b, v->at))
    return false;
  if (viewed_parts(p, b.index, 0, HANDLES))
    return fail(p, 228, v->at, "buffer is in use");
  lose(p, b.root);
  p->moved[b.root] = (uint16_t)v->at.start;
  *v = (Value){.reg = b.index,
               .type = b.type,
               .owner = true,
               .elem = b.elem,
               .root = b.index,
               .text = b.text,
               .at = v->at};
  return true;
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
  if (p->owning && p->kind == '.' && b.type != HEAP) {
    Path path_;
    if (!path(p, id, where, &path_))
      return false;
    unsigned char type_ = path_.type[path_.n];
    return type_ >= BUFFER || owns(&p->types, type_)
               ? fail(p, 229, where, "part of an owner cannot be moved")
               : fail(p, 208, where, "type mismatch");
  }
  if (!b.owner) {
    uint16_t t = settle(&p->types, b.type);
    unsigned x = b.index - p->fn->first;
    /* Only parameters are marked lend, so index is one of their registers. */
    if (b.lend && p->fn->inferred >> x & 1 && !(p->preset >> x & 1)) {
      if (!constrain(&p->types, t, WINDOW | OWNED))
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
  bool used = viewed_parts(p, b.index, 0, HANDLES);
  for (unsigned h = 0; h < p->nheld && !used; h++)
    used = origin_reg(p->held[h]) == b.index;
  if (used)
    return fail(p, 228, where, "buffer is in use");
  lose(p, b.root);
  p->moved[b.root] = (uint16_t)at.start;
  *out = (Value){.reg = b.index,
                 .type = b.type,
                 .owner = true,
                 .elem = b.elem,
                 .root = b.index,
                 .text = b.text,
                 .at = out->at};
  return need(p, ')');
}
