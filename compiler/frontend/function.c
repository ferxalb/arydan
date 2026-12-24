/* Functions: parameters, signatures and the repeated reading of a definition,
   either because its body shows that a parameter without a type is an owner or
   because it calls an instance of a generic that does not exist yet. */
#include "frontend/parser.h"
/* A parameter whose type the instance gives. It is read like one without a type
   whose type is known from the start. */
static void preset(Parser *p, unsigned x, Inst *i, Bind *b) {
  i->type = p->as->type[x];
  i->elem = p->as->elem[x];
  b->type = i->type;
  b->elem = i->elem;
  b->owner = owns(&p->types, b->type);
  b->lend = true;
  p->fn->inferred |= (uint16_t)(1u << x);
}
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
  if ((p->kind == ',' || p->kind == ')') && p->preset >> position & 1)
    preset(p, position, &i, &b);
  else if (p->kind == ',' || p->kind == ')') {
    b.owner = p->owned >> position & 1;
    if (b.owner && !p->owning)
      b.type = i.type = HEAP;
    else
      b.type = variable(&p->types, p->ordinal, position,
                        b.owner     ? OWNED
                        : p->owning ? ANY | OWNING
                                    : ANY);
    b.elem =
        variable(&p->types, p->ordinal, ELEMENT + position, PRIMITIVE);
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
      p->returns = variable(&p->types, p->ordinal, RESULT, VALUES);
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
    if ((p->fn->inferred & ~p->owned & ~p->preset) >> x & 1) {
      uint16_t term = term_of(p->ordinal, x);
      if (owns(&p->types, term))
        p->owned |= 1u << x;
      else if (complete)
        constrain(&p->types, term, ANY);
    }
  return p->owned != before;
}
/* Puts the function that is about to be read after those there are. */
static bool place(Parser *p, const Function *proto) {
  IR *r = p->ir;
  if (r->nf >= PROGRAM_FUNCS)
    return fail(p, 2, proto->name, "program function limit");
  if (!ir_grow((void **)&r->f, &r->cap.f, r->nf + 1, sizeof *r->f))
    return fail(p, 4, proto->name, "allocation failed");
  p->fn = &r->f[r->nf];
  *p->fn = *proto;
  p->fn->first = r->count;
  p->fn->block = r->nb;
  p->fn->slot = r->ns;
  p->terms_base = r->terms;
  p->operands_base = r->noperands;
  return true;
}
/* Reads a definition again each time it turns out that a parameter without a
   type is an owner, now as one, or that it calls an instance that is missing,
   once that is made. What the last reading reported does not count. There are
   at most ARGS readings of the first kind and SPECIALIZATIONS of the second.
   What a reading left in the IR is undone. What it settled about earlier
   functions stays, because the next reading adds the same constraints again,
   and an earlier function's variable never names a later one's. */
static bool settled(Parser *p, const Function *proto, bool main_name) {
  IR *r = p->ir;
  const Span tok = p->tok;
  const unsigned kind = p->kind;
  p->owned = 0;
  for (;;) {
    if (!place(p, proto))
      return false;
    const unsigned count = r->count, nb = r->nb, ns = r->ns, terms = r->terms,
                   regions = r->nr, operands = r->noperands,
                   members = p->front->members;
    const uint64_t cells_ = p->front->cells;
    bool complete = definition(p, main_name);
    bool wanted = p->wanted;
    if (!wanted && !found_owners(p, complete) && !p->again)
      return complete;
    p->again = p->wanted = false;
    *p->err = (Error){0};
    p->tok = tok;
    p->kind = kind;
    r->count = count;
    r->nb = nb;
    r->ns = ns;
    r->terms = terms;
    r->nr = regions;
    r->noperands = operands;
    p->front->members = members;
    p->front->cells = cells_;
    p->nheld = 0;
    p->naming = 0;
    p->pending = p->parsed = false;
    /* The instance comes before its caller, which starts again after it. */
    if (wanted && !specialize(p->front, &p->want, p->want_at,
                              p->front->scope[p->module].source))
      return false;
  }
}
static bool add(Parser *p, const Function *proto, bool main_name) {
  IR *r = p->ir;
  if (!settled(p, proto, main_name))
    return false;
  access_modes(p);
  Function *f = p->fn;
  f->end = r->count;
  f->block_end = r->nb;
  f->slot_end = r->ns;
  r->nf++;
  return true;
}
bool function(Parser *p, bool shared) {
  IR *r = p->ir;
  if (p->declared == FUNCS)
    return fail(p, 2, p->tok, "function limit");
  Span start = p->tok;
  if (!need(p, TK_FN))
    return false;
  if (p->declared && !p->kind)
    return fail(p, 102, start, "incomplete declaration");
  Function f = {.name = p->tok,
                .module = (uint16_t)p->module,
                .shared = shared};
  bool main_name = word(p, "main");
  unsigned id;
  if (!name(p, &id))
    return false;
  if (here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC) ||
      p->bind[id].nominal)
    return fail(p, 207, f.name, "duplicate function");
  if (main_name && p->module + 1 != module_count(r))
    return fail(p, 230, f.name, "main belongs to the root module");
  f.symbol = p->global[id];
  if (!add(p, &f, main_name))
    return false;
  unsigned k = r->nf - 1;
  if (main_name)
    r->main_id = k;
  Item item = {.at = f.name,
               .index = k,
               .kind = ITEM_FUNCTION,
               .ordinal = (unsigned char)p->ordinal,
               .shared = shared};
  p->functions[p->ordinal++] = k;
  p->declared++;
  return declare_item(p, item, id);
}
/* The one function that an instance adds, after any it needs in turn. */
bool instance_body(Parser *p, const Generic *g) {
  p->tok = (Span){g->name.start, g->name.start};
  advance(p);
  Function f = {.name = p->tok,
                .module = (uint16_t)p->module,
                .shared = g->shared,
                .specialized = true};
  unsigned id;
  if (!name(p, &id))
    return false;
  f.symbol = p->global[id];
  if (!add(p, &f, false))
    return false;
  p->functions[0] = p->ir->nf - 1;
  Span open;
  return elaborate(&p->types, p->ir, p->functions, 1, &open) ||
         fail(p, 224, open, "type cannot be inferred");
}
