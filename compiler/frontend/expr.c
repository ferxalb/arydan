#include "frontend/parser.h"
#include <string.h>
static bool require(Parser *p, const Value *v, unsigned t, Span at) {
  return is(p, v, (uint16_t)t) || fail(p, 208, at, "type mismatch");
}
/* A new register's value: nothing lent, nothing it was made from. */
static inline void made(Value *out, uint16_t type, unsigned char elem) {
  *out = (Value){.type = type, .elem = elem, .at = out->at};
}
static bool emit(Parser *p, Inst i, Value *out) {
  made(out, i.type, i.type == VIEW ? i.elem : 0);
  return push(p, i, &out->reg);
}
/* A result of a type that may still be open. */
static bool emit_open(Parser *p, Inst i, uint16_t term, Value *out) {
  i.type = fixed(p, term);
  made(out, term, 0);
  return push(p, i, &out->reg);
}
static bool load(Parser *p, uint16_t slot, uint16_t term, Span at, Value *out) {
  return emit_open(p, (Inst){.op = LOAD, .at = at, .target = slot}, term, out);
}
/* One more atom or member access. */
static bool counted(Parser *p, Span at) {
  return ++p->ir->terms <= TERMS || fail(p, 2, at, "too many terms");
}
static bool spelled(const Parser *p, unsigned id, const char *s) {
  Span a = p->names[id];
  size_t n = a.end - a.start;
  return strlen(s) == n && !memcmp(p->src + a.start, s, n);
}
/* The field or variant a declaration lists under this name, or -1. */
static int member(const Parser *p, const Type *d, unsigned id) {
  const uint16_t *names =
      d->kind == STRUCT ? p->ir->field_name : p->ir->variant_name;
  for (unsigned j = 0; j < d->count; j++)
    if (names[d->first + j] == id)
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
  if (t < OPEN ? !is_struct(r, t) : !possible(&p->types, t, RECORD))
    return fail(p, 208, dot, "type mismatch");
  advance(p);
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  if (t >= OPEN) {
    unsigned found = 0;
    for (unsigned k = 0; k < r->nt; k++)
      if (r->types[k].kind == STRUCT && member(p, &r->types[k], id) >= 0) {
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
/* The storage behind a loan is a parameter of this function: record that the
   parameter itself must be exclusive. */
void written(Parser *p, unsigned root) {
  unsigned x = root - p->fn->first;
  if (root >= p->fn->first && x < p->fn->arity)
    p->exclusive |= 1u << x;
}
/* Does a named slice, other than the parameter itself, read this storage? */
bool viewed(Parser *p, unsigned root) {
  for (unsigned s = 0; s < p->nscope; s++) {
    const Bind *held = &p->bind[p->scope[s]];
    if (held->root == root && !held->lend &&
        settle(&p->types, held->type) == VIEW)
      return true;
  }
  return false;
}
/* Turns the arguments for exclusive parameters into loans. For the length of
   the call nothing else may reach the storage: no other argument, no argument
   that an enclosing call already holds and no named slice. Overlap is decided
   by storage, whatever the ranges. */
static bool loans(Parser *p, const Function *g, const Inst *call,
                  const Value *args, unsigned outer) {
  for (unsigned x = 0; x < call->n; x++) {
    if (p->ir->ins[g->first + x].type != LOAN)
      continue;
    const Value *a = &args[x];
    if (!a->lend)
      return fail(p, 225, a->at, "exclusive loan needs writable storage");
    bool shared = viewed(p, a->root);
    for (unsigned y = 0; y < call->n && !shared; y++)
      shared = y != x && args[y].root == a->root &&
               settle(&p->types, args[y].type) == VIEW;
    for (unsigned h = 0; h < outer && !shared; h++)
      shared = p->held[h] == a->root;
    if (shared)
      return fail(p, 223, a->at, "exclusive loan of storage in use");
    written(p, a->root);
    if (a->fresh) {
      p->ir->ins[a->reg].op = BORROW;
      p->ir->ins[a->reg].type = LOAN;
    }
  }
  return true;
}
/* An argument has its parameter's type and, if that is a slice, its element
   type. A position of open type constrains both sides, so every call of one
   function sees the same signature. */
static bool fits(Parser *p, const Value *arg, unsigned k, unsigned x) {
  const Inst *param = &p->ir->ins[p->ir->f[k].first + x];
  uint16_t want = param->type == LOAN ? VIEW
                  : param->type       ? param->type
                                      : term_of(k, x);
  if (!is(p, arg, want))
    return false;
  if (arg->type < OPEN && arg->type != VIEW && arg->type != HEAP)
    return true;
  uint16_t elem = param->elem ? param->elem : term_of(k, ELEMENT + x);
  return arg->elem == elem ||
         (arg->type != HEAP && !possible(&p->types, arg->type, WINDOW)) ||
         unify(&p->types, arg->elem, elem);
}
/* A new buffer that no binding holds yet. */
static bool owned(Parser *p, Inst i, uint16_t elem, Value *out) {
  if (!emit(p, i, out))
    return false;
  out->elem = elem;
  out->root = out->reg;
  out->fresh = true;
  return true;
}
static bool call(Parser *p, int k, Span at, Value *out, unsigned depth) {
  if (k < 0)
    return fail(p, 205, at, "expected earlier function");
  const Function *g = &p->ir->f[k];
  Inst i = {.op = CALL, .at = at, .target = (uint16_t)k};
  Value args[ARGS];
  unsigned outer = p->nheld;
  if (!take(p, ')')) {
    do {
      Value *arg = &args[i.n];
      if (i.n == ARGS)
        return fail(p, 206, at, "argument limit");
      if (!expression(p, arg, depth + 1))
        return false;
      i.arg[i.n++] = arg->reg;
      if (arg->type == VIEW ||
          (arg->type >= OPEN && possible(&p->types, arg->type, WINDOW)))
        p->held[p->nheld++] = arg->root;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  bool lends = false;
  for (unsigned x = 0; x < i.n; x++) {
    if (!fits(p, &args[x], (unsigned)k, x))
      return fail(p, 208, args[x].at, "type mismatch");
    lends |= p->ir->ins[g->first + x].type == LOAN;
  }
  if (lends && !loans(p, g, &i, args, outer))
    return false;
  p->nheld = outer;
  if (g->returns == HEAP) {
    uint16_t elem = g->elem ? g->elem : term_of((unsigned)k, RESULT_ELEMENT);
    i.type = HEAP;
    i.elem = fixed(p, elem);
    return owned(p, i, elem, out);
  }
  return emit_open(p, i, g->returns ? g->returns : term_of((unsigned)k, RESULT),
                   out);
}
/* An owner, or a slice, which an undecided parameter becomes by this use. */
static bool storage(Parser *p, const Bind *b) {
  return b->type == OWN || b->type == VIEW || b->type == HEAP ||
         (b->type >= OPEN && constrain(&p->types, b->type, WINDOW));
}
static bool index_(Parser *p, uint16_t *out, unsigned depth) {
  Value v;
  if (!expression(p, &v, depth + 1) || !require(p, &v, U64, v.at))
    return false;
  *out = v.reg;
  return true;
}
/* '[' is the current token. Emits the operands only, so the caller can still
   decide between a read and a store. */
bool subscript(Parser *p, unsigned id, Span at, Access *a, unsigned depth) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (!storage(p, &b))
    return fail(p, 208, at, "type mismatch");
  if (moved_away(p, &b, at))
    return false;
  bool owner = b.type == OWN || b.type == HEAP;
  *a = (Access){.base = b.index, .at = p->tok, .elem = b.elem};
  a->root = owner ? b.index : b.root;
  a->lend = b.type == OWN ? b.mut : b.mut || b.lend;
  advance(p);
  bool low = p->kind != TK_DOTS;
  if (low && !index_(p, &a->index, depth))
    return false;
  if (p->kind != TK_DOTS)
    return need(p, ']') && !moved_away(p, &b, at);
  a->slice = true;
  a->at = p->tok;
  if (!low &&
      !push(p, (Inst){.op = CONSTANT, .type = U64, .at = a->at}, &a->index))
    return false;
  advance(p);
  if (p->kind == ']') {
    Inst i = {.op = LEN, .type = U64, .at = a->at, .n = 1};
    i.arg[0] = a->base;
    if (!push(p, i, &a->high))
      return false;
  } else if (!index_(p, &a->high, depth))
    return false;
  /* The bounds may have moved the buffer. */
  return need(p, ']') && !moved_away(p, &b, at);
}
bool element(Parser *p, const Access *a, Span at, Value *out) {
  Inst i = {.op = INDEX, .at = a->at, .n = 2};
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
/* '.' is the current token. */
bool path(Parser *p, unsigned id, Span at, Path *path_) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  path_->n = 0;
  uint16_t next = b.type;
  while (p->kind == '.') {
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
  return true;
}
static bool field(Parser *p, unsigned base, unsigned k, unsigned type_, Span at,
                  Value *out) {
  Inst i = {.op = FIELD,
            .type = (unsigned char)type_,
            .at = at,
            .n = 1,
            .target = (uint16_t)k};
  i.arg[0] = (uint16_t)base;
  return emit(p, i, out);
}
/* The value of the binding, then of its first `steps` fields. */
bool path_value(Parser *p, unsigned id, Span at, const Path *path_,
                unsigned steps, Value *out) {
  Bind b = p->bind[id];
  out->at = at;
  if (b.mut) {
    if (!initialized(p, b.index))
      return fail(p, 210, at, "binding may be uninitialized");
    if (!load(p, b.index, b.type, at, out))
      return false;
  } else {
    out->reg = b.index;
    out->type = b.type;
    out->elem = 0;
  }
  for (unsigned k = 0; k < steps; k++)
    if (!field(p, out->reg, path_->member[k], path_->type[k + 1], at, out))
      return false;
  return true;
}
/* len(name) or len(name[low..high]). */
static bool length(Parser *p, Value *out, unsigned depth) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '('))
    return false;
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  uint16_t base = p->bind[id].index;
  if (p->kind == '[') {
    Access a;
    Value v;
    if (!subscript(p, id, where, &a, depth) || !element(p, &a, where, &v))
      return false;
    if (v.type != VIEW)
      return fail(p, 208, where, "type mismatch");
    base = v.reg;
  } else if (!p->bind[id].type)
    return fail(p, 204, where, "unknown local");
  else if (!storage(p, &p->bind[id]))
    return fail(p, 208, where, "type mismatch");
  if (moved_away(p, &p->bind[id], where))
    return false;
  Inst i = {.op = LEN, .type = U64, .at = at, .n = 1};
  i.arg[0] = base;
  return need(p, ')') && emit(p, i, out);
}
/* Name { field: value, ... }. Values are evaluated in written order. */
static bool construction(Parser *p, unsigned t, Span at, Value *out,
                         unsigned depth) {
  const Type *d = declared(p->ir, t);
  if (!d || d->kind != STRUCT)
    return fail(p, 208, at, "type mismatch");
  uint16_t value[MEMBERS];
  bool given[MEMBERS] = {false};
  advance(p);
  while (p->kind != '}') {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    int k = member(p, d, id);
    if (k < 0)
      return fail(p, 219, where, "unknown field or variant");
    if (given[k])
      return fail(p, 207, where, "duplicate field");
    Value v;
    if (!need(p, ':') || !expression(p, &v, depth + 1))
      return false;
    if (!is(p, &v, p->ir->field_type[d->first + (unsigned)k]))
      return fail(p, 208, v.at, "type mismatch");
    value[k] = v.reg;
    given[k] = true;
    if (!take(p, ','))
      break;
  }
  if (!need(p, '}'))
    return false;
  for (unsigned k = 0; k < d->count; k++)
    if (!given[k])
      return fail(p, 220, at, "missing field");
  if (p->ir->noperands + d->count > OPERANDS)
    return fail(p, 2, at, "operand limit");
  Inst i = {.op = MAKE,
            .type = (unsigned char)t,
            .at = at,
            .n = (unsigned char)d->count};
  i.arg[0] = (uint16_t)p->ir->noperands;
  memcpy(p->ir->operands + p->ir->noperands, value, d->count * sizeof *value);
  p->ir->noperands += d->count;
  return emit(p, i, out);
}
/* Name::Variant */
static bool variant(Parser *p, unsigned t, Span at, Value *out) {
  const Type *d = declared(p->ir, t);
  if (!d || d->kind != ENUM)
    return fail(p, 208, at, "type mismatch");
  advance(p);
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  int k = member(p, d, id);
  if (k < 0)
    return fail(p, 219, where, "unknown field or variant");
  Inst i = {.op = CONSTANT, .type = (unsigned char)t, .at = at};
  i.value = p->ir->variant_value[d->first + (unsigned)k];
  return emit(p, i, out);
}
/* The types that convert to this one, whether or not every value survives it.
   An enum converts only from its backing type, an integer from every integer
   and from the enums it backs. */
static unsigned convertible(const IR *ir, unsigned to) {
  if (is_integer(to))
    return INTEGER | backed_by(to);
  return is_enum(ir, to) ? 1u << ir->types[to - TYPE_FIRST].backing : 0;
}
/* The builtin a call names when no earlier function has that name. The '(' is
   consumed. Returns false through *known when it is no builtin. */
static bool builtin(Parser *p, unsigned id, Span at, Value *out, unsigned depth,
                    bool *known) {
  unsigned op = spelled(p, id, "cast")           ? CAST
                : spelled(p, id, "sizeof")       ? SIZE_OF
                : spelled(p, id, "alignof")      ? ALIGN_OF
                : spelled(p, id, "wrapping_add") ? WADD
                : spelled(p, id, "wrapping_sub") ? WSUB
                : spelled(p, id, "wrapping_mul") ? WMUL
                : spelled(p, id, "own")          ? NEW
                : spelled(p, id, "move")         ? MOVE
                                                 : 0;
  *known = op != 0;
  if (!op)
    return false;
  if (op == MOVE)
    return transfer(p, at, out);
  if (op == NEW) {
    uint16_t elem;
    Value n;
    if (!element_type(p, &elem) || !expression(p, &n, depth + 1) ||
        !require(p, &n, U64, n.at))
      return false;
    Inst i = {.op = NEW, .type = HEAP, .at = at, .n = 1};
    i.elem = (unsigned char)elem;
    i.arg[0] = n.reg;
    return need(p, ')') && owned(p, i, elem, out);
  }
  unsigned char t = 0;
  if (op == SIZE_OF || op == ALIGN_OF) {
    if (!type(p, &t) || !need(p, ')'))
      return false;
    Inst i = {.op = (unsigned char)op, .type = U64, .at = at, .target = t};
    return emit(p, i, out);
  }
  if (op == CAST) {
    Value v;
    if (!type(p, &t) || !need(p, ',') || !expression(p, &v, depth + 1) ||
        !need(p, ')'))
      return false;
    if (!within(p, &v, convertible(p->ir, t)))
      return fail(p, 208, at, "type mismatch");
    Inst i = {
        .op = CAST, .type = t, .at = at, .n = 1, .elem = fixed(p, v.type)};
    i.arg[0] = v.reg;
    return emit(p, i, out);
  }
  Value left, right;
  if (!expression(p, &left, depth + 1) || !need(p, ',') ||
      !expression(p, &right, depth + 1) || !need(p, ')'))
    return false;
  if (!within(p, &left, INTEGER) || !is(p, &right, left.type))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)op, .at = at, .n = 2};
  i.arg[0] = left.reg;
  i.arg[1] = right.reg;
  return emit_open(p, i, left.type, out);
}
static bool named(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  if (take(p, '(')) {
    int k = resolve(p->ir, id);
    if (k < 0) {
      bool known = false;
      bool ok = builtin(p, id, at, out, depth, &known);
      if (known)
        return ok;
    }
    return call(p, k, at, out, depth);
  }
  Bind b = p->bind[id];
  if (b.nominal) {
    if (p->kind == '{')
      return construction(p, b.nominal, at, out, depth);
    if (p->kind == TK_PATH)
      return variant(p, b.nominal, at, out);
  }
  if (p->kind == '[') {
    Access a;
    return subscript(p, id, at, &a, depth) && element(p, &a, at, out);
  }
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (b.type == OWN || b.type == HEAP)
    return fail(p, 213, at, "owning storage cannot be copied or passed");
  if (!b.mut) {
    out->reg = b.index;
    out->type = b.type;
    out->elem = b.elem;
    out->root = b.root;
    out->lend = b.lend;
    out->fresh = false;
    return true;
  }
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  return load(p, b.index, b.type, at, out);
}
/* name(...) as a statement, with '(' the current token. Only a function without
   a result can be called for its effect alone, so no value is lost silently. */
bool unit_call(Parser *p, unsigned id, Span at) {
  int k = resolve(p->ir, id);
  if (k < 0 || p->ir->f[k].returns != UNIT)
    return fail(p, 102, at, "unexpected token");
  Value v = {.at = at};
  return counted(p, at) && named(p, id, at, &v, 0);
}
/* A literal token, negated when it follows a unary minus. */
static bool literal(Parser *p, Span at, bool negated, Value *out) {
  Span digits = p->tok;
  uint64_t value = 0;
  unsigned char suffix = 0;
  bool fits = number_value(p, digits, &value, &suffix);
  advance(p);
  /* The common form needs no range or sign rules. */
  if (!suffix && !negated && fits)
    return emit(
        p, (Inst){.op = CONSTANT, .type = U64, .at = at, .value = value}, out);
  unsigned t = suffix ? suffix : U64;
  if (negated && !is_signed(t))
    return fail(p, 208, at, "type mismatch");
  /* A signed type has one more negative value than positive ones. */
  uint64_t limit = !is_signed(t) ? type_mask(t)
                   : negated     ? type_sign(t)
                                 : type_sign(t) - 1;
  if (!fits || value > limit)
    return fail(p, 203, (Span){at.start, digits.end},
                suffix ? "literal outside its type" : "literal outside u64");
  Inst i = {.op = CONSTANT, .type = (unsigned char)t, .at = at};
  i.value = negated ? 0 - value : value;
  if (negated)
    i.at.end = digits.end;
  return emit(p, i, out);
}
static bool primary(Parser *p, Value *out, unsigned depth) {
  if (p->parsed) {
    p->parsed = false;
    *out = p->parsed_value;
    return true;
  }
  Span at = p->pending ? p->pending_at : p->tok;
  if (!p->pending && p->kind == '(') {
    advance(p);
    if (!expression(p, out, depth + 1) || !need(p, ')'))
      return false;
    out->at = at;
    return true;
  }
  out->at = at;
  if (!counted(p, at))
    return false;
  if (p->pending) {
    p->pending = false;
    return named(p, p->pending_id, at, out, depth);
  }
  if (p->kind == TK_NUM)
    return literal(p, at, false, out);
  if (p->kind == TK_TRUE || p->kind == TK_FALSE) {
    Inst i = {.op = CONSTANT, .type = BOOL, .at = at};
    i.value = p->kind == TK_TRUE;
    advance(p);
    return emit(p, i, out);
  }
  if (p->kind == TK_LEN)
    return length(p, out, depth);
  if (p->kind == TK_ALLOC || p->kind == TK_ARRAY || p->kind == TK_COPY ||
      p->kind == '[')
    return fail(p, 213, at, "new storage must be bound by let");
  if (p->kind != TK_ID)
    return fail(p, 104, at, "expected expression");
  unsigned id;
  return name(p, &id) && named(p, id, at, out, depth);
}
/* The field reads that follow a primary. */
static bool reads(Parser *p, Value *out) {
  while (p->kind == '.') {
    Span at = out->at, where;
    unsigned t, k;
    if (!chosen(p, out->type, &t, &k, &where))
      return false;
    if (!counted(p, where) ||
        !field(p, out->reg, k,
               p->ir->field_type[p->ir->types[t - TYPE_FIRST].first + k], where,
               out))
      return false;
    out->at = at;
  }
  return true;
}
/* A primary followed by any number of field reads. */
static inline bool postfix(Parser *p, Value *out, unsigned depth) {
  return primary(p, out, depth) && (p->kind != '.' || reads(p, out));
}
/* A plain decimal that is certain to fit, the most common atom. Returns false,
   having done nothing, for any other number. */
static inline bool plain(const Parser *p, uint64_t *value) {
  unsigned i = p->tok.start, end = p->tok.end;
  if (end - i > 19)
    return false;
  uint64_t v = 0;
  for (; i < end; i++) {
    unsigned d = p->src[i] - (unsigned)'0';
    if (d > 9)
      return false;
    v = v * 10 + d;
  }
  *value = v;
  return true;
}
static bool unary(Parser *p, Value *out, unsigned depth) {
  if (p->kind == TK_NUM && !p->pending && !p->parsed) {
    Inst i = {.op = CONSTANT, .type = U64, .at = p->tok};
    uint64_t value;
    if (plain(p, &value)) {
      i.value = value;
      *out = (Value){.type = U64, .at = i.at};
      if (!counted(p, i.at))
        return false;
      advance(p);
      return push(p, i, &out->reg) && (p->kind != '.' || reads(p, out));
    }
  }
  if (p->pending || p->parsed ||
      (p->kind != '!' && p->kind != '~' && p->kind != '-'))
    return postfix(p, out, depth);
  unsigned kind = p->kind;
  Span at = p->tok;
  if (depth >= NEST)
    return fail(p, 2, at, "nesting limit");
  advance(p);
  /* The minimum of a signed type has no positive counterpart, so a minus before
     a literal is part of it. */
  if (kind == '-' && p->kind == TK_NUM) {
    out->at = at;
    return counted(p, at) && literal(p, at, true, out);
  }
  Value v;
  if (!unary(p, &v, depth + 1))
    return false;
  if (!within(p, &v, kind == '!' ? 1u << BOOL : kind == '~' ? INTEGER : SIGNED))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)(kind == '!'   ? NOT
                                  : kind == '~' ? BNOT
                                                : NEG),
            .at = at,
            .n = 1};
  i.arg[0] = v.reg;
  out->at = at;
  return emit_open(p, i, v.type, out);
}
/* Binary operators from loosest to tightest, below the comparisons. */
static unsigned level(unsigned kind, unsigned *op) {
  switch (kind) {
  case '|':
    *op = BOR;
    return 1;
  case '^':
    *op = BXOR;
    return 2;
  case '&':
    *op = BAND;
    return 3;
  case TK_SHL:
    *op = SHL;
    return 4;
  case TK_SHR:
    *op = SHR;
    return 4;
  case '+':
    *op = ADD;
    return 5;
  case '-':
    *op = SUB;
    return 5;
  case '*':
    *op = MUL;
    return 6;
  case '/':
    *op = DIV;
    return 6;
  case '%':
    *op = REM;
    return 6;
  default:
    return 0;
  }
}
static bool arithmetic(Parser *, Value *, unsigned min, unsigned depth);
/* The operator is the current token. Parses the right side and applies it. The
   right side binds tighter than `min`; comparisons pass 1. */
static bool binary(Parser *p, unsigned op, Value *left, unsigned min,
                   unsigned depth) {
  Span at = p->tok;
  if (p->ir->terms == TERMS)
    return fail(p, 2, at, "too many terms");
  advance(p);
  Value right;
  if (!arithmetic(p, &right, min, depth))
    return false;
  bool compares = op >= EQ && op <= GE, shifts = op == SHL || op == SHR;
  if (!within(p, left, op == EQ || op == NE ? INTEGER | ENUMS : INTEGER) ||
      !is(p, &right, shifts ? U64 : left->type))
    return fail(p, 208, at, "type mismatch");
  unsigned char type = fixed(p, left->type);
  Inst i = {.op = (unsigned char)op,
            .type = compares ? BOOL : type,
            .elem = compares ? type : 0,
            .at = at,
            .n = 2,
            .arg = {left->reg, right.reg}};
  made(left, compares ? BOOL : left->type, 0);
  return push(p, i, &left->reg);
}
/* Every operator of level `min` or tighter, associating to the left. */
static bool arithmetic(Parser *p, Value *out, unsigned min, unsigned depth) {
  if (!unary(p, out, depth))
    return false;
  for (;;) {
    unsigned op = 0, at = level(p->kind, &op);
    if (at < min)
      return true;
    if (!binary(p, op, out, at + 1, depth))
      return false;
  }
}
static unsigned comparison(unsigned kind) {
  switch (kind) {
  case TK_EQ:
    return EQ;
  case TK_NE:
    return NE;
  case '<':
    return LT;
  case TK_LE:
    return LE;
  case '>':
    return GT;
  case TK_GE:
    return GE;
  default:
    return 0;
  }
}
static bool compare(Parser *p, Value *out, unsigned depth) {
  if (!arithmetic(p, out, 1, depth))
    return false;
  unsigned op = comparison(p->kind);
  if (!op)
    return true;
  if (!binary(p, op, out, 1, depth))
    return false;
  return !comparison(p->kind) || fail(p, 102, p->tok, "unexpected token");
}
/* left && right and left || right: branch around the right side and join its
   value through a private slot. */
static bool logical(Parser *p, bool conjunction, Value *left,
                    bool (*side)(Parser *, Value *, unsigned), unsigned depth) {
  Span at = p->tok;
  uint16_t slot;
  if (p->ir->terms == TERMS)
    return fail(p, 2, at, "too many terms");
  if (!require(p, left, BOOL, at) || !new_slot(p, BOOL, at, &slot))
    return false;
  advance(p);
  if (!store(p, slot, left->reg, at))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, left->reg, at);
  if (!open_block(p, at))
    return false;
  unsigned rest = p->block;
  Kept before;
  save_owners(p, &before);
  Value right;
  if (!side(p, &right, depth) || !require(p, &right, BOOL, at) ||
      !store(p, slot, right.reg, at))
    return false;
  unsigned tail = p->block, skip = 0;
  close_block(p, JUMP, 0, at);
  /* The path around the right side releases what the right side moved. */
  Kept after;
  save_owners(p, &after);
  restore_owners(p, &before);
  if (keeps_more(p, &after)) {
    if (!open_block(p, at) || !drop_except(p, &after, at))
      return false;
    skip = p->block;
    close_block(p, JUMP, 0, at);
  }
  if (!open_block(p, at))
    return false;
  Block *b = p->ir->blocks;
  /* Block 0 is the first entry, so it is never on such a path. */
  unsigned around = skip ? skip : p->block;
  b[head].to = (uint16_t)(conjunction ? rest : around);
  b[head].other = (uint16_t)(conjunction ? around : rest);
  b[tail].to = (uint16_t)p->block;
  if (skip)
    b[skip].to = (uint16_t)p->block;
  return load(p, slot, BOOL, at, left);
}
static bool conjunct(Parser *p, Value *out, unsigned depth) {
  if (!compare(p, out, depth))
    return false;
  while (p->kind == TK_AND)
    if (!logical(p, true, out, compare, depth))
      return false;
  return true;
}
bool expression(Parser *p, Value *out, unsigned depth) {
  if (depth > NEST)
    return fail(p, 2, p->tok, "nesting limit");
  if (!conjunct(p, out, depth))
    return false;
  while (p->kind == TK_OR)
    if (!logical(p, false, out, conjunct, depth))
      return false;
  return true;
}
