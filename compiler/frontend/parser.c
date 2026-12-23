#include "frontend/parser.h"
#include <stddef.h>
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
/* p->cells is the extent of every ARRAY and COPY made so far. */
static bool cells(Parser *p, uint64_t n, Span at) {
  return p->cells + n <= ARRAY_CELLS || fail(p, 2, at, "array element limit");
}
static bool constant(Parser *p, uint64_t value, Span at, uint16_t *out) {
  Inst i = {.op = CONSTANT, .type = U64, .at = at};
  i.value = value;
  return push(p, i, out);
}
/* [a, b, c]: the array is made first, then each element is stored in order. */
static bool literal(Parser *p, uint16_t *out) {
  Span at = p->tok;
  advance(p);
  if (!cells(p, 0, at) ||
      !push(p, (Inst){.op = ARRAY, .type = OWN, .at = at}, out))
    return false;
  uint64_t n = 0;
  if (take(p, ']'))
    return true;
  do {
    Value v;
    Inst i = {.op = SET, .at = at, .n = 3};
    i.arg[0] = *out;
    if (!cells(p, 1, at) || !constant(p, n, at, &i.arg[1]))
      return false;
    if (!expression(p, &v, 0))
      return false;
    if (v.type != U64)
      return fail(p, 208, v.at, "type mismatch");
    i.arg[2] = v.reg;
    if (!push(p, i, NULL))
      return false;
    p->ir->ins[*out].value = ++n;
    p->cells++;
  } while (take(p, ','));
  return need(p, ']');
}
static bool zeroed(Parser *p, uint16_t *out) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '('))
    return false;
  Span size = p->tok;
  if (!take(p, TK_NUM))
    return fail(p, 104, size, "expected expression");
  uint64_t n = 0;
  for (unsigned j = size.start; j < size.end; j++) {
    n = n * 10 + (unsigned)(p->src[j] - '0');
    if (n > ARRAY_CELLS)
      return fail(p, 2, size, "array element limit");
  }
  Inst i = {.op = ARRAY, .type = OWN, .at = at};
  i.value = n;
  if (!need(p, ')') || !cells(p, n, size) || !push(p, i, out))
    return false;
  p->cells += n;
  return true;
}
static bool copied(Parser *p, uint16_t *out) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '('))
    return false;
  Span where = p->tok;
  unsigned id;
  if (!name(p, &id))
    return false;
  Bind b = p->bind[id];
  if (!b.type)
    return fail(p, 204, where, "unknown local");
  const Inst *s = &p->ir->ins[b.index];
  if (b.type != OWN || s->op == ALLOC)
    return fail(p, 208, where, "type mismatch");
  while (s->op == COPY)
    s = &p->ir->ins[s->arg[0]];
  Inst i = {.op = COPY, .type = OWN, .at = at, .n = 1};
  i.arg[0] = b.index;
  if (!need(p, ')') || !cells(p, s->value, where) || !push(p, i, out))
    return false;
  p->cells += s->value;
  return true;
}
static bool allocation(Parser *p, uint16_t *out) {
  Span at = p->tok;
  advance(p);
  if (!p->nopen)
    return fail(p, 217, at, "allocation outside a region");
  if (!need(p, '('))
    return false;
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (v.type != U64)
    return fail(p, 208, v.at, "type mismatch");
  Inst i = {.op = ALLOC, .type = OWN, .at = at, .n = 1};
  i.target = p->open[p->nopen - 1];
  i.arg[0] = v.reg;
  return need(p, ')') && push(p, i, out);
}
/* Binds new owning storage. The binding is the only name it ever has. */
static bool owner(Parser *p, unsigned id, bool mut, unsigned char declared) {
  Bind b = {.type = OWN, .mut = mut};
  if (declared)
    return fail(p, 208, p->tok, "type mismatch");
  if (++p->ir->terms > TERMS)
    return fail(p, 2, p->tok, "too many terms");
  bool ok = p->kind == TK_ALLOC   ? allocation(p, &b.index)
            : p->kind == TK_ARRAY ? zeroed(p, &b.index)
            : p->kind == TK_COPY  ? copied(p, &b.index)
                                  : literal(p, &b.index);
  if (ok)
    declare(p, id, b);
  return ok;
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
  if (value && (p->kind == TK_ALLOC || p->kind == TK_ARRAY ||
                p->kind == TK_COPY || p->kind == '['))
    return owner(p, id, b.mut, declared);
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
  b.root = v.root;
  if (b.type == VIEW && b.mut)
    return fail(p, 214, at, "a view binding cannot be mutable");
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
  if (b.type == OWN)
    return fail(p, 213, at, "owning storage cannot be reassigned");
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
/* name[index] = value, with '=' the current token. A view in scope freezes the
   storage it reads until the end of its block. */
static bool element_store(Parser *p, unsigned id, Span at, const Access *a) {
  Bind b = p->bind[id];
  if (b.type == VIEW)
    return fail(p, 215, at, "cannot write through a read-only view");
  if (!b.mut)
    return fail(p, 209, at, "binding is not mutable");
  if (a->slice)
    return fail(p, 102, p->tok, "unexpected token");
  for (unsigned s = 0; s < p->nscope; s++) {
    Bind held = p->bind[p->scope[s]];
    if (held.type == VIEW && held.root == b.index)
      return fail(p, 216, at, "storage is read by a view in scope");
  }
  advance(p);
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (v.type != U64)
    return fail(p, 208, v.at, "type mismatch");
  Inst i = {.op = SET, .at = a->at, .n = 3};
  i.arg[0] = b.index;
  i.arg[1] = a->index;
  i.arg[2] = v.reg;
  return push(p, i, NULL);
}
static bool region_mark(Parser *p, unsigned op, unsigned id, Span at) {
  Inst i = {.op = (unsigned char)op, .at = at, .target = (uint16_t)id};
  return push(p, i, NULL);
}
static bool region(Parser *p, unsigned depth) {
  Span at = p->tok;
  advance(p);
  if (p->ir->nr == REGIONS || p->nopen > NEST)
    return fail(p, 2, at, "region limit");
  unsigned id = ++p->ir->nr;
  if (!region_mark(p, REGION_ENTER, id, at))
    return false;
  p->open[p->nopen++] = (uint16_t)id;
  if (!block(p, depth + 1))
    return false;
  p->nopen--;
  /* A return inside the block has already left the region. */
  return !p->live || region_mark(p, REGION_EXIT, id, at);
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
    /* No slot past the last one made can be set in either branch. */
    for (unsigned w = 0; w < (p->ir->ns + 63) / 64; w++)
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
  for (unsigned r = p->nopen; r > 0; r--)
    if (!region_mark(p, REGION_EXIT, p->open[r - 1], at))
      return false;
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
  case TK_REGION:
    return region(p, depth);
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
    if (p->kind == '[') {
      Access a;
      if (!subscript(p, id, at, &a, 0))
        return false;
      if (p->kind != '=')
        return fail(p, 102, at, "unexpected token");
      return element_store(p, id, at, &a);
    }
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
    if (k == TK_LET || k == TK_IF || k == TK_WHILE || k == TK_REGION ||
        k == TK_RETURN) {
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
      if (p->kind == '[') {
        Access a;
        if (!subscript(p, id, at, &a, 0))
          return false;
        if (p->kind == '=') {
          if (!element_store(p, id, at, &a))
            return false;
          continue;
        }
        if (++p->ir->terms > TERMS)
          return fail(p, 2, at, "too many terms");
        if (!element(p, &a, at, &p->parsed_value))
          return false;
        p->parsed = true;
      } else {
        p->pending = true;
        p->pending_id = id;
        p->pending_at = at;
      }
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
  if (!need(p, ':'))
    return false;
  if (p->kind == TK_ID && word(p, "u64")) {
    advance(p);
    b.type = U64;
    if (take(p, '[')) {
      if (!need(p, ']'))
        return false;
      b.type = VIEW;
    }
  } else if (!type(p, &b.type))
    return false;
  if (!push(p, (Inst){.op = PARAM, .type = b.type, .at = at}, &b.index))
    return false;
  b.root = b.index;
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
    *f = (Function){0};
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
    while (p->nscope)
      p->bind[p->scope[--p->nscope]].type = 0;
    memset(&p->init, 0, sizeof p->init);
    p->nopen = 0;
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
  ir->nf = ir->count = ir->nb = ir->ns = ir->nr = ir->main_id = ir->terms = 0;
  Parser *p = malloc(sizeof *p);
  if (!p) {
    *err = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  memset(p, 0, offsetof(Parser, names));
  memset(p->index, 0, sizeof p->index);
  p->ir = ir;
  p->src = src;
  p->err = err;
  bool ok = file(p) && !err->code;
  free(p);
  return ok;
}
