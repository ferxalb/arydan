/* Generic functions. A declaration is only skipped over and recorded. Each set
   of types that a call gives its open parameters makes one instance, an
   ordinary function read from the same source, and calls with the same types
   share it. Nothing generic reaches EryIR. */
#include "frontend/parser.h"
#include <stdlib.h>
/* Past the parameters and the body. A syntax error inside them is found when an
   instance is made. */
static bool skip(Parser *p, unsigned *arity, unsigned *open,
                 unsigned *windows) {
  *arity = *open = *windows = 0;
  if (!need(p, '('))
    return false;
  if (!take(p, ')')) {
    do {
      if (*arity == ARGS)
        return fail(p, 206, p->tok, "parameter limit");
      unsigned id;
      if (!name(p, &id))
        return false;
      if (take(p, ':')) {
        bool own = word(p, "own");
        if (p->modern && !own && (byte_type(p) || p->kind == TK_MUT))
          *windows |= 1u << *arity;
        while (p->kind && p->kind != ',' && p->kind != ')') {
          if (p->kind == '[' && !own)
            *windows |= 1u << *arity;
          advance(p);
        }
      } else
        *open |= 1u << *arity;
      ++*arity;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (p->modern) {
    /* `else if` has no `end` of its own. */
    for (unsigned depth = 1, before = 0; depth; before = p->kind, advance(p)) {
      if (!p->kind)
        return fail(p, 102, p->tok, "missing end");
      depth += (p->kind == TK_IF && before != TK_ELSE) || p->kind == TK_WHILE ||
               p->kind == TK_FOR || p->kind == TK_REGION;
      depth -= p->kind == TK_END;
    }
    return true;
  }
  while (p->kind && p->kind != '{')
    advance(p);
  if (!need(p, '{'))
    return false;
  for (unsigned depth = 1; depth;) {
    if (!p->kind)
      return fail(p, 102, p->tok, "unexpected token");
    depth += p->kind == '{';
    depth -= p->kind == '}';
    advance(p);
  }
  return true;
}
/* The earlier functions of this module that a body of this generic may call.
   Deciding it here makes the answer independent of where the calls of the
   generic stand. */
static uint64_t callable(Parser *p) {
  uint64_t set = 0;
  for (unsigned k = 0; k < p->ordinal; k++) {
    Span open;
    if (decide_signature(&p->types, p->ir, p->functions[k], k, &open))
      set |= UINT64_C(1) << k;
  }
  return set;
}
bool generic_declaration(Parser *p, bool shared) {
  Frontend *f = p->front;
  if (p->declared == FUNCS)
    return fail(p, 2, p->tok, "function limit");
  if (!need(p, p->modern ? TK_DEF : TK_FN))
    return false;
  Span at = p->tok;
  bool main_name = word(p, "main");
  unsigned id, arity, open, windows;
  if (!name(p, &id))
    return false;
  if (here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC) ||
      p->bind[id].nominal)
    return fail(p, 207, at, "duplicate function");
  if (!skip(p, &arity, &open, &windows))
    return false;
  if (main_name || !open)
    return fail(p, 237, at, "generic needs a parameter without a type");
  if (f->ngeneric == GENERICS)
    return fail(p, 2, at, "generic limit");
  if (!ir_grow((void **)&f->generic, &f->cgeneric, f->ngeneric + 1,
               sizeof *f->generic))
    return fail(p, 4, at, "allocation failed");
  f->generic[f->ngeneric] = (Generic){.module = p->module,
                                      .item = f->scope[p->module].count,
                                      .name = at,
                                      .arity = arity,
                                      .open = open,
                                      .windows = open | windows,
                                      .shared = shared,
                                      .callable = callable(p)};
  p->declared++;
  Item item = {.at = at,
               .index = f->ngeneric++,
               .kind = ITEM_GENERIC,
               .shared = shared};
  return declare_item(p, item, id);
}
/* The types that the generic's module can spell where it is declared. */
static bool preload(Parser *p, const Generic *g) {
  const Scope *s = &p->front->scope[g->module];
  for (unsigned k = 0; k < g->item; k++)
    if (s->item[k].kind == ITEM_TYPE) {
      unsigned id;
      if (!add_name(p, s->item[k].at, &id))
        return false;
      p->bind[id].nominal = (unsigned char)s->item[k].index;
    }
  return true;
}
/* `at` and `source` are those of the call that asks, for a limit. */
bool specialize(Frontend *f, const Instance *want, Span at, unsigned source) {
  const char *limit = f->nest == NEST ? "specialization nesting limit"
                      : f->ninstance == SPECIALIZATIONS
                          ? "specialization limit"
                          : NULL;
  if (limit) {
    *f->err = (Error){2, at, limit, source};
    return false;
  }
  if (!ir_grow((void **)&f->instance, &f->cinstance, f->ninstance + 1,
               sizeof *f->instance)) {
    *f->err = (Error){4, {0, 0}, "allocation failed", 0};
    return false;
  }
  /* A copy, as a nested instance may move the table. */
  const Generic g = f->generic[want->generic];
  const Instance wanted = *want;
  /* Whether an instance needs its numbers from the context depends on it alone,
     so every caller gets the same one. What it calls was made before it and
     stays, so instances in instances are not made again. */
  unsigned numbers = 0;
  bool ok, again;
  f->nest++;
  do {
    Parser *p = new_parser(f, g.module, numbers);
    if (!p) {
      f->nest--;
      return false;
    }
    p->limit = g.item;
    p->as = &wanted;
    p->preset = g.open;
    ok = preload(p, &g) && instance_body(p, &g) && !f->err->code;
    again = !ok && read_again(p);
    numbers = TERMS;
    free(p);
  } while (again);
  f->nest--;
  if (!ok)
    return false;
  if (!ir_grow((void **)&f->instance, &f->cinstance, f->ninstance + 1,
               sizeof *f->instance)) {
    *f->err = (Error){4, {0, 0}, "allocation failed", 0};
    return false;
  }
  f->instance[f->ninstance] = wanted;
  f->instance[f->ninstance++].function = f->ir->nf - 1;
  return true;
}
