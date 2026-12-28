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
static bool add_synth_field(Parser *p, Type *t, const char *fname,
                            unsigned char ft, bool is_text, Span at) {
  IR *r = p->ir;
  unsigned gid;
  if (!known_name(p, fname, &gid))
    return false;
  if (t->count == MEMBERS || r->nfields == FIELDS)
    return fail(p, 2, at, "field limit");
  const uint64_t bit = UINT64_C(1) << (r->nfields % 64);
  uint64_t *text = &p->front->text_field[r->nfields / 64];
  *text = is_text ? *text | bit : *text & ~bit;
  p->front->field_kind[r->nfields] = is_text ? 1 : 0;
  p->front->field_inner[r->nfields] = 0;
  p->front->field_bound[r->nfields] = 0;
  r->field_type[r->nfields] = ft;
  r->field_name[r->nfields++] = (uint16_t)gid;
  t->count++;
  return true;
}
unsigned ensure_opt_type(Parser *p, unsigned char inner, Span at) {
  IR *r = p->ir;
  Frontend *f = p->front;
  for (unsigned k = 0; k < r->nt; k++)
    if (f->type_meta[k] == 1 && f->type_inner[k] == inner)
      return TYPE_FIRST + k;
  if (r->nt == TYPES) {
    fail(p, 2, at, "type limit");
    return 0;
  }
  const unsigned k = r->nt;
  unsigned gid;
  char sname[32];
  snprintf(sname, sizeof sname, "__opt_%u", (unsigned)inner);
  if (!known_name(p, sname, &gid))
    return 0;
  Type *t = &r->types[k];
  *t = (Type){.name = at,
             .symbol = (uint16_t)gid,
             .kind = STRUCT,
             .first = (uint16_t)r->nfields,
             .module = (uint16_t)p->module};
  if (!add_synth_field(p, t, "present", BOOL, false, at) ||
      !add_synth_field(p, t, "is_null", BOOL, false, at) ||
      !add_synth_field(p, t, "missing", BOOL, false, at) ||
      !add_synth_field(p, t, "value", inner, inner == BUFFER + U8, at))
    return 0;
  r->nt = k + 1;
  f->type_meta[k] = 1;
  f->type_inner[k] = inner;
  f->type_bound[k] = 0;
  if (layout_type(r, k, &p->layout) != LAYOUT_OK) {
    fail(p, 221, at, "unsupported optional type");
    return 0;
  }
  p->owning |= p->layout.type[k].buffers != 0;
  return TYPE_FIRST + k;
}
unsigned ensure_list_type(Parser *p, unsigned char inner, unsigned bound,
                          Span at) {
  IR *r = p->ir;
  Frontend *f = p->front;
  for (unsigned k = 0; k < r->nt; k++)
    if (f->type_meta[k] == 2 && f->type_inner[k] == inner &&
        f->type_bound[k] == bound)
      return TYPE_FIRST + k;
  if (r->nt == TYPES) {
    fail(p, 2, at, "type limit");
    return 0;
  }
  const unsigned k = r->nt;
  unsigned gid;
  char sname[32];
  snprintf(sname, sizeof sname, "__list_%u_%u", (unsigned)inner, bound);
  if (!known_name(p, sname, &gid))
    return 0;
  Type *t = &r->types[k];
  *t = (Type){.name = at,
             .symbol = (uint16_t)gid,
             .kind = STRUCT,
             .first = (uint16_t)r->nfields,
             .module = (uint16_t)p->module};
  if (!add_synth_field(p, t, "len", U64, false, at) ||
      !add_synth_field(p, t, "data", BUFFER + U8, false, at))
    return 0;
  r->nt = k + 1;
  f->type_meta[k] = 2;
  f->type_inner[k] = inner;
  f->type_bound[k] = (uint16_t)bound;
  if (layout_type(r, k, &p->layout) != LAYOUT_OK) {
    fail(p, 221, at, "unsupported list type");
    return 0;
  }
  p->owning |= p->layout.type[k].buffers != 0;
  return TYPE_FIRST + k;
}
typedef struct {
  Span where, written;
  uint16_t global;
  unsigned char ft;
  uint8_t fkind;
  uint16_t finner, fbound;
  bool opt_wrap, list_wrap;
} FieldSpec;
/* name: type, ... } of a struct. Field specs are parsed first so synthesized
   Opt<T> and List<T> structs precede this struct and its fields remain
   contiguous in the IR field table. */
static bool fields(Parser *p, Type *t, bool shared, FieldSpec specs[MEMBERS],
                   unsigned *nspecs) {
  IR *r = p->ir;
  *nspecs = 0;
  const unsigned closer = p->modern ? TK_END : '}';
  while (p->kind != closer) {
    Span where = p->tok;
    unsigned id;
    if (!name(p, &id))
      return false;
    for (unsigned j = 0; j < *nspecs; j++)
      if (specs[j].global == p->global[id])
        return fail(p, 207, where, "duplicate field");
    if (!need(p, ':'))
      return false;
    if (p->kind == TK_ID && same_text(p, p->tok, t->name))
      return fail(p, 221, p->tok, "recursive type");
    FieldSpec sp = {.where = where, .global = p->global[id]};
    const unsigned words = p->modern ? byte_type(p) : 0;
    if (p->modern && p->kind == TK_ID && word(p, "List")) {
      Span lat = p->tok;
      advance(p);
      if (!need(p, '['))
        return false;
      unsigned char elem = 0;
      const unsigned ewords = byte_type(p);
      if (ewords == 1) {
        elem = BUFFER + U8;
        advance(p);
      } else if (ewords == 2) {
        return fail(p, 221, p->tok, "unsupported list element type");
      } else if (!type(p, &elem)) {
        return false;
      }
      if (!is_integer(elem) && elem != BOOL && elem != BUFFER + U8 &&
          !is_struct(r, elem))
        return fail(p, 221, lat, "unsupported list element type");
      unsigned bound = 64;
      if (take(p, ',')) {
        uint64_t bv = 0;
        unsigned char suf = 0;
        if (p->kind != TK_NUM || !number_value(p, p->tok, &bv, &suf) || suf ||
            bv == 0 || bv > 256)
          return fail(p, 221, p->tok, "list bound must be 1..256");
        bound = (unsigned)bv;
        advance(p);
      }
      if (!need(p, ']'))
        return false;
      sp.written = lat;
      sp.fkind = 4;
      sp.finner = elem;
      sp.fbound = (uint16_t)bound;
      sp.list_wrap = true;
    } else if (words) {
      /* A struct cannot hold a loan, so its bytes are its own. */
      sp.ft = BUFFER + U8;
      sp.fkind = (uint8_t)words;
      sp.written = where;
      advance(p);
      if (words == 1 && take(p, '?')) {
        sp.fkind = 3;
        sp.finner = BUFFER + U8;
        sp.opt_wrap = true;
      }
    } else if (own_word(p)) {
      if (!elements(p, &sp.ft))
        return false;
      sp.ft = (unsigned char)(BUFFER + sp.ft);
    } else {
      sp.written = p->tok;
      if (!type(p, &sp.ft))
        return false;
      if (shared && hidden(p->front, sp.ft, p->module))
        return fail(p, 233, sp.written, "private type in a public struct");
      if (p->modern && take(p, '?')) {
        sp.fkind = 3;
        sp.finner = sp.ft;
        sp.opt_wrap = true;
      }
    }
    if (p->kind == '[')
      return fail(p, 221, p->tok, "unsupported field type");
    if (*nspecs == MEMBERS)
      return fail(p, 2, where, "field limit");
    specs[(*nspecs)++] = sp;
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
  Type decl = {.name = where,
               .symbol = p->global[id],
               .kind = record ? STRUCT : ENUM,
               .module = (uint16_t)p->module,
               .backing = record ? 0 : U8};
  if (!record && (!p->modern || p->kind == ':')) {
    if (!need(p, ':'))
      return false;
    Span at = p->tok;
    if (!type(p, &decl.backing))
      return false;
    if (!is_integer(decl.backing) || is_signed(decl.backing))
      return fail(p, 221, at, "enum backing type must be unsigned");
  }
  if (!need(p, p->modern ? TK_LINE : '{'))
    return false;
  FieldSpec specs[MEMBERS];
  unsigned nspecs = 0;
  if (record) {
    if (!fields(p, &decl, shared, specs, &nspecs))
      return false;
    for (unsigned j = 0; j < nspecs; j++) {
      if (specs[j].list_wrap) {
        const unsigned lt = ensure_list_type(p, (unsigned char)specs[j].finner,
                                             specs[j].fbound, specs[j].written);
        if (!lt)
          return false;
        specs[j].ft = (unsigned char)lt;
      } else if (specs[j].opt_wrap) {
        const unsigned ot =
            ensure_opt_type(p, (unsigned char)specs[j].finner, specs[j].written);
        if (!ot)
          return false;
        specs[j].ft = (unsigned char)ot;
      }
    }
  } else {
    if (!variants(p, &decl))
      return false;
  }
  if (record ? !nspecs : !decl.count)
    return fail(p, 221, where, "empty type");
  if (r->nt == TYPES)
    return fail(p, 2, where, "type limit");
  unsigned k = r->nt;
  if (record) {
    if (r->nfields + nspecs > FIELDS)
      return fail(p, 2, where, "field limit");
    decl.first = (uint16_t)r->nfields;
    decl.count = (uint16_t)nspecs;
    for (unsigned j = 0; j < nspecs; j++) {
      const unsigned idx = r->nfields++;
      const uint64_t bit = UINT64_C(1) << (idx % 64);
      uint64_t *text = &p->front->text_field[idx / 64];
      *text = specs[j].fkind == 1 ? *text | bit : *text & ~bit;
      p->front->field_kind[idx] = specs[j].fkind;
      p->front->field_inner[idx] = specs[j].finner;
      p->front->field_bound[idx] = specs[j].fbound;
      r->field_type[idx] = specs[j].ft;
      r->field_name[idx] = specs[j].global;
    }
  }
  r->types[k] = decl;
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
