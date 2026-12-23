#include "frontend/parser.h"
#include <stdlib.h>
#include <string.h>
static bool statement(Parser *, unsigned);
static bool condition(Parser *p, Value *v) {
  if (!expression(p, v, 0))
    return false;
  return v->type == BOOL || fail(p, 208, v->at, "type mismatch");
}
static void declare(Parser *p, unsigned id, Bind b) {
  p->bind[id] = b;
  p->scope[p->nscope++] = id;
}
static bool block(Parser *p, unsigned depth) {
  if (depth > NEST)
    return fail(p, 2, p->tok, "nesting limit");
  if (!need(p, '{'))
    return false;
  unsigned mark = p->nscope;
  while (p->kind != '}')
    if (!statement(p, depth))
      return false;
  while (p->nscope > mark)
    p->bind[p->scope[--p->nscope]].type = 0;
  advance(p);
  return true;
}
static bool let(Parser *p) {
  advance(p);
  Bind b = {.mut = take(p, TK_MUT)};
  Span at = p->tok;
  unsigned id;
  unsigned char declared = 0;
  if (!name(p, &id))
    return false;
  if (p->bind[id].type)
    return fail(p, 207, at, "duplicate binding");
  if (take(p, ':') && !type(p, &declared))
    return false;
  Value v = {0};
  bool value = take(p, '=');
  if (!value && (!b.mut || !declared))
    return need(p, '=');
  if (value) {
    if (!expression(p, &v, 0))
      return false;
    if (declared && v.type != declared)
      return fail(p, 208, v.at, "type mismatch");
  }
  b.type = value ? v.type : declared;
  b.index = v.reg;
  if (b.mut) {
    if (!new_slot(p, b.type, at, &b.index))
      return false;
    if (value) {
      if (!store(p, b.index, v.reg, at))
        return false;
      initialize(p, b.index);
    }
  }
  declare(p, id, b);
  return true;
}
/* The name is consumed and '=' is the current token. */
static bool assignment(Parser *p, unsigned id, Span at) {
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, at, "unknown local");
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  advance(p);
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (v.type != b.type)
    return fail(p, 208, v.at, "type mismatch");
  if (!store(p, b.index, v.reg, at))
    return false;
  initialize(p, b.index);
  return true;
}
/* Ends a branch that can fall through. Returns the block to patch, or 0. */
static unsigned leave(Parser *p, Span at) {
  if (!p->live)
    return 0;
  close_block(p, JUMP, 0, at);
  return p->block;
}
static bool conditional(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  Value c;
  if (!condition(p, &c))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, c.reg, at);
  Init before = p->init;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = (uint16_t)p->block;
  if (!block(p, depth + 1))
    return false;
  /* Block 0 is the first entry, so it can never end a branch. */
  unsigned yes = leave(p, at), no = 0;
  Init after = p->init;
  bool yes_live = p->live, no_live = true, other = false;
  p->init = before;
  p->live = true;
  if (take(p, TK_ELSE)) {
    other = true;
    if (!open_block(p, at))
      return false;
    p->ir->blocks[head].other = (uint16_t)p->block;
    if (p->kind == TK_IF) {
      if (depth >= NEST)
        return fail(p, 2, p->tok, "nesting limit");
      if (!conditional(p, depth + 1))
        return false;
    } else if (!block(p, depth + 1))
      return false;
    no_live = p->live;
    no = leave(p, at);
  }
  p->live = yes_live || no_live;
  if (!p->live)
    return true;
  if (!open_block(p, at))
    return false;
  if (!other)
    p->ir->blocks[head].other = (uint16_t)p->block;
  if (yes)
    p->ir->blocks[yes].to = (uint16_t)p->block;
  if (no)
    p->ir->blocks[no].to = (uint16_t)p->block;
  /* Join: intersect the branches that fall through. */
  if (yes_live && no_live)
    for (unsigned w = 0; w < SLOTS / 64; w++)
      p->init.bits[w] &= after.bits[w];
  else if (yes_live)
    p->init = after;
  return true;
}
static bool loop(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  unsigned before_loop = p->block;
  close_block(p, JUMP, 0, at);
  if (!open_block(p, at))
    return false;
  unsigned header = p->block;
  p->ir->blocks[before_loop].to = (uint16_t)header;
  Value c;
  if (!condition(p, &c))
    return false;
  unsigned head = p->block;
  close_block(p, BRANCH, c.reg, at);
  Init before = p->init;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].to = (uint16_t)p->block;
  if (!block(p, depth + 1))
    return false;
  unsigned back = leave(p, at);
  if (back)
    p->ir->blocks[back].to = (uint16_t)header;
  p->init = before;
  p->live = true;
  if (!open_block(p, at))
    return false;
  p->ir->blocks[head].other = (uint16_t)p->block;
  return true;
}
static bool result(Parser *p, const Value *v, Span at) {
  if (v->type != p->fn->returns)
    return fail(p, 208, v->at, "type mismatch");
  close_block(p, RETURN, v->reg, at);
  p->live = false;
  return true;
}
static bool reachable(Parser *p) {
  if (p->live)
    return true;
  if (!p->kind)
    return fail(p, 102, p->tok, "unexpected token");
  return fail(p, 212, p->tok, "unreachable code");
}
static bool statement(Parser *p, unsigned depth) {
  if (!reachable(p))
    return false;
  switch (p->kind) {
  case TK_LET:
    return let(p);
  case TK_IF:
    return conditional(p, depth);
  case TK_WHILE:
    return loop(p, depth);
  case TK_RETURN: {
    Span at = p->tok;
    advance(p);
    Value v;
    return expression(p, &v, 0) && result(p, &v, at);
  }
  case TK_ID: {
    Span at = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    if (p->kind != '=')
      return fail(p, 102, at, "unexpected token");
    return assignment(p, id, at);
  }
  default:
    return fail(p, 102, p->tok, "unexpected token");
  }
}
/* A function body may end in a tail expression, unlike a nested block. */
static bool body(Parser *p) {
  if (!need(p, '{'))
    return false;
  while (p->kind != '}') {
    unsigned k = p->kind;
    if (k == TK_LET || k == TK_IF || k == TK_WHILE || k == TK_RETURN) {
      if (!statement(p, 0))
        return false;
      continue;
    }
    if (!reachable(p))
      return false;
    if (k == TK_ID) {
      Span at = p->tok;
      unsigned id;
      if (!name(p, &id))
        return false;
      if (p->kind == '=') {
        if (!assignment(p, id, at))
          return false;
        continue;
      }
      p->pending = true;
      p->pending_id = id;
      p->pending_at = at;
    }
    Value v;
    if (!expression(p, &v, 0) || !result(p, &v, v.at))
      return false;
    if (!take(p, '}'))
      return fail(p, 105, p->tok, "expected operator or }");
    return true;
  }
  if (p->live)
    return fail(p, 104, p->tok, "expected expression");
  advance(p);
  return true;
}
static bool parameter(Parser *p) {
  Span at = p->tok;
  unsigned id;
  Bind b = {0};
  if (!name(p, &id))
    return false;
  if (p->bind[id].type)
    return fail(p, 207, at, "duplicate binding");
  if (!need(p, ':') || !type(p, &b.type) ||
      !push(p, (Inst){.op = PARAM, .type = b.type, .at = at}, &b.index))
    return false;
  declare(p, id, b);
  return true;
}
static bool file(Parser *p) {
  IR *r = p->ir;
  bool main_seen = false;
  if (!utf8(p))
    return false;
  advance(p);
  do {
    if (r->nf == FUNCS)
      return fail(p, 2, p->tok, "function limit");
    Span declaration = p->tok;
    if (!need(p, TK_FN))
      return false;
    if (r->nf && !p->kind)
      return fail(p, 102, declaration, "incomplete declaration");
    Function *f = &r->f[r->nf];
    f->name = p->tok;
    f->first = r->count;
    f->block = r->nb;
    f->slot = r->ns;
    p->fn = f;
    bool main_name = word(p, "main");
    if (!name(p, &f->symbol))
      return false;
    if (resolve(r, f->symbol) >= 0)
      return fail(p, 207, f->name, "duplicate function");
    if (!need(p, '('))
      return false;
    memset(p->bind, 0, sizeof p->bind);
    memset(&p->init, 0, sizeof p->init);
    p->nscope = 0;
    p->live = true;
    if (!open_block(p, f->name))
      return false;
    if (!take(p, ')')) {
      do {
        if (f->arity == ARGS)
          return fail(p, 206, p->tok, "parameter limit");
        if (!parameter(p))
          return false;
        f->arity++;
      } while (take(p, ','));
      if (!need(p, ')'))
        return false;
    }
    if (main_name) {
      if (f->arity)
        return fail(p, 206, f->name, "main takes no arguments");
      main_seen = true;
      r->main_id = r->nf;
    }
    if (!need(p, TK_ARROW))
      return false;
    Span returns = p->tok;
    if (!type(p, &f->returns))
      return false;
    if (main_name && f->returns != U64)
      return fail(p, 202, returns, "expected u64");
    if (!body(p))
      return false;
    f->end = r->count;
    f->block_end = r->nb;
    f->slot_end = r->ns;
    r->nf++;
  } while (p->kind);
  return main_seen || fail(p, 201, r->f[0].name, "missing main");
}
bool parse(IR *ir, const unsigned char *src, Error *err) {
  Parser *p = calloc(1, sizeof *p);
  if (!p) {
    *err = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  p->ir = ir;
  p->src = src;
  p->err = err;
  bool ok = file(p) && !err->code;
  free(p);
  return ok;
}
