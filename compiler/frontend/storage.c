/* The initializers that make new fixed arrays and region buffers. Each makes
   its storage where the source has it and binds it to one name. */
#include "frontend/parser.h"
/* p->front->cells is the extent of every ARRAY and COPY made so far. */
static bool cells(Parser *p, uint64_t n, Span at) {
  return p->front->cells + n <= ARRAY_CELLS || fail(p, 2, at, "array element limit");
}
static bool constant(Parser *p, uint64_t value, Span at, uint32_t *out) {
  Inst i = {.op = CONSTANT, .type = U64, .at = at};
  i.value = value;
  return push(p, i, out);
}
/* [a, b, c]: the array is made first, then each element is stored in order. The
   first element names the element type. */
static bool literal(Parser *p, uint32_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  *elem = U64;
  /* bytes[1, 2]: the numbers are bytes, whatever they are written like. */
  const bool byte = p->kind == '[';
  if (byte) {
    advance(p);
    *elem = U8;
  }
  if (!cells(p, 0, at) ||
      !push(p, (Inst){.op = ARRAY, .type = OWN, .elem = U64, .at = at}, out))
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
    if (byte && p->kind == TK_NUM) {
      uint64_t value = 0;
      unsigned char suffix = 0;
      const bool fits = number_value(p, p->tok, &value, &suffix);
      if (suffix && suffix != U8)
        return fail(p, 208, p->tok, "type mismatch");
      if (!fits || value > 255)
        return fail(p, 203, p->tok, "literal outside its type");
      v = (Value){.at = p->tok};
      if (!emit(p,
                (Inst){.op = CONSTANT, .type = U8, .at = p->tok, .value = value},
                &v))
        return false;
      advance(p);
    } else if (!expression(p, &v, 0))
      return false;
    if (!n && byte) {
      if (!is(p, &v, U8))
        return fail(p, 208, v.at, "type mismatch");
      p->ir->ins[*out].elem = U8;
    } else if (!n) {
      if (declared(p->ir, settle(&p->types, v.type)))
        return fail(p, 221, v.at, "unsupported element type");
      if (!within(p, &v, PRIMITIVE))
        return fail(p, 208, v.at, "type mismatch");
      *elem = v.type;
      p->ir->ins[*out].elem = fixed(p, v.type);
    } else if (!is(p, &v, *elem))
      return fail(p, 208, v.at, "type mismatch");
    i.elem = fixed(p, *elem);
    i.arg[2] = v.reg;
    if (!push(p, i, NULL))
      return false;
    p->ir->ins[*out].value = ++n;
    p->front->cells++;
  } while (take(p, ',') && !(p->modern && p->kind == ']'));
  return need(p, ']');
}
/* b"...": the array that a literal of its bytes would make. */
static bool bytes(Parser *p, uint32_t *out, uint16_t *elem) {
  Span at = p->tok;
  *elem = U8;
  if (!push(p, (Inst){.op = ARRAY, .type = OWN, .elem = U8, .at = at}, out))
    return false;
  uint64_t n = 0;
  unsigned char value;
  for (unsigned s = at.start + 2, w; s < at.end - 1; s += w) {
    Inst i = {.op = SET, .elem = U8, .at = at, .n = 3};
    i.arg[0] = *out;
    w = literal_byte(p, s, &value);
    if (!cells(p, 1, at) || !constant(p, n, at, &i.arg[1]) ||
        !push(p,
              (Inst){
                  .op = CONSTANT, .type = U8, .at = {s, s + w}, .value = value},
              &i.arg[2]) ||
        !push(p, i, NULL))
      return false;
    p->ir->ins[*out].value = ++n;
    p->front->cells++;
  }
  advance(p);
  return true;
}
bool named_array(Parser *p, const unsigned char *text, unsigned n, Span at,
                 uint32_t *out) {
  if (!cells(p, n, at) ||
      !push(p,
            (Inst){.op = ARRAY, .type = OWN, .elem = U8, .at = at, .value = n},
            out))
    return false;
  p->front->cells += n;
  for (unsigned k = 0; k < n; k++) {
    Inst i = {.op = SET, .elem = U8, .at = at, .n = 3},
         byte = {.op = CONSTANT, .type = U8, .at = at, .value = text[k]};
    i.arg[0] = *out;
    if (!constant(p, k, at, &i.arg[1]) || !push(p, byte, &i.arg[2]) ||
        !push(p, i, NULL))
      return false;
  }
  return true;
}
bool byte_argument(Parser *p, Value *out) {
  Access a = {.at = p->tok};
  Span at = p->tok;
  if (!counted(p, at) || !bytes(p, &a.base, &a.elem))
    return false;
  a.root = a.base;
  return all_of(p, &a, at, out);
}
bool text_array(Parser *p, Span at, uint32_t *out) {
  if (!push(p, (Inst){.op = ARRAY, .type = OWN, .elem = U8, .at = at}, out))
    return false;
  uint64_t n = 0;
  for (unsigned s = at.start + 1; s < at.end - 1;) {
    unsigned char spelled[4];
    const unsigned from = s, w = text_byte(p, &s, spelled);
    for (unsigned k = 0; k < w; k++) {
      Inst i = {.op = SET, .elem = U8, .at = at, .n = 3},
           byte = {.op = CONSTANT, .type = U8, .at = {from, s}};
      byte.value = spelled[k];
      i.arg[0] = *out;
      if (!cells(p, 1, at) || !constant(p, n, at, &i.arg[1]) ||
          !push(p, byte, &i.arg[2]) || !push(p, i, NULL))
        return false;
      p->ir->ins[*out].value = ++n;
      p->front->cells++;
    }
  }
  return true;
}
bool starts_bytes(const Parser *p) {
  return p->modern && p->kind == TK_ID && word(p, "bytes") &&
         p->tok.end < p->length && p->src[p->tok.end] == '[';
}
bool literal_alone(Parser *p) {
  if (!p->modern)
    return true;
  const Spot at = here_now(p);
  if (starts_bytes(p))
    advance(p);
  const bool list = p->kind == '[';
  const unsigned outside = p->brackets;
  advance(p);
  while (list && p->brackets >= outside && p->kind && p->kind != TK_BAD)
    advance(p);
  if (list)
    advance(p);
  const bool all = p->kind == TK_LINE || closes(p) || p->err->code;
  back_to(p, at);
  return all;
}
bool literal_value(Parser *p, Value *out) {
  Access a = {.at = p->tok};
  Span at = p->tok;
  const bool text = p->kind == TK_TEXT;
  if (text) {
    a.elem = U8;
    if (!text_array(p, at, &a.base))
      return false;
    advance(p);
  } else if (!(p->kind == TK_BYTES ? bytes(p, &a.base, &a.elem)
                                   : literal(p, &a.base, &a.elem)))
    return false;
  a.root = a.base;
  a.lend = !text;
  if (!all_of(p, &a, at, out))
    return false;
  out->text = text;
  return true;
}
/* The optional `T,` of array(T, n) and alloc(T, n). A name that spells a type
   is an element type only when a comma follows, so alloc(n) keeps its meaning.
 */
bool element_type(Parser *p, uint16_t *out) {
  unsigned t = type_here(p);
  *out = U64;
  if (!t)
    return true;
  Span at = p->tok;
  unsigned kind = p->kind;
  advance(p);
  if (p->kind != ',') {
    p->tok = at;
    p->kind = kind;
    return true;
  }
  advance(p);
  if (!is_primitive(t))
    return fail(p, 221, at, "unsupported element type");
  *out = (uint16_t)t;
  return true;
}
static bool zeroed(Parser *p, uint32_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  if (!need(p, '(') || !element_type(p, elem))
    return false;
  Span size = p->tok;
  if (p->kind != TK_NUM)
    return fail(p, 104, size, "expected expression");
  uint64_t n = 0;
  unsigned char suffix = 0;
  bool fits = number_value(p, size, &n, &suffix);
  advance(p);
  if (suffix && suffix != U64)
    return fail(p, 208, size, "type mismatch");
  if (!fits || n > ARRAY_CELLS)
    return fail(p, 2, size, "array element limit");
  Inst i = {.op = ARRAY, .type = OWN, .elem = (unsigned char)*elem, .at = at};
  i.value = n;
  if (!need(p, ')') || !cells(p, n, size) || !push(p, i, out))
    return false;
  p->front->cells += n;
  return true;
}
static bool copied(Parser *p, uint32_t *out, uint16_t *elem) {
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
  uint64_t extent = s->value; /* s does not outlive the push */
  *elem = b.elem;
  Inst i = {
      .op = COPY, .type = OWN, .elem = fixed(p, b.elem), .at = at, .n = 1};
  i.arg[0] = b.index;
  if (!need(p, ')') || !cells(p, extent, where) || !push(p, i, out))
    return false;
  p->front->cells += extent;
  return true;
}
static bool allocation(Parser *p, uint32_t *out, uint16_t *elem) {
  Span at = p->tok;
  advance(p);
  if (!p->nopen)
    return fail(p, 217, at, "allocation outside a region");
  if (!need(p, '(') || !element_type(p, elem))
    return false;
  Value v;
  if (!expression(p, &v, 0))
    return false;
  if (!is(p, &v, U64))
    return fail(p, 208, v.at, "type mismatch");
  Inst i = {
      .op = ALLOC, .type = OWN, .elem = (unsigned char)*elem, .at = at, .n = 1};
  i.target = p->open[p->nopen - 1];
  i.arg[0] = v.reg;
  return need(p, ')') && push(p, i, out);
}
/* Binds new owning storage. The binding is the only name it ever has. */
bool new_storage(Parser *p, unsigned id, bool mut, unsigned char declared_) {
  Bind b = {.type = OWN, .mut = mut};
  if (declared_)
    return fail(p, 208, p->tok, "type mismatch");
  if (!counted(p, p->tok))
    return false;
  if (p->kind == TK_TEXT) {
    /* The bytes of Text never change, so its name is one for good. */
    b.elem = U8;
    b.text = true;
    b.mut = false;
    if (!text_array(p, p->tok, &b.index))
      return false;
    advance(p);
    declare(p, id, b);
    return true;
  }
  bool ok = p->kind == TK_ALLOC   ? allocation(p, &b.index, &b.elem)
            : p->kind == TK_ARRAY ? zeroed(p, &b.index, &b.elem)
            : p->kind == TK_COPY  ? copied(p, &b.index, &b.elem)
            : p->kind == TK_BYTES ? bytes(p, &b.index, &b.elem)
                                  : literal(p, &b.index, &b.elem);
  if (ok)
    declare(p, id, b);
  return ok;
}
