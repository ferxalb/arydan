#include "frontend/parser.h"
#include <stdlib.h>
#include <string.h>
bool fail(Parser *p, unsigned code, Span at, const char *msg) {
  if (!p->err->code) {
    *p->err = (Error){code, at, msg,
                      p->front ? p->front->scope[p->module].source : 0};
    p->mismatch = code == 208 && p->plain && !p->contextual;
  }
  return false;
}
static unsigned width(unsigned c) {
  return c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
}
static bool utf8_bytes(const unsigned char *src, unsigned length, Error *err) {
  for (unsigned i = 0; i < length;) {
    unsigned c = src[i], w = width(c), j = 1;
    if (c < 128) {
      i++;
      /* Eight at once, as long as all of them are ASCII. */
      uint64_t next;
      while (length - i >= sizeof next &&
             (memcpy(&next, src + i, sizeof next),
              !(next & UINT64_C(0x8080808080808080))))
        i += sizeof next;
      continue;
    }
    if (c >= 194 && c <= 244) {
      while (j < w && i + j < length) {
        unsigned d = src[i + j];
        if (d < 128 || d > 191 ||
            (j == 1 && ((c == 224 && d < 160) || (c == 237 && d >= 160) ||
                        (c == 240 && d < 144) || (c == 244 && d >= 144))))
          break;
        j++;
      }
    }
    if (j != w) {
      if (!err->code)
        *err = (Error){11, {i, i + j}, "invalid UTF-8", 0};
      return false;
    }
    i += w;
  }
  return true;
}
bool utf8_source(const unsigned char *s, size_t n, Error *e) {
  *e = (Error){0};
  if (n > BYTES) {
    *e = (Error){1, {0, 0}, "source too large", 0};
    return false;
  }
  return utf8_bytes(s, (unsigned)n, e);
}
bool utf8(Parser *p) {
  bool ok = utf8_bytes(p->src, p->length, p->err);
  if (!ok && p->front)
    p->err->source = p->front->scope[p->module].source;
  return ok;
}
static bool letter(unsigned c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static bool digit(unsigned c) { return c >= '0' && c <= '9'; }
bool word(const Parser *p, const char *s) {
  return strlen(s) == p->tok.end - p->tok.start &&
         !memcmp(p->src + p->tok.start, s, strlen(s));
}
static unsigned keyword_id(const unsigned char *s, unsigned n) {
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
  for (unsigned i = 0; i < sizeof words / sizeof *words; i++)
    if (words[i].length == n && !memcmp(s, words[i].text, n))
      return words[i].kind;
  return TK_ID;
}
/* The words of the 2026 edition. `len`, `fn` and `let` are none of them. */
static unsigned modern_keyword(const unsigned char *s, unsigned n) {
  static const struct {
    char text[7];
    unsigned char length;
    unsigned short kind;
  } words[] = {
      {"def", 3, TK_DEF},       {"end", 3, TK_END},     {"if", 2, TK_IF},
      {"else", 4, TK_ELSE},     {"while", 5, TK_WHILE}, {"for", 3, TK_FOR},
      {"in", 2, TK_IN},         {"return", 6, TK_RETURN},
      {"const", 5, TK_CONST},   {"use", 3, TK_USE},     {"try", 3, TK_TRY},
      {"and", 3, TK_AND},       {"or", 2, TK_OR},       {"not", 3, TK_NOT},
      {"true", 4, TK_TRUE},     {"false", 5, TK_FALSE}, {"mut", 3, TK_MUT},
      {"region", 6, TK_REGION}, {"alloc", 5, TK_ALLOC}, {"array", 5, TK_ARRAY},
      {"copy", 4, TK_COPY}};
  for (unsigned i = 0; i < sizeof words / sizeof *words; i++)
    if (words[i].length == n && !memcmp(s, words[i].text, n))
      return words[i].kind;
  return TK_ID;
}
static unsigned keyword(const Parser *p) {
  if (p->modern)
    return modern_keyword(p->src + p->tok.start, p->tok.end - p->tok.start);
  return keyword_id(p->src + p->tok.start, p->tok.end - p->tok.start);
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
  case '?':
    return true;
  default:
    return false;
  }
}
static bool hex(unsigned c) {
  return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
/* The byte at s[i] of a literal whose quote is still to come, and in *next
   where the one after it starts. 0, or the diagnostic for s[i..*next). A plain
   character stands for its own ASCII code, so only those that print do. `quote`
   is the one that ends the literal: only a character literal escapes its own
   '. */
static unsigned scan_byte(const unsigned char *s, unsigned n, unsigned i,
                          unsigned char quote, unsigned *next,
                          unsigned char *value) {
  unsigned c = s[i];
  *next = i + (c == '\\' ? 1 : width(c));
  *value = (unsigned char)c;
  if (c != '\\')
    return c >= ' ' && c <= '~' ? 0 : 101;
  if (*next == n)
    return 239;
  c = s[*next];
  *next += width(c);
  switch (c) {
  case '\'':
    *value = (unsigned char)c;
    return quote == '\'' ? 0 : 239;
  case '"':
  case '\\':
    *value = (unsigned char)c;
    return 0;
  case '0':
    *value = 0;
    return 0;
  case 'n':
    *value = '\n';
    return 0;
  case 'r':
    *value = '\r';
    return 0;
  case 't':
    *value = '\t';
    return 0;
  case 'x':
    break;
  default:
    return 239;
  }
  unsigned v = 0;
  for (unsigned k = 0; k < 2; k++) {
    if (*next == n)
      return 239;
    c = s[*next];
    *next += width(c);
    if (!hex(c))
      return 239;
    v = v * 16 + (digit(c) ? c - '0' : (c | 32) - 'a' + 10);
  }
  *value = (unsigned char)v;
  return 0;
}
unsigned literal_byte(const Parser *p, unsigned at, unsigned char *value) {
  unsigned next;
  scan_byte(p->src, p->length, at, '\'', &next, value);
  return next - at;
}
/* The end of the byte literal at s[a], whose quote is s[a + 1], or 0 with a
   diagnostic. A literal ends on the line where it starts. */
static unsigned scan_bytes(const unsigned char *s, unsigned n, unsigned a,
                           Error *error) {
  unsigned i = a + 2, next;
  for (; i < n && s[i] != '\n' && s[i] != '\r'; i = next) {
    if (s[i] == '"')
      return i + 1;
    unsigned char value;
    unsigned code = scan_byte(s, n, i, '"', &next, &value);
    if (code) {
      /* A line does not end inside the span of an escape. */
      if (code == 239 && (s[next - 1] == '\n' || s[next - 1] == '\r'))
        next--;
      *error = (Error){code,
                       {i, next},
                       code == 101 ? "unsupported character"
                                   : "malformed escape in byte literal",
                       0};
      return 0;
    }
  }
  *error = (Error){239, {a, i}, "byte literal is not closed", 0};
  return 0;
}
/* A single byte/character literal at s[a] starting with '\''. */
static unsigned scan_char(const unsigned char *s, unsigned n, unsigned a,
                          unsigned char *value, Error *error) {
  if (a + 1 >= n || s[a + 1] == '\n' || s[a + 1] == '\r') {
    *error = (Error){239, {a, a + 1}, "character literal is not closed", 0};
    return 0;
  }
  if (s[a + 1] == '\'') {
    *error = (Error){239, {a, a + 2}, "empty character literal", 0};
    return 0;
  }
  unsigned next = a + 1;
  unsigned code = scan_byte(s, n, a + 1, '\'', &next, value);
  if (code) {
    if (code == 239 && next > a + 1 &&
        (s[next - 1] == '\n' || s[next - 1] == '\r'))
      next--;
    *error = (Error){code,
                     {a + 1, next},
                     code == 101 ? "unsupported character"
                                 : "malformed escape in character literal",
                     0};
    return 0;
  }
  if (next >= n || s[next] != '\'') {
    unsigned end = next < n ? next + 1 : next;
    *error = (Error){239, {a, end}, "character literal is not closed", 0};
    return 0;
  }
  return next + 1;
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
  while (end < p->length && (letter(p->src[end]) || digit(p->src[end])))
    end++;
  unsigned id = interned(p, b, end - b);
  return id && (id == p->naming || p->bind[id - 1].type ||
                here(p, id - 1, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC));
}
static unsigned scan_numeral(const unsigned char *s, unsigned n, unsigned a,
                             unsigned b, bool *bad) {
  unsigned w = 0;
  bool prefixed = false;
  *bad = false;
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
    *bad = true;
  return b;
}
/* External so that this rare path stays out of the token loop. The end of the
   number at s[a], whose leading digits stop at the letter s[b].
 */
unsigned numeral(Parser *p, unsigned a, unsigned b) {
  if (!p->modern && separate(p, b))
    return b;
  bool bad;
  b = scan_numeral(p->src, p->length, a, b, &bad);
  if (bad)
    fail(p, 218, (Span){a, b + 1}, "malformed integer literal");
  return b;
}
/* The byte literal at s[a] becomes the token. */
static OUTLINE void byte_token(Parser *p, unsigned a) {
  Error e;
  unsigned b = scan_bytes(p->src, p->length, a, &e);
  if (!b)
    fail(p, e.code, e.at, e.message);
  p->tok = (Span){a, b ? b : a + 2};
  p->kind = b ? TK_BYTES : TK_BAD;
}
static OUTLINE void char_token(Parser *p, unsigned a) {
  Error e;
  unsigned char value = 0;
  unsigned b = scan_char(p->src, p->length, a, &value, &e);
  if (!b)
    fail(p, e.code, e.at, e.message);
  p->tok = (Span){a, b ? b : a + 1};
  p->kind = b ? TK_CHAR : TK_BAD;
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
/* The operator with "=" behind it that the 2026 edition has, or 0. */
static unsigned compound(const unsigned char *s, unsigned left,
                         unsigned *length) {
  static const char operators[] = "+-*/%&|^";
  if (left > 1 && s[1] == '=' && strchr(operators, s[0]) && s[0]) {
    *length = 2;
    return TK_SET + s[0];
  }
  if (left > 2 && s[2] == '=' && s[0] == s[1] && (s[0] == '<' || s[0] == '>')) {
    *length = 3;
    return TK_SET + s[0];
  }
  return 0;
}
/* Whether a line may end behind this token without ending the statement. */
static bool carries(unsigned kind) {
  switch (kind) {
  case ',': case '=': case '+': case '-': case '*': case '/': case '%':
  case '<': case '>': case '!': case '&': case '|': case '^': case '~':
  case '.': case ':': case TK_ARROW: case TK_DOTS: case TK_EQ: case TK_NE:
  case TK_LE: case TK_GE: case TK_AND: case TK_OR: case TK_SHL: case TK_SHR:
  case TK_NOT:
    return true;
  default:
    return kind >= TK_SET;
  }
}
/* What the 2026 edition has before a token: comments, and lines that end a
   statement outside of brackets. True if a line does. */
static bool line_ends(const Parser *p, unsigned *at) {
  const unsigned char *s = p->src;
  unsigned n = p->length, a = *at;
  bool ended = false;
  for (; a < n; a++) {
    if (s[a] == '#')
      while (a + 1 < n && s[a + 1] != '\n')
        a++;
    else if (s[a] == '\n')
      ended = true;
    else if (s[a] != ' ' && s[a] != '\t' && s[a] != '\r' && s[a] != '\f')
      break;
  }
  *at = a;
  /* A line that begins with a dot goes on with the one before. */
  return ended && !p->brackets && !carries(p->kind) && a < n &&
         !(s[a] == '.' && a + 1 < n && s[a + 1] != '.');
}
void advance(Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->length, a = p->tok.end;
  if (p->modern && line_ends(p, &a)) {
    p->tok = (Span){a, a};
    p->kind = TK_LINE;
    return;
  }
  while (a < n && (s[a] == ' ' || s[a] == '\n' || s[a] == '\t' ||
                   s[a] == '\r' || s[a] == '\f'))
    a++;
  p->tok = (Span){a, a};
  p->kind = 0;
  if (a == n)
    return;
  unsigned c = s[a], b = a + 1, two = 0;
  if (letter(c)) {
    if (c == 'b' && b < n && s[b] == '"') {
      byte_token(p, a);
      return;
    }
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
  } else if (c == '\'') {
    char_token(p, a);
    return;
  } else if (p->modern && c == '"') {
    text_token(p, a);
    return;
  } else if (p->modern && (two = compound(s + a, n - a, &b)) != 0) {
    b += a;
    p->kind = two;
  } else if (b < n && (two = pair(c, s[b])) != 0) {
    b++;
    p->kind = two;
  } else if (single(c)) {
    p->kind = c;
    if (p->modern && (c == '(' || c == '['))
      p->brackets++;
    else if ((c == ')' || c == ']') && p->brackets)
      p->brackets--;
  } else {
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
bool add_name(Parser *p, Span t, unsigned *id) {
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
  unsigned global;
  bool full;
  if (!intern(&p->front->names, p->src + t.start, n, &global, &full))
    return fail(p, full ? 2 : 4, t,
                full ? "symbol limit" : "allocation failed");
  p->global[p->ns] = (uint16_t)global;
  *id = p->ns;
  p->bind[p->ns] = (Bind){0};
  p->names[p->ns++] = t;
  p->index[at] = (uint16_t)p->ns;
  return true;
}
bool name(Parser *p, unsigned *id) {
  Span t = p->tok;
  if (!take(p, TK_ID))
    return fail(p, 103, t, "expected identifier");
  return add_name(p, t, id);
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
  if (p->modern) {
    const unsigned known = word(p, "Byte")   ? U8
                           : word(p, "Int")  ? I64
                           : word(p, "UInt") ? U64
                           : word(p, "Bool") ? BOOL
                                             : 0;
    if (known)
      return known;
  }
  /* A declared name is already interned, so this adds nothing for one. */
  unsigned id = interned(p, p->tok.start, p->tok.end - p->tok.start);
  return id ? p->bind[id - 1].nominal : 0;
}
static unsigned space(const unsigned char *s, unsigned n, unsigned a) {
  while (a < n && (s[a] == ' ' || s[a] == '\n' || s[a] == '\t' ||
                   s[a] == '\r' || s[a] == '\f'))
    a++;
  return a;
}
/* A type held by value. Storage and view types are spelled separately. */
/* Whether "::" is what comes after the current token. It lexes nothing, so an
   error further on is not reported ahead of one here. */
static bool path_follows(const Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->length, a = space(s, n, p->tok.end);
  return n - a > 1 && s[a] == ':' && s[a + 1] == ':';
}
bool names_whole(const Parser *p) {
  const unsigned char *s = p->src;
  unsigned n = p->length, a = space(s, n, p->tok.end);
  while (a < n && s[a] == '.') {
    a = space(s, n, a + 1);
    if (a == n || !letter(s[a]))
      return false;
    while (a < n && (letter(s[a]) || digit(s[a])))
      a++;
    a = space(s, n, a);
  }
  return a < n && (s[a] == ',' || s[a] == ')');
}
bool names_module(const Parser *p) {
  unsigned a = p->tok.end,
           id = interned(p, p->tok.start, p->tok.end - p->tok.start);
  return p->kind == TK_ID && a < p->length && p->src[a] == '.' &&
         (!id || !p->bind[id - 1].type) &&
         (id ? here(p, id - 1, 1u << ITEM_IMPORT) != NULL : false);
}
/* module::Name, if that is what stands here. Sets *found if so. */
static bool imported_type(Parser *p, unsigned char *out, bool *found) {
  *found = false;
  if (p->modern && !names_module(p))
    return true;
  unsigned known = interned(p, p->tok.start, p->tok.end - p->tok.start);
  const Item *m = known ? here(p, known - 1, 1u << ITEM_IMPORT) : NULL;
  if (!p->modern && !path_follows(p))
    return true;
  *found = true;
  if (!m)
    return fail(p, 234, p->tok, "unknown module");
  advance(p);
  Span where;
  const Item *t = qualified(p, m, 1u << ITEM_TYPE, 202, &where);
  if (t)
    *out = (unsigned char)t->index;
  return t != NULL;
}
bool type(Parser *p, unsigned char *out) {
  if (p->kind != TK_ID)
    return fail(p, 103, p->tok, "expected identifier");
  bool found;
  if (!imported_type(p, out, &found))
    return false;
  if (found)
    return true;
  *out = (unsigned char)type_here(p);
  if (!*out)
    return fail(p, 202, p->tok, "expected a type name");
  advance(p);
  return true;
}
/* A single token at the head of a source, matching advance() without a Parser.
 */
static bool head_token(const unsigned char *s, unsigned n, unsigned *pos,
                       unsigned *kind, Span *tok, Error *error) {
  unsigned a = *pos;
  while (a < n && (s[a] == ' ' || s[a] == '\n' || s[a] == '\t' ||
                   s[a] == '\r' || s[a] == '\f'))
    a++;
  *tok = (Span){a, a};
  *kind = 0;
  if (a == n) {
    *pos = a;
    return true;
  }
  unsigned c = s[a], b = a + 1, two = 0;
  if (letter(c)) {
    while (b < n && (letter(s[b]) || digit(s[b])))
      b++;
    *kind = keyword_id(s + a, b - a);
    if (b < n && s[b] == '"' && c == 'b' && b == a + 1) {
      b = scan_bytes(s, n, a, error);
      if (!b)
        return false;
      *kind = TK_BYTES;
    }
  } else if (digit(c)) {
    while (b < n && digit(s[b]))
      b++;
    if (b < n && letter(s[b])) {
      bool bad;
      b = scan_numeral(s, n, a, b, &bad);
      if (bad) {
        *tok = (Span){a, b + 1};
        *pos = b + 1;
        *error = (Error){218, *tok, "malformed integer literal", 0};
        return false;
      }
    }
    *kind = TK_NUM;
  } else if (c == '\'') {
    unsigned char value = 0;
    b = scan_char(s, n, a, &value, error);
    if (!b)
      return false;
    *kind = TK_CHAR;
  } else if (b < n && (two = pair(c, s[b])) != 0) {
    b++;
    *kind = two;
  } else if (single(c)) {
    *kind = c;
  } else {
    b = a + width(c);
    *tok = (Span){a, b};
    *pos = b;
    *error = (Error){101, *tok, "unsupported character", 0};
    return false;
  }
  *tok = (Span){a, b};
  *pos = b;
  return true;
}
/* The names after "import" at the head of a source, and whether each comes
   after "std::". "import" is a word only there, so it remains an ordinary name
   everywhere else, and so does "std" where no "::" follows. */
bool head_imports(const unsigned char *source, size_t bytes,
                  Span names[MODULES], unsigned char standard[MODULES],
                  unsigned *count,
                  Error *error) {
  *error = (Error){0};
  *count = 0;
  if (bytes > BYTES) {
    *error = (Error){1, {0, 0}, "source too large", 0};
    return false;
  }
  if (!utf8_bytes(source, (unsigned)bytes, error))
    return false;
  unsigned n = (unsigned)bytes, pos = 0;
  for (;;) {
    unsigned kind = 0;
    Span w;
    if (!head_token(source, n, &pos, &kind, &w, error))
      return false;
    if (kind != TK_ID || w.end - w.start != 6 ||
        memcmp(source + w.start, "import", 6) != 0)
      break;
    Span id;
    if (!head_token(source, n, &pos, &kind, &id, error))
      return false;
    if (kind != TK_ID) {
      *error = (Error){103, id, "expected identifier", 0};
      return false;
    }
    unsigned after = pos;
    Span path;
    Error unread;
    bool standard_ =
        id.end - id.start == 3 && !memcmp(source + id.start, "std", 3) &&
        head_token(source, n, &after, &kind, &path, &unread) && kind == TK_PATH;
    if (standard_) {
      pos = after;
      if (!head_token(source, n, &pos, &kind, &id, error))
        return false;
      if (kind != TK_ID) {
        *error = (Error){103, id, "expected identifier", 0};
        return false;
      }
    }
    if (*count == MODULES) {
      *error = (Error){2, id, "module limit", 0};
      return false;
    }
    standard[*count] = standard_ ? LIBRARY_NAME : 0;
    names[(*count)++] = id;
  }
  return true;
}
bool imports(const unsigned char *source, size_t bytes, Span names[MODULES],
             unsigned *count, Error *error) {
  return imports_as(EDITION_CLASSIC, source, bytes, names, count, error);
}
bool imports_as(Edition edition, const unsigned char *source, size_t bytes,
                Span names[MODULES], unsigned *count, Error *error) {
  unsigned char standard[MODULES];
  unsigned all;
  *count = 0;
  if (!(edition == EDITION_2026 ? edition_imports : head_imports)(
          source, bytes, names, standard, &all, error))
    return false;
  for (unsigned k = 0; k < all; k++)
    if (!standard[k])
      names[(*count)++] = names[k];
  return true;
}
