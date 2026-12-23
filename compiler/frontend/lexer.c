#include "frontend/parser.h"
#include <string.h>
bool fail(Parser *p, unsigned code, Span at, const char *msg) {
  if (!p->err->code)
    *p->err = (Error){code, at, msg};
  return false;
}
static unsigned width(unsigned c) {
  return c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
}
bool utf8(Parser *p) {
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
bool word(Parser *p, const char *s) {
  return strlen(s) == p->tok.end - p->tok.start &&
         !memcmp(p->src + p->tok.start, s, strlen(s));
}
static unsigned keyword(Parser *p) {
  static const struct {
    const char *text;
    unsigned kind;
  } words[] = {{"fn", TK_FN},         {"let", TK_LET},     {"mut", TK_MUT},
               {"if", TK_IF},         {"else", TK_ELSE},   {"while", TK_WHILE},
               {"return", TK_RETURN}, {"true", TK_TRUE},   {"false", TK_FALSE},
               {"region", TK_REGION}, {"alloc", TK_ALLOC}, {"array", TK_ARRAY},
               {"len", TK_LEN},       {"copy", TK_COPY}};
  for (unsigned i = 0; i < sizeof words / sizeof *words; i++)
    if (word(p, words[i].text))
      return words[i].kind;
  return TK_ID;
}
static unsigned pair(unsigned a, unsigned b) {
  if (a == '-' && b == '>')
    return TK_ARROW;
  if (a == '=' && b == '=')
    return TK_EQ;
  if (a == '!' && b == '=')
    return TK_NE;
  if (a == '<' && b == '=')
    return TK_LE;
  if (a == '>' && b == '=')
    return TK_GE;
  if (a == '&' && b == '&')
    return TK_AND;
  if (a == '|' && b == '|')
    return TK_OR;
  if (a == '.' && b == '.')
    return TK_DOTS;
  return 0;
}
void advance(Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->ir->bytes, a = p->tok.end;
  while (a < n && s[a] && strchr(" \t\r\n\f", s[a]))
    a++;
  p->tok = (Span){a, a};
  p->kind = 0;
  if (a == n)
    return;
  unsigned c = s[a], b = a + 1, two = b < n ? pair(c, s[b]) : 0;
  if (letter(c)) {
    while (b < n && (letter(s[b]) || digit(s[b])))
      b++;
    p->tok.end = b;
    p->kind = keyword(p);
  } else if (digit(c)) {
    while (b < n && digit(s[b]))
      b++;
    p->kind = TK_NUM;
  } else if (two) {
    b++;
    p->kind = two;
  } else if (c && strchr("(){}[],:=+-*/%<>!", (int)c))
    p->kind = c;
  else {
    b = a + width(c);
    p->kind = TK_BAD;
    fail(p, 101, (Span){a, b}, "unsupported character");
  }
  p->tok.end = b;
}
bool take(Parser *p, unsigned k) {
  if (p->kind != k)
    return false;
  advance(p);
  return true;
}
bool need(Parser *p, unsigned k) {
  return take(p, k) || fail(p, 102, p->tok, "unexpected token");
}
bool name(Parser *p, unsigned *id) {
  Span t = p->tok;
  if (!take(p, TK_ID))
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
bool type(Parser *p, unsigned char *out) {
  if (p->kind != TK_ID)
    return fail(p, 103, p->tok, "expected identifier");
  if (word(p, "u64"))
    *out = U64;
  else if (word(p, "bool"))
    *out = BOOL;
  else
    return fail(p, 202, p->tok, "expected u64 or bool");
  advance(p);
  /* Only a parameter may name a view type, and it is parsed separately. */
  return p->kind != '[' || fail(p, 202, p->tok, "expected u64 or bool");
}
