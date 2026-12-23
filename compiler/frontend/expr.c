#include "frontend/parser.h"
static bool require(Parser *p, const Value *v, unsigned t, Span at) {
  return v->type == t || fail(p, 208, at, "type mismatch");
}
static bool emit(Parser *p, Inst i, Value *out) {
  out->type = i.type;
  return push(p, i, &out->reg);
}
static bool load(Parser *p, uint16_t slot, Span at, Value *out) {
  return emit(
      p,
      (Inst){.op = LOAD, .type = p->ir->slots[slot], .at = at, .target = slot},
      out);
}
static bool call(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  int k = resolve(p->ir, id);
  if (k < 0)
    return fail(p, 205, at, "expected earlier function");
  const Function *g = &p->ir->f[k];
  Inst i = {.op = CALL, .type = g->returns, .at = at, .target = (uint16_t)k};
  Span where[ARGS];
  unsigned char types[ARGS];
  if (!take(p, ')')) {
    do {
      Value arg;
      if (i.n == ARGS)
        return fail(p, 206, at, "argument limit");
      if (!expression(p, &arg, depth + 1))
        return false;
      where[i.n] = arg.at;
      types[i.n] = arg.type;
      i.arg[i.n++] = arg.reg;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  for (unsigned x = 0; x < i.n; x++)
    if (types[x] != p->ir->ins[g->first + x].type)
      return fail(p, 208, where[x], "type mismatch");
  return emit(p, i, out);
}
static bool named(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  if (take(p, '('))
    return call(p, id, at, out, depth);
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (!b.mut) {
    out->reg = b.index;
    out->type = b.type;
    return true;
  }
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  return load(p, b.index, at, out);
}
static bool primary(Parser *p, Value *out, unsigned depth) {
  Span at = p->pending ? p->pending_at : p->tok;
  if (!p->pending && p->kind == '(') {
    advance(p);
    if (!expression(p, out, depth + 1) || !need(p, ')'))
      return false;
    out->at = at;
    return true;
  }
  out->at = at;
  if (++p->ir->terms > TERMS)
    return fail(p, 2, at, "too many terms");
  if (p->pending) {
    p->pending = false;
    return named(p, p->pending_id, at, out, depth);
  }
  Inst i = {.op = CONSTANT, .type = U64, .at = at};
  if (take(p, TK_NUM)) {
    for (unsigned j = at.start; j < at.end; j++) {
      unsigned d = p->src[j] - '0';
      if (i.value > (UINT64_MAX - d) / 10)
        return fail(p, 203, at, "literal outside u64");
      i.value = i.value * 10 + d;
    }
    return emit(p, i, out);
  }
  if (p->kind == TK_TRUE || p->kind == TK_FALSE) {
    i.type = BOOL;
    i.value = p->kind == TK_TRUE;
    advance(p);
    return emit(p, i, out);
  }
  if (p->kind != TK_ID)
    return fail(p, 104, at, "expected expression");
  unsigned id;
  return name(p, &id) && named(p, id, at, out, depth);
}
static bool unary(Parser *p, Value *out, unsigned depth) {
  if (p->pending || p->kind != '!')
    return primary(p, out, depth);
  Span at = p->tok;
  if (depth >= NEST)
    return fail(p, 2, at, "nesting limit");
  advance(p);
  Value v;
  if (!unary(p, &v, depth + 1) || !require(p, &v, BOOL, at))
    return false;
  Inst i = {.op = NOT, .type = BOOL, .at = at, .n = 1};
  i.arg[0] = v.reg;
  out->at = at;
  return emit(p, i, out);
}
/* The operator is the current token. Parses the right side and applies it. */
static bool binary(Parser *p, unsigned op, unsigned t, Value *left,
                   bool (*side)(Parser *, Value *, unsigned), unsigned depth) {
  Inst i = {
      .op = (unsigned char)op, .type = (unsigned char)t, .at = p->tok, .n = 2};
  if (p->ir->terms == TERMS)
    return fail(p, 2, i.at, "too many terms");
  advance(p);
  Value right;
  if (!side(p, &right, depth) || !require(p, left, U64, i.at) ||
      !require(p, &right, U64, i.at))
    return false;
  i.arg[0] = left->reg;
  i.arg[1] = right.reg;
  return emit(p, i, left);
}
static bool product(Parser *p, Value *out, unsigned depth) {
  if (!unary(p, out, depth))
    return false;
  while (p->kind == '*' || p->kind == '/' || p->kind == '%') {
    unsigned op = p->kind == '*' ? MUL : p->kind == '/' ? DIV : REM;
    if (!binary(p, op, U64, out, unary, depth))
      return false;
  }
  return true;
}
static bool sum(Parser *p, Value *out, unsigned depth) {
  if (!product(p, out, depth))
    return false;
  while (p->kind == '+' || p->kind == '-')
    if (!binary(p, p->kind == '+' ? ADD : SUB, U64, out, product, depth))
      return false;
  return true;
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
  if (!sum(p, out, depth))
    return false;
  unsigned op = comparison(p->kind);
  if (!op)
    return true;
  if (!binary(p, op, BOOL, out, sum, depth))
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
