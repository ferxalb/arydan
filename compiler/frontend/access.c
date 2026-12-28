/* Names and what a use of one reaches: a member of a struct, an element or a
   window of storage, a length. */
#include "frontend/parser.h"
/* The field or variant a declaration lists under this name, or -1. */
int member(const Parser *p, const Type *d, unsigned id) {
  const uint16_t *names =
      d->kind == STRUCT ? p->ir->field_name : p->ir->variant_name;
  for (unsigned j = 0; j < d->count; j++)
    if (names[d->first + j] == p->global[id])
      return (int)j;
  return -1;
}
/* '.' is the current token, after a value of this type. Reads the name of a
   field and finds it. Reading a field of an open type decides that type if just
   one struct declared so far has such a field. */
static bool chosen(Parser *p, uint16_t term, unsigned *type_, unsigned *index,
                   Span *field_at) {
  const IR *r = p->ir;
  Span dot = p->tok;
  uint16_t t = settle(&p->types, term);
  if (t < OPEN ? !is_struct(r, t) : !possible(&p->types, t, RECORD | OWNING))
    return fail(p, 208, dot, "type mismatch");
  advance(p);
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  if (t >= OPEN) {
    unsigned found = 0;
    for (unsigned k = 0; k < r->nt; k++)
      if (r->types[k].kind == STRUCT && sees_type(p, k) &&
          member(p, &r->types[k], id) >= 0) {
        if (found)
          return fail(p, 224, dot, "type cannot be inferred");
        found = TYPE_FIRST + k;
      }
    if (!found)
      return fail(p, 219, where, "unknown field or variant");
    if (!unify(&p->types, t, (uint16_t)found))
      return fail(p, 208, dot, "type mismatch");
    t = (uint16_t)found;
  }
  int k = member(p, &r->types[t - TYPE_FIRST], id);
  if (k < 0)
    return fail(p, 219, where, "unknown field or variant");
  *type_ = t;
  *index = (unsigned)k;
  *field_at = where;
  return true;
}
/* An owner of elements, or a slice, which an undecided parameter becomes by
   this use. */
static bool storage(Parser *p, const Bind *b) {
  return b->type == OWN || b->type == VIEW || b->type == HEAP ||
         (b->type >= OPEN &&
          constrain(&p->types, b->type, b->owner ? BUFFERED : WINDOW));
}
static bool index_(Parser *p, uint32_t *out, unsigned depth) {
  Value v;
  if (!expression(p, &v, depth + 1) || !require(p, &v, U64, v.at))
    return false;
  *out = v.reg;
  return true;
}
/* The storage of a binding, or the buffer that a path names in it. */
static Access reach(const Parser *p, const Bind *b, const Path *path_,
                    Span at) {
  Access a = {.base = b->index, .at = at, .elem = b->elem};
  a.root = b->type == OWN || b->owner ? b->index : b->root;
  a.lend = b->type == OWN ? b->mut : b->mut || b->lend;
  if (path_) {
    unsigned leaf, part;
    locate(p, path_, &leaf, &part);
    a.elem = path_->type[path_->n] - BUFFER;
    a.root = origin_of(b->index, part);
    a.part = (uint16_t)part;
  }
  a.text = path_ ? path_text(p, path_) : b->text;
  return a;
}
static bool bound_low(Parser *p, Access *a) {
  return push(p, (Inst){.op = CONSTANT, .type = U64, .at = a->at}, &a->index);
}
static bool bound_high(Parser *p, Access *a) {
  Inst i = {.op = LEN, .type = U64, .at = a->at, .n = 1, .target = a->part};
  i.arg[0] = a->base;
  return push(p, i, &a->high);
}
bool all_of(Parser *p, Access *a, Span at, Value *out) {
  a->slice = true;
  return bound_low(p, a) && bound_high(p, a) && element(p, a, at, out);
}
bool whole(Parser *p, unsigned id, Span at, const Path *path_, Value *out) {
  Bind b = p->bind[id];
  if (moved_away(p, &b, at))
    return false;
  Access a = reach(p, &b, path_, at);
  return all_of(p, &a, at, out);
}
/* '[' is the current token. Emits the operands only, so the caller can still
   decide between a read and a store. */
bool subscript(Parser *p, unsigned id, Span at, const Path *path_, Access *a,
               unsigned depth) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (!path_ && !storage(p, &b))
    return fail(p, 208, at, "type mismatch");
  if (moved_away(p, &b, at))
    return false;
  *a = reach(p, &b, path_, p->tok);
  advance(p);
  bool low = p->kind != TK_DOTS;
  if (low && !index_(p, &a->index, depth))
    return false;
  if (p->kind != TK_DOTS)
    return need(p, ']') && !moved_away(p, &b, at);
  a->slice = true;
  a->at = p->tok;
  if (!low && !bound_low(p, a))
    return false;
  advance(p);
  if (p->kind == ']') {
    if (!bound_high(p, a))
      return false;
  } else if (!index_(p, &a->high, depth))
    return false;
  /* The bounds may have moved the buffer. */
  return need(p, ']') && !moved_away(p, &b, at);
}
bool element(Parser *p, const Access *a, Span at, Value *out) {
  Inst i = {.op = INDEX, .at = a->at, .n = 2, .target = a->part};
  i.arg[0] = a->base;
  i.arg[1] = a->index;
  out->at = at;
  if (!a->slice)
    return emit_open(p, i, a->elem, out);
  i.op = SLICE;
  i.type = VIEW;
  i.elem = fixed(p, a->elem);
  i.n = 3;
  i.arg[2] = a->high;
  if (!emit(p, i, out))
    return false;
  out->elem = a->elem;
  out->root = a->root;
  out->lend = a->lend;
  out->fresh = true;
  return true;
}
/* Whether what follows the '.' is no field: a method, or `len` of a buffer. */
static bool path_ends(const Parser *p, const Path *path_, unsigned type_) {
  return path_->n && (type_ >= BUFFER || method_follows(p));
}
/* '.' is the current token. */
bool path(Parser *p, unsigned id, Span at, Path *path_) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (moved_away(p, &b, at))
    return false;
  path_->n = 0;
  uint16_t next = b.type;
  while (p->kind == '.' && !(p->modern && path_ends(p, path_, next))) {
    unsigned t, k;
    Span where;
    if (!chosen(p, next, &t, &k, &where))
      return false;
    /* A struct nests less deeply than every struct that contains it, so a path
       cannot be longer than the nesting limit. */
    next = p->ir->field_type[p->ir->types[t - TYPE_FIRST].first + k];
    path_->type[path_->n] = (unsigned char)t;
    path_->member[path_->n] = (uint16_t)k;
    path_->type[++path_->n] = (unsigned char)next;
  }
  /* A field has shown that this is an owner, so the function is read again. */
  return b.owner || !p->owning || !owns(&p->types, b.type) ||
         fail(p, 208, at, "type mismatch");
}
static bool text_field(const Parser *p, unsigned k) {
  return p->front->text_field[k / 64] >> (k % 64) & 1;
}
bool path_text(const Parser *p, const Path *path_) {
  return path_->n &&
         text_field(p, p->ir->types[path_->type[path_->n - 1] - TYPE_FIRST]
                               .first +
                           path_->member[path_->n - 1]);
}
bool path_opens(const Parser *p, const Path *path_) {
  return p->kind == '[' && path_->type[path_->n] >= BUFFER;
}
void locate(const Parser *p, const Path *path_, unsigned *leaf,
            unsigned *part) {
  *leaf = *part = 0;
  for (unsigned k = 0; k < path_->n; k++) {
    unsigned j =
        p->ir->types[path_->type[k] - TYPE_FIRST].first + path_->member[k];
    *leaf += p->layout.leaf[j];
    *part += p->layout.buffer[j];
  }
}
static bool field(Parser *p, unsigned base, unsigned k, unsigned type_, Span at,
                  Value *out) {
  Inst i = {.op = FIELD,
            .type = (unsigned char)type_,
            .at = at,
            .n = 1,
            .target = (uint16_t)k};
  i.arg[0] = base;
  return emit(p, i, out);
}
/* The value of the binding, then of its fields. A member of an owner is copied
   out by itself, and only if it owns nothing. */
bool path_value(Parser *p, unsigned id, Span at, const Path *path_,
                Value *out) {
  Bind b = p->bind[id];
  out->at = at;
  if (b.owner) {
    unsigned leaf, part;
    unsigned char member_ = path_->type[path_->n];
    if (member_ >= BUFFER && (p->whole || p->modern)) {
      if (!whole(p, id, at, path_, out))
        return false;
      out->text = path_text(p, path_);
      return true;
    }
    if (p->modern && is_struct(p->ir, member_) &&
        p->front->type_meta[member_ - TYPE_FIRST] == 2 && p->kind == '.') {
      bool handled = false;
      locate(p, path_, &leaf, &part);
      if (!list_at_place(p, b.index, member_, leaf, part, at, 0, &handled, out))
        return false;
      if (handled)
        return true;
    }
    if (member_ >= BUFFER || owns(&p->types, member_))
      return fail(p, 213, at, "owning storage cannot be copied or passed");
    locate(p, path_, &leaf, &part);
    Inst i = {.op = EXTRACT,
              .type = member_,
              .at = at,
              .n = 1,
              .target = leaf};
    i.arg[0] = b.index;
    return emit(p, i, out);
  }
  if (b.mut) {
    if (!initialized(p, b.index))
      return fail(p, 210, at, "binding may be uninitialized");
    if (!load_slot(p, b.index, b.type, at, out))
      return false;
  } else {
    *out = (Value){.reg = b.index, .type = b.type, .at = at};
  }
  for (unsigned k = 0; k < path_->n; k++)
    if (!field(p, out->reg, path_->member[k], path_->type[k + 1], at, out))
      return false;
  return true;
}
bool member_value(Parser *p, unsigned id, Span at, const Path *path_,
                  Value *out, unsigned depth) {
  if (!path_opens(p, path_))
    return path_value(p, id, at, path_, out);
  Access a;
  return subscript(p, id, at, path_, &a, depth) && element(p, &a, at, out);
}
/* len(name) or len(name[low..high]), where a path may follow the name of an
   owning struct. */
bool length_of(Parser *p, Value *out, unsigned depth) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '('))
    return false;
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  uint32_t base = p->bind[id].index;
  unsigned leaf, part = 0;
  Path path_ = {0};
  const Bind *b = &p->bind[id];
  if (p->kind == '.' && b->type != HEAP &&
      (b->owner || (p->owning && b->type >= OPEN))) {
    if (!path(p, id, where, &path_))
      return false;
    if (path_.type[path_.n] < BUFFER)
      return fail(p, 208, where, "type mismatch");
    p->ir->terms += path_.n;
    if (!terms_fit(p, 0))
      return fail(p, 2, where, "too many terms");
    locate(p, &path_, &leaf, &part);
  }
  if (p->kind == '[') {
    Access a;
    Value v;
    part = 0;
    if (!subscript(p, id, where, path_.n ? &path_ : NULL, &a, depth) ||
        !element(p, &a, where, &v))
      return false;
    if (v.type != VIEW)
      return fail(p, 208, where, "type mismatch");
    base = v.reg;
  } else if (!p->bind[id].type)
    return fail(p, 204, where, "unknown local");
  else if (!path_.n && !storage(p, &p->bind[id]))
    return fail(p, 208, where, "type mismatch");
  if (moved_away(p, &p->bind[id], where))
    return false;
  Inst i = {.op = LEN, .type = U64, .at = at, .n = 1, .target = (uint16_t)part};
  i.arg[0] = base;
  return need(p, ')') && emit(p, i, out);
}
/* The field reads that follow a primary. */
bool reads(Parser *p, Value *out) {
  while (p->kind == '.' && !(p->modern && method_follows(p))) {
    Span at = out->at, where;
    unsigned t, k;
    Span dot = p->tok;
    if (!chosen(p, out->type, &t, &k, &where))
      return false;
    /* A member cannot leave an owner that nothing keeps. A parameter that is
       shown here to be an owner has its function read again. */
    if (p->owning && owns(&p->types, (uint16_t)t))
      return fail(p, 208, dot, "type mismatch");
    if (!counted(p, where) ||
        !field(p, out->reg, k,
               p->ir->field_type[p->ir->types[t - TYPE_FIRST].first + k], where,
               out))
      return false;
    out->at = at;
  }
  return true;
}
