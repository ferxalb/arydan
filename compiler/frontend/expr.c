#include "frontend/parser.h"
#include <string.h>
static bool require(Parser *p, const Value *v, unsigned t, Span at) {
  return v->type == t || fail(p, 208, at, "type mismatch");
}
static bool emit(Parser *p, Inst i, Value *out) {
  out->type = i.type;
  out->elem = i.type == VIEW ? i.elem : 0;
  out->root = 0;
  return push(p, i, &out->reg);
}
static bool load(Parser *p, uint16_t slot, Span at, Value *out) {
  return emit(
      p,
      (Inst){.op = LOAD, .type = p->ir->slots[slot], .at = at, .target = slot},
      out);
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
static bool call(Parser *p, int k, Span at, Value *out, unsigned depth) {
  if (k < 0)
    return fail(p, 205, at, "expected earlier function");
  const Function *g = &p->ir->f[k];
  Inst i = {.op = CALL, .type = g->returns, .at = at, .target = (uint16_t)k};
  Span where[ARGS];
  unsigned char types[ARGS], elems[ARGS];
  if (!take(p, ')')) {
    do {
      Value arg;
      if (i.n == ARGS)
        return fail(p, 206, at, "argument limit");
      if (!expression(p, &arg, depth + 1))
        return false;
      where[i.n] = arg.at;
      types[i.n] = arg.type;
      elems[i.n] = arg.elem;
      i.arg[i.n++] = arg.reg;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  for (unsigned x = 0; x < i.n; x++) {
    const Inst *param = &p->ir->ins[g->first + x];
    if (types[x] != param->type ||
        (types[x] == VIEW && elems[x] != param->elem))
      return fail(p, 208, where[x], "type mismatch");
  }
  return emit(p, i, out);
}
static bool reference(unsigned t) { return t == OWN || t == VIEW; }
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
  if (!reference(b.type))
    return fail(p, 208, at, "type mismatch");
  *a = (Access){.base = b.index, .at = p->tok, .elem = b.elem};
  a->root = b.type == OWN ? b.index : b.root;
  advance(p);
  bool low = p->kind != TK_DOTS;
  if (low && !index_(p, &a->index, depth))
    return false;
  if (p->kind != TK_DOTS)
    return need(p, ']');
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
  return need(p, ']');
}
bool element(Parser *p, const Access *a, Span at, Value *out) {
  Inst i = {.op = INDEX, .type = a->elem, .at = a->at, .n = 2};
  i.arg[0] = a->base;
  i.arg[1] = a->index;
  if (a->slice) {
    i.op = SLICE;
    i.type = VIEW;
    i.elem = a->elem;
    i.n = 3;
    i.arg[2] = a->high;
  }
  if (!emit(p, i, out))
    return false;
  out->root = a->root;
  out->at = at;
  return true;
}
/* '.' is the current token. */
bool path(Parser *p, unsigned id, Span at, Path *path_) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  path_->n = 0;
  path_->type[0] = b.type;
  while (p->kind == '.') {
    unsigned t = path_->type[path_->n];
    Span dot = p->tok;
    if (!is_struct(p->ir, t))
      return fail(p, 208, dot, "type mismatch");
    advance(p);
    Span where = p->tok;
    unsigned name_;
    if (!name(p, &name_))
      return false;
    const Type *d = &p->ir->types[t - TYPE_FIRST];
    int k = member(p, d, name_);
    if (k < 0)
      return fail(p, 219, where, "unknown field or variant");
    /* A struct nests less deeply than every struct that contains it, so a path
       cannot be longer than the nesting limit. */
    path_->member[path_->n] = (uint16_t)k;
    path_->type[++path_->n] = p->ir->field_type[d->first + (unsigned)k];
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
    if (!load(p, b.index, at, out))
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
  else if (!reference(p->bind[id].type))
    return fail(p, 208, where, "type mismatch");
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
    if (v.type != p->ir->field_type[d->first + (unsigned)k])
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
/* A conversion that exists, whether or not every value survives it. */
static bool convertible(const IR *ir, unsigned from, unsigned to) {
  if (is_integer(from))
    return is_integer(to) ||
           (is_enum(ir, to) && ir->types[to - TYPE_FIRST].backing == from);
  return is_enum(ir, from) && ir->types[from - TYPE_FIRST].backing == to;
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
                                                 : 0;
  *known = op != 0;
  if (!op)
    return false;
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
    if (!convertible(p->ir, v.type, t))
      return fail(p, 208, at, "type mismatch");
    Inst i = {.op = CAST, .type = t, .at = at, .n = 1, .elem = v.type};
    i.arg[0] = v.reg;
    return emit(p, i, out);
  }
  Value left, right;
  if (!expression(p, &left, depth + 1) || !need(p, ',') ||
      !expression(p, &right, depth + 1) || !need(p, ')'))
    return false;
  if (!is_integer(left.type) || right.type != left.type)
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)op, .type = left.type, .at = at, .n = 2};
  i.arg[0] = left.reg;
  i.arg[1] = right.reg;
  return emit(p, i, out);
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
  if (b.type == OWN)
    return fail(p, 213, at, "owning storage cannot be copied or passed");
  if (!b.mut) {
    out->reg = b.index;
    out->type = b.type;
    out->elem = b.elem;
    out->root = b.root;
    return true;
  }
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  return load(p, b.index, at, out);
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
    Span dot = p->tok, at = out->at;
    if (!is_struct(p->ir, out->type))
      return fail(p, 208, dot, "type mismatch");
    const Type *d = &p->ir->types[out->type - TYPE_FIRST];
    advance(p);
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    int k = member(p, d, id);
    if (k < 0)
      return fail(p, 219, where, "unknown field or variant");
    if (!counted(p, where) ||
        !field(p, out->reg, (unsigned)k,
               p->ir->field_type[d->first + (unsigned)k], where, out))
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
  if (kind == '!'   ? v.type != BOOL
      : kind == '~' ? !is_integer(v.type)
                    : !is_signed(v.type))
    return fail(p, 208, at, "type mismatch");
  Inst i = {.op = (unsigned char)(kind == '!'   ? NOT
                                  : kind == '~' ? BNOT
                                                : NEG),
            .type = v.type,
            .at = at,
            .n = 1};
  i.arg[0] = v.reg;
  out->at = at;
  return emit(p, i, out);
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
  Inst i = {.op = (unsigned char)op, .at = p->tok, .n = 2};
  if (p->ir->terms == TERMS)
    return fail(p, 2, i.at, "too many terms");
  advance(p);
  Value right;
  if (!arithmetic(p, &right, min, depth))
    return false;
  bool compares = op >= EQ && op <= GE, shifts = op == SHL || op == SHR;
  if (!(is_integer(left->type) ||
        ((op == EQ || op == NE) && is_enum(p->ir, left->type))) ||
      right.type != (shifts ? U64 : left->type))
    return fail(p, 208, i.at, "type mismatch");
  i.type = compares ? BOOL : left->type;
  i.elem = compares ? left->type : 0;
  i.arg[0] = left->reg;
  i.arg[1] = right.reg;
  return emit(p, i, left);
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
  Value right;
  if (!side(p, &right, depth) || !require(p, &right, BOOL, at) ||
      !store(p, slot, right.reg, at))
    return false;
  unsigned tail = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  Block *b = p->ir->blocks;
  b[head].to = (uint16_t)(conjunction ? rest : p->block);
  b[head].other = (uint16_t)(conjunction ? p->block : rest);
  b[tail].to = (uint16_t)p->block;
  return load(p, slot, at, left);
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
