#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
enum { ID = 256, NUM, ARROW, FN, LET, BAD, SYMS = 2048 };
typedef struct {
  IR *ir;
  const unsigned char *src;
  Error *err;
  Span tok, names[SYMS];
  unsigned ns, kind, locals[SYMS];
} Parser;
static bool fail(Parser *p, unsigned code, Span at, const char *msg) {
  if (!p->err->code)
    *p->err = (Error){code, at, msg};
  return false;
}
static unsigned width(unsigned c) {
  return c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
}
static bool utf8(Parser *p) {
  for (unsigned i = 0; i < p->ir->bytes;) {
    unsigned c = p->src[i], w = width(c), j = 1;
    if (c < 128) {
      i++;
      continue;
    }
    if (c >= 194 && c <= 244) {
      while (j < w && i + j < p->ir->bytes) {
        unsigned d = p->src[i + j];
        if (d < 128 || d > 191 ||
            (j == 1 && ((c == 224 && d < 160) || (c == 237 && d >= 160) ||
                        (c == 240 && d < 144) || (c == 244 && d >= 144))))
          break;
        j++;
      }
    }
    if (j != w)
      return fail(p, 11, (Span){i, i + j}, "invalid UTF-8");
    i += w;
  }
  return true;
}
static bool letter(unsigned c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static bool digit(unsigned c) { return c >= '0' && c <= '9'; }
static bool word(Parser *p, const char *s) {
  return strlen(s) == p->tok.end - p->tok.start &&
         !memcmp(p->src + p->tok.start, s, strlen(s));
}
static void advance(Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->ir->bytes, a = p->tok.end;
  while (a < n && s[a] && strchr(" \t\r\n\f", s[a]))
    a++;
  p->tok = (Span){a, a};
  p->kind = 0;
  if (a == n)
    return;
  unsigned c = s[a], b = a + 1;
  if (letter(c)) {
    while (b < n && (letter(s[b]) || digit(s[b])))
      b++;
    p->tok.end = b;
    p->kind = word(p, "fn") ? FN : word(p, "let") ? LET : ID;
  } else if (digit(c)) {
    while (b < n && digit(s[b]))
      b++;
    p->kind = NUM;
  } else if (c == '-' && b < n && s[b] == '>') {
    b++;
    p->kind = ARROW;
  } else if (c && strchr("(){},:=+", (int)c))
    p->kind = c;
  else {
    b = a + width(c);
    p->kind = BAD;
    fail(p, 101, (Span){a, b}, "unsupported character");
  }
  p->tok.end = b;
}
static bool take(Parser *p, unsigned k) {
  if (p->kind != k)
    return false;
  advance(p);
  return true;
}
static bool need(Parser *p, unsigned k) {
  return take(p, k) || fail(p, 102, p->tok, "unexpected token");
}
static bool name(Parser *p, unsigned *id) {
  Span t = p->tok;
  if (!take(p, ID))
    return fail(p, 103, t, "expected identifier");
  for (unsigned i = 0; i < p->ns; i++) {
    Span a = p->names[i];
    if (t.end - t.start == a.end - a.start &&
        !memcmp(p->src + t.start, p->src + a.start, a.end - a.start)) {
      *id = i;
      return true;
    }
  }
  if (p->ns == SYMS)
    return fail(p, 2, t, "symbol limit");
  *id = p->ns;
  p->names[p->ns++] = t;
  return true;
}
static bool type(Parser *p) {
  if (p->kind != ID)
    return fail(p, 103, p->tok, "expected identifier");
  if (!word(p, "u64"))
    return fail(p, 202, p->tok, "expected u64");
  advance(p);
  return true;
}
static bool push(Parser *p, Inst i, unsigned *out) {
  if (p->ir->count == OPS)
    return fail(p, 2, i.at, "instruction limit");
  i.type = U64;
  *out = p->ir->count;
  p->ir->ins[p->ir->count++] = i;
  return true;
}
static bool expr(Parser *, unsigned *, unsigned);
static bool atom(Parser *p, unsigned *out, unsigned depth) {
  Inst i = {.at = p->tok};
  if (++p->ir->terms > TERMS)
    return fail(p, 2, p->tok, "too many terms");
  if (take(p, NUM)) {
    i.op = CONST64;
    for (unsigned j = i.at.start; j < i.at.end; j++) {
      unsigned d = p->src[j] - '0';
      if (i.value > (UINT64_MAX - d) / 10)
        return fail(p, 203, i.at, "literal outside u64");
      i.value = i.value * 10 + d;
    }
    return push(p, i, out);
  }
  if (p->kind != ID)
    return fail(p, 104, p->tok, "expected expression");
  unsigned id;
  if (!name(p, &id))
    return false;
  if (!take(p, '(')) {
    if (!p->locals[id])
      return fail(p, 204, i.at, "unknown local");
    *out = p->locals[id] - 1;
    return true;
  }
  int k = resolve(p->ir, id);
  if (k < 0)
    return fail(p, 205, i.at, "expected earlier function");
  i.op = CALL;
  i.target = (uint16_t)k;
  if (!take(p, ')')) {
    do {
      unsigned arg;
      if (i.n == ARGS)
        return fail(p, 206, i.at, "argument limit");
      if (!expr(p, &arg, depth + 1))
        return false;
      i.arg[i.n++] = (uint16_t)arg;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != p->ir->f[k].arity)
    return fail(p, 206, i.at, "wrong argument count");
  return push(p, i, out);
}
static bool expr(Parser *p, unsigned *out, unsigned depth) {
  if (depth > 32)
    return fail(p, 2, p->tok, "nesting limit");
  if (!atom(p, out, depth))
    return false;
  while (p->kind == '+') {
    Inst i = {.op = ADD, .at = p->tok, .n = 2};
    if (p->ir->terms == TERMS)
      return fail(p, 2, i.at, "too many terms");
    advance(p);
    unsigned right;
    if (!atom(p, &right, depth))
      return false;
    i.arg[0] = (uint16_t)*out;
    i.arg[1] = (uint16_t)right;
    if (!push(p, i, out))
      return false;
  }
  return true;
}
static bool binding(Parser *p, bool param) {
  Span at = p->tok;
  unsigned id, value;
  if (!name(p, &id))
    return false;
  if (p->locals[id])
    return fail(p, 207, at, "duplicate binding");
  if (param) {
    if (!need(p, ':') || !type(p) ||
        !push(p, (Inst){.op = PARAM, .at = at}, &value))
      return false;
  } else if (!need(p, '=') || !expr(p, &value, 0))
    return false;
  p->locals[id] = value + 1;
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
    if (!need(p, FN))
      return false;
    if (r->nf && !p->kind)
      return fail(p, 102, declaration, "incomplete declaration");
    Function *f = &r->f[r->nf];
    f->name = p->tok;
    f->first = r->count;
    bool main_name = word(p, "main");
    if (!name(p, &f->symbol))
      return false;
    if (resolve(r, f->symbol) >= 0)
      return fail(p, 207, f->name, "duplicate function");
    if (!need(p, '('))
      return false;
    memset(p->locals, 0, sizeof p->locals);
    if (!take(p, ')')) {
      do {
        if (f->arity == ARGS)
          return fail(p, 206, p->tok, "parameter limit");
        if (!binding(p, true))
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
    if (!need(p, ARROW) || !type(p) || !need(p, '{'))
      return false;
    while (take(p, LET))
      if (!binding(p, false))
        return false;
    if (!expr(p, &f->result, 0))
      return false;
    if (!take(p, '}'))
      return fail(p, 105, p->tok, "expected + or }");
    f->end = r->count;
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
