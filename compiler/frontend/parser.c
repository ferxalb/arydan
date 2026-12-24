/* One file, from bytes to EryIR. The parser and all of its scratch live for one
   call of parse. */
#include "frontend/parser.h"
#include <stddef.h>
#include <stdlib.h>
/* Struct values whose type was open when they were made could not be counted
   then, so a program with open types is counted again as a whole. */
static bool members_fit(Parser *p) {
  const IR *r = p->ir;
  if (!p->types.used || !r->nt)
    return true;
  unsigned members = 0;
  for (unsigned s = 0; s < r->ns; s++)
    if (is_struct(r, r->slots[s]))
      members += p->layout.type[r->slots[s] - TYPE_FIRST].leaves;
  if (members > AGG_CELLS)
    return fail(p, 2, r->f[r->nf - 1].name, "aggregate storage limit");
  for (unsigned j = 0; j < r->count; j++) {
    const Inst *i = &r->ins[j];
    if (is_struct(r, i->type))
      members += p->layout.type[i->type - TYPE_FIRST].leaves;
    if (members > AGG_CELLS)
      return fail(p, 2, i->at, "aggregate storage limit");
  }
  return true;
}
static bool file(Parser *p) {
  IR *r = p->ir;
  bool main_seen = false;
  if (!utf8(p))
    return false;
  advance(p);
  do {
    /* struct and enum are words only here, so they remain ordinary names. */
    bool types = p->kind == TK_ID && (word(p, "struct") || word(p, "enum"));
    if (!(types ? declaration(p) : function(p, &main_seen)))
      return false;
  } while (p->kind);
  if (!main_seen)
    return fail(p, 201, r->nf ? r->f[0].name : r->types[0].name,
                "missing main");
  Span open;
  if (!elaborate(&p->types, r, &open))
    return fail(p, 224, open, "type cannot be inferred");
  return members_fit(p);
}
bool parse(IR *ir, const unsigned char *src, Error *err) {
  ir->nf = ir->count = ir->nb = ir->ns = ir->nr = ir->main_id = ir->terms = 0;
  ir->nt = ir->nfields = ir->nvariants = ir->noperands = 0;
  Parser *p = malloc(sizeof *p);
  if (!p) {
    *err = (Error){4, {0, 0}, "allocation failed"};
    return false;
  }
  memset(p, 0, offsetof(Parser, names));
  memset(p->index, 0, sizeof p->index);
  p->types.used = false;
  p->types.ir = p->ir = ir;
  p->types.layout = &p->layout;
  p->src = src;
  p->err = err;
  bool ok = file(p) && !err->code;
  free(p);
  return ok;
}
