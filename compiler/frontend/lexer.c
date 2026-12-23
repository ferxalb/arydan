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
static unsigned keyword(const Parser *p) {
  static const struct {
    char text[7];
    unsigned char length;
    unsigned short kind;
  } words[] = {
      {"fn", 2, TK_FN},         {"let", 3, TK_LET},     {"mut", 3, TK_MUT},
      {"if", 2, TK_IF},         {"else", 4, TK_ELSE},   {"while", 5, TK_WHILE},
      {"return", 6, TK_RETURN}, {"true", 4, TK_TRUE},   {"false", 5, TK_FALSE},
      {"region", 6, TK_REGION}, {"alloc", 5, TK_ALLOC}, {"array", 5, TK_ARRAY},
      {"len", 3, TK_LEN},       {"copy", 4, TK_COPY}};
  const unsigned char *s = p->src + p->tok.start;
  unsigned n = p->tok.end - p->tok.start;
  for (unsigned i = 0; i < sizeof words / sizeof *words; i++)
    if (words[i].length == n && !memcmp(s, words[i].text, n))
      return words[i].kind;
  return TK_ID;
}
static unsigned pair(unsigned a, unsigned b) {
  switch (a) {
  case '-':
    return b == '>' ? TK_ARROW : 0;
  case '=':
    return b == '=' ? TK_EQ : 0;
  case '!':
    return b == '=' ? TK_NE : 0;
  case '<':
    return b == '=' ? TK_LE : b == '<' ? TK_SHL : 0;
  case '>':
    return b == '=' ? TK_GE : b == '>' ? TK_SHR : 0;
  case '&':
    return b == '&' ? TK_AND : 0;
  case '|':
    return b == '|' ? TK_OR : 0;
  case '.':
    return b == '.' ? TK_DOTS : 0;
  case ':':
    return b == ':' ? TK_PATH : 0;
  default:
    return 0;
  }
}
static bool single(unsigned c) {
  switch (c) {
  case '(':
  case ')':
  case '{':
  case '}':
  case '[':
  case ']':
  case ',':
  case ':':
  case '=':
  case '+':
  case '-':
  case '*':
  case '/':
  case '%':
  case '<':
  case '>':
  case '!':
  case '&':
  case '|':
  case '^':
  case '~':
  case '.':
    return true;
  default:
    return false;
  }
}
static bool hex(unsigned c) {
  return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static const struct {
  char text[4];
  unsigned char length, type;
} suffixes[] = {{"u8", 2, U8},   {"u16", 3, U16}, {"u32", 3, U32},
                {"u64", 3, U64}, {"i8", 2, I8},   {"i16", 3, I16},
                {"i32", 3, I32}, {"i64", 3, I64}};
/* The suffix that ends a number at s[b], or 0. One followed by a letter or
   digit is not a suffix, so a plain decimal still ends where it always did. */
static unsigned suffix_at(const unsigned char *s, unsigned n, unsigned b,
                          unsigned *length) {
  for (unsigned i = 0; i < sizeof suffixes / sizeof *suffixes; i++) {
    unsigned w = suffixes[i].length;
    if (n - b >= w && !memcmp(s + b, suffixes[i].text, w) &&
        (b + w == n || !(letter(s[b + w]) || digit(s[b + w])))) {
      *length = w;
      return suffixes[i].type;
    }
  }
  return 0;
}
/* FNV-1a. A source can collide names on purpose, which costs at most a scan of
   the SYMS names the limit allows. */
static uint32_t hash(const unsigned char *s, unsigned n) {
  uint32_t h = UINT32_C(2166136261);
  for (unsigned i = 0; i < n; i++)
    h = (h ^ s[i]) * UINT32_C(16777619);
  return h;
}
/* The symbol a name was interned as, plus one, or 0. Adds nothing. */
static unsigned interned(const Parser *p, unsigned start, unsigned n) {
  const unsigned char *s = p->src + start;
  unsigned at = hash(s, n) % INDEXED;
  for (; p->index[at]; at = (at + 1) % INDEXED) {
    Span a = p->names[p->index[at] - 1];
    if (n == a.end - a.start && !memcmp(s, p->src + a.start, n))
      return p->index[at];
  }
  return 0;
}
/* Whether the word at s[b] is a binding in scope, the one being initialized or
   an earlier function. Before numbers had prefixes and suffixes, a number ended
   at its first letter and such a word began the next statement or the tail, as
   in `let a=5u64(3)`. No other word there could be accepted, so splitting
   exactly these keeps every earlier program. */
static bool separate(const Parser *p, unsigned b) {
  unsigned end = b;
  while (end < p->ir->bytes && (letter(p->src[end]) || digit(p->src[end])))
    end++;
  unsigned id = interned(p, b, end - b);
  return id && (id == p->naming || p->bind[id - 1].type ||
                resolve(p->ir, id - 1) >= 0);
}
/* External so that this rare path stays out of the token loop. The end of the
   number at s[a], whose leading digits stop at the letter s[b].
 */
unsigned numeral(Parser *p, unsigned a, unsigned b) {
  const unsigned char *s = p->src;
  unsigned n = p->ir->bytes, w = 0;
  bool prefixed = false;
  if (separate(p, b))
    return b;
  if (s[a] == '0' && b == a + 1 && b + 1 < n &&
      ((s[b] == 'x' && hex(s[b + 1])) ||
       (s[b] == 'b' && (s[b + 1] == '0' || s[b + 1] == '1')))) {
    bool binary = s[b] == 'b';
    prefixed = true;
    b++;
    while (b < n && (binary ? s[b] == '0' || s[b] == '1' : hex(s[b])))
      b++;
  }
  if (suffix_at(s, n, b, &w))
    return b + w;
  if (prefixed && b < n && (letter(s[b]) || digit(s[b])))
    fail(p, 218, (Span){a, b + 1}, "malformed integer literal");
  return b;
}
bool number_value(const Parser *p, Span at, uint64_t *out,
                  unsigned char *suffix) {
  const unsigned char *s = p->src;
  unsigned i = at.start, end = at.end, base = 10, w = 0;
  /* Plain decimal, the common form, divides by a constant only. */
  uint64_t value = 0;
  /* Nineteen digits cannot exceed u64, so only a longer number is checked. */
  unsigned safe = end - i < 19 ? end : i + 19;
  for (; i < safe && digit(s[i]); i++)
    value = value * 10 + (s[i] - '0');
  for (; i < end && digit(s[i]); i++) {
    unsigned d = s[i] - '0';
    if (value > (UINT64_MAX - d) / 10)
      break;
    value = value * 10 + d;
  }
  if (i == end) {
    *suffix = 0;
    *out = value;
    return true;
  }
  i = at.start;
  value = 0;
  if (end - i > 2 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'b')) {
    base = s[i + 1] == 'x' ? 16 : 2;
    i += 2;
  }
  *suffix = 0;
  for (unsigned j = i; j < end; j++)
    if (s[j] == 'u' || s[j] == 'i') {
      *suffix = (unsigned char)suffix_at(s, end, j, &w);
      end = j;
      break;
    }
  for (; i < end; i++) {
    unsigned c = s[i], d = digit(c) ? c - '0' : (c | 32) - 'a' + 10;
    if (value > (UINT64_MAX - d) / base)
      return false;
    value = value * base + d;
  }
  *out = value;
  return true;
}
void advance(Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->ir->bytes, a = p->tok.end;
  while (a < n && (s[a] == ' ' || s[a] == '\n' || s[a] == '\t' ||
                   s[a] == '\r' || s[a] == '\f'))
    a++;
  p->tok = (Span){a, a};
  p->kind = 0;
  if (a == n)
    return;
  unsigned c = s[a], b = a + 1, two = 0;
  if (letter(c)) {
    while (b < n && (letter(s[b]) || digit(s[b])))
      b++;
    p->tok.end = b;
    p->kind = keyword(p);
  } else if (digit(c)) {
    while (b < n && digit(s[b]))
      b++;
    /* Only a base prefix or a suffix puts a letter here. */
    if (b < n && letter(s[b]))
      b = numeral(p, a, b);
    p->kind = TK_NUM;
  } else if (b < n && (two = pair(c, s[b])) != 0) {
    b++;
    p->kind = two;
  } else if (single(c))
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
  unsigned n = t.end - t.start;
  unsigned at = hash(p->src + t.start, n) % INDEXED;
  for (; p->index[at]; at = (at + 1) % INDEXED) {
    Span a = p->names[p->index[at] - 1];
    if (n == a.end - a.start &&
        !memcmp(p->src + t.start, p->src + a.start, n)) {
      *id = p->index[at] - 1u;
      return true;
    }
  }
  if (p->ns == SYMS)
    return fail(p, 2, t, "symbol limit");
  *id = p->ns;
  p->bind[p->ns] = (Bind){0};
  p->names[p->ns++] = t;
  p->index[at] = (uint16_t)p->ns;
  return true;
}
unsigned type_here(Parser *p) {
  static const struct {
    const char *text;
    unsigned char type;
  } names[] = {{"u64", U64}, {"bool", BOOL}, {"u8", U8},
               {"u16", U16}, {"u32", U32},   {"i8", I8},
               {"i16", I16}, {"i32", I32},   {"i64", I64}};
  if (p->kind != TK_ID)
    return 0;
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
    if (word(p, names[i].text))
      return names[i].type;
  /* A declared name is already interned, so this adds nothing for one. */
  unsigned id = interned(p, p->tok.start, p->tok.end - p->tok.start);
  return id ? p->bind[id - 1].nominal : 0;
}
/* A type held by value. Storage and view types are spelled separately. */
bool type(Parser *p, unsigned char *out) {
  if (p->kind != TK_ID)
    return fail(p, 103, p->tok, "expected identifier");
  *out = (unsigned char)type_here(p);
  if (!*out)
    return fail(p, 202, p->tok, "expected a type name");
  advance(p);
  return true;
}
