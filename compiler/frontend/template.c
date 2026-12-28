/* Text literals and what stands in their braces. Text that has to be made is
   made once: the values are computed in the order written, then its length,
   then one owned buffer of just that length, and then its bytes. */
#include "frontend/parser.h"
enum { PIECES = 64, HOLES_DEEP = 4 };
static int digit(unsigned c) {
  return c >= '0' && c <= '9'   ? (int)(c - '0')
         : c >= 'a' && c <= 'f' ? (int)(c - 'a' + 10)
         : c >= 'A' && c <= 'F' ? (int)(c - 'A' + 10)
                                : -1;
}
/* The scalar that the escape at s[i], a backslash, stands for, and where it
   ends. False if it is none. */
static bool escape(const unsigned char *s, unsigned n, unsigned i,
                   unsigned *next, uint32_t *value) {
  static const char from[] = "nrt0\\\"{}", to[] = "\n\r\t\0\\\"{}";
  *next = i + 1;
  if (*next >= n)
    return false;
  const unsigned c = s[(*next)++];
  for (unsigned k = 0; k < sizeof from - 1; k++)
    if (c == (unsigned char)from[k]) {
      *value = (unsigned char)to[k];
      return true;
    }
  *value = 0;
  if (c == 'x') {
    for (unsigned k = 0; k < 2; k++, (*next)++) {
      if (*next >= n || digit(s[*next]) < 0)
        return false;
      *value = *value * 16 + (uint32_t)digit(s[*next]);
    }
    return *value < 128; /* more would be no UTF-8 */
  }
  if (c != 'u' || *next >= n || s[(*next)++] != '{')
    return false;
  unsigned digits = 0;
  for (; *next < n && digit(s[*next]) >= 0 && digits < 6; digits++)
    *value = *value * 16 + (uint32_t)digit(s[(*next)++]);
  if (!digits || *next >= n || s[*next] != '}')
    return false;
  ++*next;
  return *value < 0x110000 && (*value < 0xd800 || *value > 0xdfff);
}
/* The end of the literal at s[a], or 0 with a diagnostic. */
static unsigned literal_end(const unsigned char *s, unsigned n, unsigned a,
                            unsigned deep, Error *e) {
  unsigned open = 0;
  for (unsigned i = a + 1; i < n && s[i] != '\n' && s[i] != '\r'; i++) {
    if (open) { /* the text of an expression */
      open += s[i] == '{';
      open -= s[i] == '}';
      if (s[i] == '"') {
        if (deep == HOLES_DEEP) {
          *e = (Error){2, {i, i + 1}, "nesting limit", 0};
          return 0;
        }
        i = literal_end(s, n, i, deep + 1, e);
        if (!i)
          return 0;
        i--;
      }
    } else if (s[i] == '"')
      return i + 1;
    else if (s[i] == '{')
      open = 1;
    else if (s[i] == '\\') {
      unsigned next;
      uint32_t value;
      if (!escape(s, n, i, &next, &value)) {
        if (next > i + 1 && (s[next - 1] == '\n' || s[next - 1] == '\r'))
          next--;
        *e = (Error){239, {i, next}, "malformed escape in text", 0};
        return 0;
      }
      i = next - 1;
    } else if (s[i] < ' ' || s[i] == 127) {
      *e = (Error){101, {i, i + 1}, "unsupported character", 0};
      return 0;
    }
  }
  *e = (Error){239, {a, a + 1}, "text is not closed", 0};
  return 0;
}
void text_token(Parser *p, unsigned a) {
  Error e;
  const unsigned b = literal_end(p->src, p->length, a, 0, &e);
  if (!b)
    fail(p, e.code, e.at, e.message);
  p->tok = (Span){a, b ? b : a + 1};
  p->kind = b ? TK_TEXT : TK_BAD;
}
unsigned text_byte(const Parser *p, unsigned *at, unsigned char out[4]) {
  if (p->src[*at] != '\\') {
    out[0] = p->src[(*at)++];
    return 1;
  }
  uint32_t v = 0;
  escape(p->src, p->length, *at, at, &v);
  if (v < 0x80) {
    out[0] = (unsigned char)v;
    return 1;
  }
  const unsigned n = v < 0x800 ? 2 : v < 0x10000 ? 3 : 4;
  for (unsigned k = n; k-- > 1; v >>= 6)
    out[k] = (unsigned char)(0x80 | (v & 63));
  out[0] = (unsigned char)((0xf00u >> n) | v);
  return n;
}
/* Where the next brace opens in a literal, or its closing quote. */
static unsigned next_hole(const Parser *p, unsigned i, unsigned end) {
  while (i < end - 1 && p->src[i] != '{') {
    unsigned char unused[4];
    text_byte(p, &i, unused);
  }
  return i;
}
bool has_holes(const Parser *p, Span at) {
  return next_hole(p, at.start + 1, at.end) < at.end - 1;
}
/* What text is made of. */
typedef struct {
  enum { FIXED, SPELLED, COUNT, WHOLE, TRUTH, WORDS } kind;
  bool json;         /* its characters are escaped as in a string of JSON */
  const char *fixed; /* FIXED */
  Span at;           /* SPELLED: a part of a literal */
  Value v;
} Piece;
typedef struct {
  unsigned n;
  Piece piece[PIECES];
} Pieces;
static Piece *more(Parser *p, Pieces *t, Span at) {
  if (t->n == PIECES) {
    fail(p, 2, at, "too many parts of text");
    return NULL;
  }
  t->piece[t->n] = (Piece){.kind = FIXED, .at = at};
  return &t->piece[t->n++];
}
static bool fixed_piece(Parser *p, Pieces *t, const char *text, Span at) {
  Piece *k = more(p, t, at);
  if (k)
    k->fixed = text;
  return k;
}
/* The way a value is written. Text is lent until the buffer is filled. */
static bool classify(Parser *p, Pieces *t, Value *v, bool json) {
  uint16_t type_ = settle(&p->types, v->type);
  if (type_ >= OPEN)
    type_ = preferred(&p->types, type_);
  if (!type_)
    return fail(p, 224, v->at, "type cannot be inferred");
  if (type_ == VIEW || type_ == OWN || type_ == HEAP) {
    if (!v->text)
      return fail(p, 242, v->at, "expected Text");
    if (!lend(p, v) || (json && !fixed_piece(p, t, "\"", v->at)))
      return false;
    hold(p, v);
    Piece *k = more(p, t, v->at);
    if (!k)
      return false;
    k->kind = WORDS;
    k->json = json;
    k->v = *v;
    return !json || fixed_piece(p, t, "\"", v->at);
  }
  if (type_ != BOOL && !is_integer(type_))
    return fail(p, 243, v->at, "value has no text");
  const unsigned wide = is_signed(type_) ? I64 : U64;
  Value whole_ = *v;
  if (type_ != BOOL && type_ != wide &&
      !convert(p, (unsigned char)wide, v->at, v, &whole_))
    return false;
  whole_.at = v->at;
  Piece *k = more(p, t, v->at);
  if (!k)
    return false;
  k->kind = type_ == BOOL ? TRUTH : wide == I64 ? WHOLE : COUNT;
  k->v = whole_;
  return true;
}
/* The parts of a literal, whose braces are read as expressions. */
static bool parts(Parser *p, Pieces *t, Span at, bool json, unsigned depth) {
  for (unsigned i = at.start + 1; i < at.end - 1;) {
    const unsigned hole = next_hole(p, i, at.end);
    if (hole > i) {
      Piece *k = more(p, t, (Span){i, hole});
      if (!k)
        return false;
      k->kind = SPELLED;
      k->json = json;
    }
    if (hole == at.end - 1)
      return true;
    const Spot outside = here_now(p);
    p->tok = (Span){hole, hole + 1};
    p->kind = '(';
    p->brackets = 1;
    advance(p);
    Value v;
    p->lends = true;
    if (!expression(p, &v, depth + 1))
      return false;
    if (p->kind != '}')
      return fail(p, 102, p->tok, "unexpected token");
    i = p->tok.end;
    back_to(p, outside);
    if (json && v.text) {
      /* It is inside of a string already. */
      const unsigned first = t->n;
      if (!classify(p, t, &v, false))
        return false;
      t->piece[first].json = true;
    } else if (!classify(p, t, &v, false))
      return false;
  }
  return true;
}
/* The fixed bytes are counted, and later written eight at a time. */
typedef struct {
  Parser *p;
  bool writes;
  uint64_t count;
  Span at;
  uint32_t buffer;
  Value place;
  uint64_t word;
  unsigned held;
} Writer;
static bool number(Parser *p, uint64_t n, Span at, Value *out) {
  *out = (Value){.type = U64, .at = at};
  return push(p, (Inst){.op = CONSTANT, .type = U64, .at = at, .value = n},
              &out->reg);
}
static bool written_by(Writer *w, const char *name_, Value *more_, unsigned n) {
  Access a = {.base = w->buffer,
              .elem = U8,
              .root = w->buffer,
              .lend = true,
              .at = w->at};
  Value args[ARGS] = {0};
  if (!all_of(w->p, &a, w->at, &args[0]))
    return false;
  args[1] = w->place;
  for (unsigned k = 0; k < n; k++)
    args[2 + k] = more_[k];
  return library_call(w->p, USE_CORE, name_, args, 2 + n, w->at, &w->place);
}
static bool flush(Writer *w) {
  Value v[2];
  if (!w->held)
    return true;
  if (!number(w->p, w->word, w->at, &v[0]) ||
      !number(w->p, w->held, w->at, &v[1]) || !written_by(w, "put_word", v, 2))
    return false;
  w->word = w->held = 0;
  return true;
}
static bool byte(Writer *w, unsigned char c) {
  w->count++;
  if (!w->writes)
    return true;
  w->word |= (uint64_t)c << (8 * w->held);
  return ++w->held < 8 || flush(w);
}
static bool character(Writer *w, unsigned char c, bool json) {
  static const char hex[] = "0123456789abcdef";
  if (!json || (c >= ' ' && c != '"' && c != '\\'))
    return byte(w, c);
  const unsigned char short_ = c == '"' || c == '\\' ? c
                               : c == '\n'           ? 'n'
                               : c == '\r'           ? 'r'
                               : c == '\t'           ? 't'
                                                     : 0;
  if (short_)
    return byte(w, '\\') && byte(w, short_);
  return byte(w, '\\') && byte(w, 'u') && byte(w, '0') && byte(w, '0') &&
         byte(w, (unsigned char)hex[c >> 4]) &&
         byte(w, (unsigned char)hex[c & 15]);
}
static bool fixed_bytes(Writer *w, const Piece *k) {
  if (k->kind == FIXED) {
    for (const char *s = k->fixed; *s; s++)
      if (!byte(w, (unsigned char)*s))
        return false;
    return true;
  }
  for (unsigned i = k->at.start; i < k->at.end;) {
    unsigned char spelled[4];
    const unsigned n = text_byte(w->p, &i, spelled);
    for (unsigned c = 0; c < n; c++)
      if (!character(w, spelled[c], k->json))
        return false;
  }
  return true;
}
static bool build(Parser *p, Pieces *t, Span at, Value *out) {
  static const char *const width[] = {[COUNT] = "width_u64",
                                      [WHOLE] = "width_i64",
                                      [TRUTH] = "width_bool",
                                      [WORDS] = "width_text"};
  static const char *const put[] = {[COUNT] = "put_u64",
                                    [WHOLE] = "put_i64",
                                    [TRUTH] = "put_bool",
                                    [WORDS] = "put_text"};
  Writer w = {.p = p, .at = at};
  Value total;
  for (unsigned k = 0; k < t->n; k++)
    if (t->piece[k].kind <= SPELLED && !fixed_bytes(&w, &t->piece[k]))
      return false;
  if (!number(p, w.count, at, &total))
    return false;
  for (unsigned k = 0; k < t->n; k++) {
    Piece *x = &t->piece[k];
    Value n;
    if (x->kind > SPELLED &&
        (!library_call(p, USE_CORE, x->json ? "width_json" : width[x->kind],
                       &x->v, 1, at, &n) ||
         !combine(p, ADD, at, &total, &n)))
      return false;
  }
  Inst make = {.op = NEW, .at = at, .n = 1};
  make.arg[0] = total.reg;
  out->at = at;
  if (!new_owner(p, make, HEAP, U8, out) || !number(p, 0, at, &w.place))
    return false;
  w.writes = true;
  w.buffer = out->reg;
  for (unsigned k = 0; k < t->n; k++) {
    Piece *x = &t->piece[k];
    if (x->kind <= SPELLED ? !fixed_bytes(&w, x)
                           : !flush(&w) || !written_by(&w, x->json ? "put_json"
                                                                   : put[x->kind],
                                                       &x->v, 1))
      return false;
  }
  if (!flush(&w))
    return false;
  out->text = true;
  return true;
}
bool text_value(Parser *p, Value *out, unsigned depth) {
  Pieces t = {.n = 0};
  const Span at = p->tok;
  const unsigned outer = p->nheld, temps = p->ntemps;
  if (!counted(p, at) || !parts(p, &t, at, false, depth) ||
      !build(p, &t, at, out))
    return false;
  advance(p);
  p->nheld = outer;
  return drop_temps(p, temps, at);
}
bool text_alone(Parser *p) {
  if (p->kind != TK_TEXT)
    return false;
  const Spot at = here_now(p);
  advance(p);
  const bool all =
      p->kind == ')' || p->kind == ',' || p->kind == TK_LINE || closes(p);
  back_to(p, at);
  return all;
}
bool set_again(const Parser *p, unsigned id) {
  const Span n = p->names[id];
  const unsigned width = n.end - n.start;
  for (unsigned a = p->tok.end; a < p->length; a++) {
    if (p->src[a] != '\n')
      continue;
    a++;
    if (a + 4 <= p->length && !memcmp(p->src + a, "def ", 4))
      return false;
    while (a < p->length && (p->src[a] == ' ' || p->src[a] == '\t'))
      a++;
    if (a + width < p->length && !memcmp(p->src + a, p->src + n.start, width)) {
      unsigned b = a + width;
      while (b < p->length && p->src[b] == ' ')
        b++;
      if (b + 1 < p->length && p->src[b] == '=' && p->src[b + 1] != '=')
        return true;
    }
    a--;
  }
  return false;
}
bool printed(Parser *p, Span at, bool failure, Value *out, unsigned depth) {
  Pieces t = {.n = 0};
  Value text;
  const unsigned outer = p->nheld, temps = p->ntemps;
  advance(p);
  if (text_alone(p)) {
    if (!parts(p, &t, p->tok, false, depth))
      return false;
    advance(p);
  } else if (p->kind != ')') {
    p->lends = true;
    if (!expression(p, &text, depth + 1) || !classify(p, &t, &text, false))
      return false;
  }
  if (!need(p, ')') || !fixed_piece(p, &t, "\n", at) ||
      !build(p, &t, at, &text) || !lend(p, &text))
    return false;
  p->nheld = outer;
  return library_call(p, USE_CONSOLE, failure ? "err" : "out", &text, 1, at,
                      out) &&
         drop_temps(p, temps, at);
}
bool json_object(Parser *p, Span at, Value *out, unsigned depth) {
  Pieces t = {.n = 0};
  const unsigned outer = p->nheld, temps = p->ntemps;
  const char *lead = "{\"";
  while (p->kind == TK_ID) {
    const Span name_ = p->tok;
    if (!fixed_piece(p, &t, lead, at))
      return false;
    Piece *k = more(p, &t, name_);
    if (!k)
      return false;
    k->kind = SPELLED;
    lead = ",\"";
    advance(p);
    if (!need(p, ':') || !fixed_piece(p, &t, "\":", at))
      return false;
    if (text_alone(p)) {
      if (!fixed_piece(p, &t, "\"", at) || !parts(p, &t, p->tok, true, depth) ||
          !fixed_piece(p, &t, "\"", at))
        return false;
      advance(p);
    } else {
      Value v;
      p->lends = true;
      if (!expression(p, &v, depth + 1) || !classify(p, &t, &v, true))
        return false;
    }
    if (!take(p, ','))
      break;
  }
  if (!need(p, ')') || !fixed_piece(p, &t, t.n ? "}" : "{}", at) ||
      !build(p, &t, at, out))
    return false;
  p->nheld = outer;
  return drop_temps(p, temps, at);
}
