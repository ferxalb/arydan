/* A program, from its sources to EryIR. Each module is read once by a parser of
   its own, whose scratch lives only for that. */
#include "frontend/parser.h"
#include <stddef.h>
#include <stdlib.h>
/* Struct values whose type was open when they were made could not be counted
   then, so a program with open types is counted again as a whole. */
static bool members_fit(Frontend *f) {
  const IR *r = f->ir;
  if (!f->open || !r->nt)
    return true;
  Layout layout;
  layout_all(r, &layout);
  unsigned members = 0;
  for (unsigned s = 0; s < r->ns; s++)
    if (is_struct(r, r->slots[s]))
      members += layout.type[r->slots[s] - TYPE_FIRST].leaves;
  if (members > AGG_CELLS)
    goto full;
  for (unsigned j = 0; j < r->count; j++) {
    const Inst *i = &r->ins[j];
    if (is_struct(r, i->type))
      members += layout.type[i->type - TYPE_FIRST].leaves;
    if (members > AGG_CELLS)
      goto full;
  }
  return true;
full:;
  unsigned root = module_count(r) - 1;
  *f->err = (Error){2, f->scope[root].item[0].at, "aggregate storage limit",
                    f->scope[root].source};
  return false;
}
/* A parser at the start of a module's source. */
Parser *new_parser(Frontend *f, unsigned module) {
  Parser *p = malloc(sizeof *p);
  if (!p) {
    *f->err = (Error){4, {0, 0}, "allocation failed", 0};
    return NULL;
  }
  memset(p, 0, offsetof(Parser, names));
  memset(p->index, 0, sizeof p->index);
  p->types.used = false;
  p->types.ir = p->ir = f->ir;
  p->types.layout = &p->layout;
  p->front = f;
  p->module = module;
  p->limit = UINT32_MAX;
  unsigned source = f->scope[module].source;
  p->src = f->source[source].text;
  p->length = (unsigned)f->source[source].bytes;
  p->err = f->err;
  layout_all(f->ir, &p->layout);
  for (unsigned k = 0; k < f->ir->nt; k++)
    p->owning |= p->layout.type[k].buffers != 0;
  return p;
}
/* A word that means something only where an item may start. */
static bool contextual(Parser *p, const char *s) {
  if (p->kind != TK_ID || !word(p, s))
    return false;
  advance(p);
  return true;
}
static bool item(Parser *p) {
  bool shared = contextual(p, "pub");
  if (contextual(p, "generic"))
    return generic_declaration(p, shared);
  /* struct and enum are words only here, so they remain ordinary names. */
  bool types = p->kind == TK_ID && (word(p, "struct") || word(p, "enum"));
  return types ? declaration(p, shared) : function(p, shared);
}
/* A public function names no type that its importers cannot. */
static bool interface(Parser *p) {
  const IR *r = p->ir;
  for (unsigned k = 0; k < p->ordinal; k++) {
    const Function *g = &r->f[p->functions[k]];
    if (!g->shared)
      continue;
    for (unsigned x = 0; x <= g->arity; x++) {
      unsigned t = x == g->arity ? g->returns : r->ins[g->first + x].type;
      if (declared(r, t) && hidden(p->front, t, (unsigned)g->module))
        return fail(p, 233, g->name, "private type in a public signature");
    }
  }
  return true;
}
static bool has_main(Frontend *f) {
  unsigned root = module_count(f->ir) - 1;
  const Scope *s = &f->scope[root];
  unsigned function = UINT32_MAX, type = UINT32_MAX;
  for (unsigned k = 0; k < s->count; k++) {
    const Item *i = &s->item[k];
    if (i->kind == ITEM_FUNCTION && i->index == f->ir->main_id &&
        find_item(s, k + 1, i->name, 1u << ITEM_FUNCTION) == i) {
      const Name *n = &f->names.name[i->name];
      if (n->length == 4 && !memcmp(n->text, "main", 4))
        return true;
    }
    if (i->kind == ITEM_FUNCTION && function == UINT32_MAX)
      function = k;
    if (i->kind == ITEM_TYPE && type == UINT32_MAX)
      type = k;
  }
  unsigned at = function != UINT32_MAX ? function
                : type != UINT32_MAX   ? type
                                       : 0;
  *f->err = (Error){201, s->count ? s->item[at].at : (Span){0, 0},
                    "missing main", s->source};
  return false;
}
static bool module_body(Parser *p) {
  if (!utf8(p))
    return false;
  advance(p);
  /* The imports were read when the modules were ordered. */
  const Scope *s = &p->front->scope[p->module];
  for (unsigned k = 0, n = s->count; k < n; k++) {
    unsigned id;
    advance(p);
    if (!name(p, &id))
      return false;
  }
  do {
    if (!item(p))
      return false;
  } while (p->kind);
  /* A missing main is reported before what is left open. */
  if (p->module + 1 == module_count(p->ir) && !has_main(p->front))
    return false;
  Span open;
  if (!elaborate(&p->types, p->ir, p->functions, p->ordinal, &open))
    return fail(p, 224, open, "type cannot be inferred");
  p->front->open |= p->types.used;
  return interface(p);
}
static bool program(Frontend *f) {
  for (unsigned m = 0; m < module_count(f->ir); m++) {
    Parser *p = new_parser(f, m);
    if (!p)
      return false;
    bool ok = module_body(p) && !f->err->code;
    free(p);
    if (!ok)
      return false;
  }
  return members_fit(f);
}
bool parse(IR *ir, const Source *source, unsigned count, Error *err) {
  ir->nf = ir->count = ir->nb = ir->ns = ir->nr = ir->main_id = ir->terms = 0;
  ir->nt = ir->nfields = ir->nvariants = ir->noperands = ir->nm = 0;
  Frontend f = {.ir = ir, .source = source, .err = err};
  bool ok = link_modules(&f, count) && program(&f) && !err->code;
  forget_names(&f.names);
  free(f.scope);
  free(f.generic);
  free(f.instance);
  return ok;
}
