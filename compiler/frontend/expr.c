#include "frontend/parser.h"
static bool require(Parser *p, const Value *v, unsigned t, Span at) {
  return is(p, v, (uint16_t)t) || fail(p, 208, at, "type mismatch");
}
static bool emit(Parser *p, Inst i, Value *out) {
  out->type = i.type;
  out->root = 0;
  out->lend = out->fresh = false;
  return push(p, i, &out->reg);
}
/* The result may still have an open type, which elaborate fills in later. */
static bool emit_open(Parser *p, Inst i, uint16_t term, Value *out) {
  i.type = term < OPEN ? (unsigned char)term : decided(&p->types, term);
  if (!emit(p, i, out))
    return false;
  out->type = term;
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
      return fail(p, 220, a->at, "exclusive loan needs writable storage");
    bool shared = viewed(p, a->root);
    for (unsigned y = 0; y < call->n && !shared; y++)
      shared = y != x && args[y].root == a->root &&
               settle(&p->types, args[y].type) == VIEW;
    for (unsigned h = 0; h < outer && !shared; h++)
      shared = p->held[h] == a->root;
    if (shared)
      return fail(p, 218, a->at, "exclusive loan of storage in use");
    written(p, a->root);
    if (a->fresh) {
      p->ir->ins[a->reg].op = BORROW;
      p->ir->ins[a->reg].type = LOAN;
    }
  }
  return true;
}
/* What a call must supply. A position of open type constrains both sides, so
   every call of one function sees the same signature. */
static uint16_t expected(const Parser *p, unsigned k, unsigned position) {
  const Function *g = &p->ir->f[k];
  unsigned t =
      position == RESULT ? g->returns : p->ir->ins[g->first + position].type;
  return t == LOAN ? VIEW : t ? (uint16_t)t : term_of(k, position);
}
static bool call(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  int k = resolve(p->ir, id);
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
      if (arg->type > BOOL && possible(&p->types, arg->type, VIEW))
        p->held[p->nheld++] = arg->root;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  bool lends = false;
  for (unsigned x = 0; x < i.n; x++) {
    if (!is(p, &args[x], expected(p, (unsigned)k, x)))
      return fail(p, 208, args[x].at, "type mismatch");
    lends |= p->ir->ins[g->first + x].type == LOAN;
  }
  if (lends && !loans(p, g, &i, args, outer))
    return false;
  p->nheld = outer;
  return emit_open(p, i, expected(p, (unsigned)k, RESULT), out);
}
static bool number(Parser *p, uint16_t *out, unsigned depth) {
  Value v;
  if (!expression(p, &v, depth + 1) || !require(p, &v, U64, v.at))
    return false;
  *out = v.reg;
  return true;
}
/* An owner, or a slice, which an undecided parameter becomes by this use. */
static bool storage(Parser *p, const Bind *b) {
  return b->type == OWN || b->type == VIEW ||
         constrain(&p->types, b->type, 1 << VIEW);
}
/* '[' is the current token. Emits the operands only, so the caller can still
   decide between a read and a store. */
bool subscript(Parser *p, unsigned id, Span at, Access *a, unsigned depth) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (!storage(p, &b))
    return fail(p, 208, at, "type mismatch");
  *a = (Access){.base = b.index, .at = p->tok};
  a->root = b.type == OWN ? b.index : b.root;
  a->lend = b.type == OWN ? b.mut : b.lend;
  advance(p);
  bool low = p->kind != TK_DOTS;
  if (low && !number(p, &a->index, depth))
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
  } else if (!number(p, &a->high, depth))
    return false;
  return need(p, ']');
}
bool element(Parser *p, const Access *a, Span at, Value *out) {
  Inst i = {.op = INDEX, .type = U64, .at = a->at, .n = 2};
  i.arg[0] = a->base;
  i.arg[1] = a->index;
  if (a->slice) {
    i.op = SLICE;
    i.type = VIEW;
    i.n = 3;
    i.arg[2] = a->high;
  }
  if (!emit(p, i, out))
    return false;
  out->root = a->root;
  out->lend = a->lend;
  out->fresh = true;
  out->at = at;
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
  Inst i = {.op = LEN, .type = U64, .at = at, .n = 1};
  i.arg[0] = base;
  return need(p, ')') && emit(p, i, out);
}
static bool named(Parser *p, unsigned id, Span at, Value *out, unsigned depth) {
  if (take(p, '('))
    return call(p, id, at, out, depth);
  if (p->kind == '[') {
    Access a;
    return subscript(p, id, at, &a, depth) && element(p, &a, at, out);
  }
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (b.type == OWN)
    return fail(p, 213, at, "owning storage cannot be copied or passed");
  if (!b.mut) {
    out->reg = b.index;
    out->type = b.type;
    out->root = b.root;
    out->lend = b.lend;
    out->fresh = false;
    return true;
  }
  if (!initialized(p, b.index))
    return fail(p, 210, at, "binding may be uninitialized");
  return emit_open(p, (Inst){.op = LOAD, .at = at, .target = b.index}, b.type,
                   out);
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
static bool unary(Parser *p, Value *out, unsigned depth) {
  if (p->pending || p->parsed || p->kind != '!')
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
  return emit(p, (Inst){.op = LOAD, .type = BOOL, .at = at, .target = slot},
              left);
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
