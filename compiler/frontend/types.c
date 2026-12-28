/* Types as the source writes them: annotations, and the declarations of structs
   and enums, each checked and laid out where it is read. */
#include "frontend/parser.h"
/* A value type annotation is never followed by a bracket. */
bool annotation(Parser *p, unsigned char *out) {
  return type(p, out) &&
         (p->kind != '[' || fail(p, 202, p->tok, "expected a type name"));
}
/* The word `own` before a type. It is an ordinary name anywhere else, also
   where a declared type has it. */
bool own_word(Parser *p) {
  if (p->kind != TK_ID || !word(p, "own"))
    return false;
  Span at = p->tok;
  advance(p);
  if (p->kind == TK_ID)
    return true;
  p->tok = at;
  p->kind = TK_ID;
  return false;
}
/* T[] after `mut` or `own`. */
bool elements(Parser *p, unsigned char *elem) {
  Span where = p->tok;
  if (!type(p, elem) || !need(p, '[') || !need(p, ']'))
    return false;
  return is_primitive(*elem) || fail(p, 221, where, "unsupported element type");
}
static bool same_text(const Parser *p, Span a, Span b) {
  return a.end - a.start == b.end - b.start &&
         !memcmp(p->src + a.start, p->src + b.start, a.end - a.start);
}
/* name: type, ... } of a struct. */
static bool fields(Parser *p, Type *t, bool shared) {
  IR *r = p->ir;
  t->first = (uint16_t)r->nfields;
  const unsigned closer = p->modern ? TK_END : '}';
  while (p->kind != closer) {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    for (unsigned j = t->first; j < r->nfields; j++)
      if (r->field_name[j] == p->global[id])
        return fail(p, 207, where, "duplicate field");
    if (!need(p, ':'))
      return false;
    if (p->kind == TK_ID && same_text(p, p->tok, t->name))
      return fail(p, 221, p->tok, "recursive type");
    unsigned char ft;
    const unsigned words = p->modern ? byte_type(p) : 0;
    if (words) {
      /* A struct cannot hold a loan, so its bytes are its own. */
      ft = BUFFER + U8;
      advance(p);
    } else if (own_word(p)) {
      if (!elements(p, &ft))
        return false;
      ft = (unsigned char)(BUFFER + ft);
    } else {
      Span written_ = p->tok;
      if (!type(p, &ft))
        return false;
      if (shared && hidden(p->front, ft, p->module))
        return fail(p, 233, written_, "private type in a public struct");
    }
    if (p->kind == '[')
      return fail(p, 221, p->tok, "unsupported field type");
    if (t->count == MEMBERS || r->nfields == FIELDS)
      return fail(p, 2, where, "field limit");
    const uint64_t bit = UINT64_C(1) << (r->nfields % 64);
    uint64_t *text = &p->front->text_field[r->nfields / 64];
    *text = words == 1 ? *text | bit : *text & ~bit;
    r->field_type[r->nfields] = ft;
    r->field_name[r->nfields++] = p->global[id];
    t->count++;
    if (!take(p, ',') && !(p->modern && take(p, TK_LINE)))
      break;
  }
  return need(p, closer);
}
/* Variant = discriminant, ... } of an enum. */
static bool variants(Parser *p, Type *t) {
  IR *r = p->ir;
  t->first = (uint16_t)r->nvariants;
  const unsigned closer = p->modern ? TK_END : '}';
  while (p->kind != closer) {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    for (unsigned j = t->first; j < r->nvariants; j++)
      if (r->variant_name[j] == p->global[id])
        return fail(p, 207, where, "duplicate variant");
    Span digits = p->tok;
    uint64_t value = 0;
    unsigned char suffix = 0;
    bool fits = true;
    if (p->modern && p->kind != '=') {
      /* One more than the variant before. */
      digits = where;
      value = t->count ? r->variant_value[r->nvariants - 1] + 1 : 0;
      fits = !t->count || value;
    } else {
      if (!need(p, '='))
        return false;
      digits = p->tok;
      if (p->kind != TK_NUM)
        return fail(p, 104, digits, "expected expression");
      fits = number_value(p, digits, &value, &suffix);
      advance(p);
    }
    if (suffix && suffix != t->backing)
      return fail(p, 208, digits, "type mismatch");
    if (!fits || value > type_mask(t->backing))
      return fail(p, 203, digits, "literal outside its type");
    for (unsigned j = t->first; j < r->nvariants; j++)
      if (r->variant_value[j] == value)
        return fail(p, 222, digits, "duplicate discriminant");
    if (r->nvariants == VARIANTS)
      return fail(p, 2, where, "variant limit");
    r->variant_name[r->nvariants] = p->global[id];
    r->variant_value[r->nvariants++] = value;
    t->count++;
    if (!take(p, ',') && !(p->modern && take(p, TK_LINE)))
      break;
  }
  return need(p, closer);
}
/* struct Name { ... } or enum Name: backing { ... } */
bool declaration(Parser *p, bool shared) {
  IR *r = p->ir;
  bool record = word(p, "struct");
  advance(p);
  Span where = p->tok;
  unsigned spelled = type_here(p), id;
  if (!name(p, &id))
    return false;
  if (spelled || p->bind[id].nominal ||
      here(p, id,
           1u << ITEM_FUNCTION | 1u << ITEM_GENERIC | 1u << ITEM_IMPORT))
    return fail(p, 207, where, "duplicate type name");
  if (r->nt == TYPES)
    return fail(p, 2, where, "type limit");
  unsigned k = r->nt;
  Type *t = &r->types[k];
  *t = (Type){.name = where,
             .symbol = p->global[id],
             .kind = record ? STRUCT : ENUM,
             .module = (uint16_t)p->module};
  t->backing = record ? 0 : U8;
  if (!record && (!p->modern || p->kind == ':')) {
    if (!need(p, ':'))
      return false;
    Span at = p->tok;
    if (!type(p, &t->backing))
      return false;
    if (!is_integer(t->backing) || is_signed(t->backing))
      return fail(p, 221, at, "enum backing type must be unsigned");
  }
  if (!need(p, p->modern ? TK_LINE : '{') ||
      !(record ? fields(p, t, shared) : variants(p, t)))
    return false;
  if (!t->count)
    return fail(p, 221, where, "empty type");
  r->nt = k + 1;
  switch (layout_type(r, k, &p->layout)) {
  case LAYOUT_OK:
    break;
  case LAYOUT_SIZE:
    return fail(p, 2, where, "aggregate size limit");
  case LAYOUT_DEPTH:
    return fail(p, 2, where, "type nesting limit");
  default:
    return fail(p, 221, where, "unsupported field type");
  }
  p->owning |= p->layout.type[k].buffers != 0;
  p->bind[id].nominal = (unsigned char)(TYPE_FIRST + k);
  return declare_item(p,
                      (Item){.at = where,
                             .index = TYPE_FIRST + k,
                             .kind = ITEM_TYPE,
                             .shared = shared},
                      id);
}
