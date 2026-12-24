/* Functions: parameters, signatures and the repeated reading of a definition
   whose body shows that a parameter without a type is an owner. */
#include "frontend/parser.h"
/* name, name: type, name: T[], name: mut T[] or name: own T[]. Without a type
   the uses of the parameter and its callers decide both type and access. */
static bool parameter(Parser *p) {
  Span at = p->tok;
  unsigned id, position = p->fn->arity;
  Inst i = {.op = PARAM, .at = at};
  Bind b = {0};
  if (!name(p, &id))
    return false;
  if (p->bind[id].type || p->bind[id].nominal)
    return fail(p, 207, at, "duplicate binding");
  if (p->kind == ',' || p->kind == ')') {
    b.owner = p->owned >> position & 1;
    if (b.owner && !p->owning)
      b.type = i.type = HEAP;
    else
      b.type = variable(&p->types, p->ir->nf, position,
                        b.owner     ? OWNED
                        : p->owning ? ANY | OWNING
                                    : ANY);
    b.elem = variable(&p->types, p->ir->nf, ELEMENT + position, PRIMITIVE);
    b.lend = true;
    p->fn->inferred |= (uint16_t)(1u << position);
  } else {
    if (!need(p, ':'))
      return false;
    bool own = own_word(p);
    b.lend = !own && take(p, TK_MUT);
    Span where = p->tok;
    if (own) {
      if (!elements(p, &i.elem))
        return false;
      b.elem = i.elem;
      i.type = HEAP;
      b.lend = true;
    } else if (!type(p, &i.type))
      return false;
    else if (b.lend && p->kind != '[')
      return need(p, '[');
    else if (take(p, '[')) {
      if (!need(p, ']'))
        return false;
      if (!is_primitive(i.type))
        return fail(p, 221, where, "unsupported element type");
      b.elem = i.elem = i.type;
      i.type = b.lend ? LOAN : VIEW;
    }
    b.type = i.type == LOAN ? VIEW : i.type;
    b.owner = owns(&p->types, b.type);
    b.lend |= b.owner;
  }
  if (!push(p, i, &b.index))
    return false;
  b.root = b.owner ? enroll(p, b.index) : b.index;
  p->takes |= (unsigned)b.owner << position;
  declare(p, id, b);
  return true;
}
/* The body has shown which parameters are written or lent on. */
static void access_modes(Parser *p) {
  for (unsigned x = 0; x < p->fn->arity; x++)
    if ((p->exclusive & ~p->takes) >> x & 1)
      p->ir->ins[p->fn->first + x].type = LOAN;
}
/* The parameters, the result type and the body, from just after the name. */
static bool definition(Parser *p, bool main_name) {
  IR *r = p->ir;
  Function *f = p->fn;
  if (!need(p, '('))
    return false;
  while (p->nscope)
    p->bind[p->scope[--p->nscope]].type = 0;
  memset(&p->init, 0, sizeof p->init);
  forget_owners(p, 0);
  p->nopen = 0;
  p->takes = 0;
  p->live = true;
  if (!open_block(p, f->name))
    return false;
  if (!take(p, ')')) {
    do {
      if (f->arity == ARGS)
        return fail(p, 206, p->tok, "parameter limit");
      if (!parameter(p))
        return false;
      f->arity++;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (main_name && f->arity)
    return fail(p, 206, f->name, "main takes no arguments");
  p->result = A_VALUE;
  if (take(p, TK_ARROW)) {
    Span returns = p->tok;
    bool own = own_word(p);
    if (own ? !elements(p, &f->elem) : !annotation(p, &f->returns))
      return false;
    if (own)
      f->returns = HEAP;
    if (main_name && f->returns != U64)
      return fail(p, 202, returns, "expected u64");
    p->returns = f->returns;
    p->returns_elem = f->elem;
  } else {
    f->inferred |= 1u << RESULT;
    if (main_name)
      p->returns = f->returns = U64;
    else {
      p->returns = variable(&p->types, r->nf, RESULT, VALUES);
      p->result = NOTHING_YET;
    }
  }
  p->exclusive = 0;
  return body(p);
}
/* Whether a reading has shown that a parameter without a type, read as a value
   or a slice, is an owner: its candidates are all owners now. The others are
   none from here on. Only a file with owning structs has such candidates. */
static bool found_owners(Parser *p, bool complete) {
  unsigned before = p->owned;
  if (!p->owning)
    return false;
  for (unsigned x = 0; x < p->fn->arity; x++)
    if ((p->fn->inferred & ~p->owned) >> x & 1) {
      uint16_t term = term_of(p->ir->nf, x);
      if (owns(&p->types, term))
        p->owned |= 1u << x;
      else if (complete)
        constrain(&p->types, term, ANY);
    }
  return p->owned != before;
}
/* Reads a definition again each time it turns out that a parameter without a
   type is an owner, now as one. What the last reading reported does not count.
   Every reading finds another one, so there are at most ARGS + 1. What a
   reading left in the IR is undone. What it settled about earlier functions
   stays, because the next reading adds the same constraints again, and an
   earlier function's variable never names a later one's. */
static bool settled(Parser *p, bool main_name) {
  IR *r = p->ir;
  const Function f = *p->fn;
  const Span tok = p->tok;
  const unsigned kind = p->kind, terms = r->terms, regions = r->nr,
                 operands = r->noperands, members = p->members;
  const uint64_t cells_ = p->cells;
  p->owned = 0;
  for (;;) {
    bool complete = definition(p, main_name);
    if (!found_owners(p, complete) && !p->again)
      return complete;
    p->again = false;
    *p->err = (Error){0};
    *p->fn = f;
    p->tok = tok;
    p->kind = kind;
    r->count = f.first;
    r->nb = f.block;
    r->ns = f.slot;
    r->terms = terms;
    r->nr = regions;
    r->noperands = operands;
    p->members = members;
    p->cells = cells_;
    p->nheld = 0;
    p->naming = 0;
    p->pending = p->parsed = false;
  }
}
bool function(Parser *p, bool *main_seen) {
  IR *r = p->ir;
  if (r->nf == FUNCS)
    return fail(p, 2, p->tok, "function limit");
  Span start = p->tok;
  if (!need(p, TK_FN))
    return false;
  if (r->nf && !p->kind)
    return fail(p, 102, start, "incomplete declaration");
  Function *f = &r->f[r->nf];
  *f = (Function){0};
  f->name = p->tok;
  f->first = r->count;
  f->block = r->nb;
  f->slot = r->ns;
  p->fn = f;
  bool main_name = word(p, "main");
  if (!name(p, &f->symbol))
    return false;
  if (resolve(r, f->symbol) >= 0 || p->bind[f->symbol].nominal)
    return fail(p, 207, f->name, "duplicate function");
  if (main_name) {
    *main_seen = true;
    r->main_id = r->nf;
  }
  if (!settled(p, main_name))
    return false;
  access_modes(p);
  f->end = r->count;
  f->block_end = r->nb;
  f->slot_end = r->ns;
  r->nf++;
  return true;
}
