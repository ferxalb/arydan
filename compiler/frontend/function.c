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
  const unsigned handled = p->modern ? handler_type(p, position) : 0;
  if ((p->kind == ',' || p->kind == ')') && p->preset >> position & 1)
    preset(p, position, &i, &b);
  else if (handled && (p->kind == ',' || p->kind == ')')) {
    b.type = i.type = (unsigned char)handled;
    b.owner = b.lend = true;
  }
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
    const unsigned words = byte_type(p);
    if (words) {
      advance(p);
      b.text = words == 1;
      if (b.text && b.lend)
        return fail(p, 242, where, "bytes of Text cannot be changed");
      if (b.text)
        p->fn->text |= (uint16_t)(1u << position);
      b.elem = i.elem = U8;
      i.type = own ? HEAP : b.lend ? LOAN : VIEW;
      b.lend |= own;
    } else if (own) {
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
  if (!p->script && !p->testing && !need(p, '('))
    return false;
  p->main = main_name;
  p->ntemps = p->asserts = p->nroutes = p->iterated = p->within = 0;
  memset(p->hook, 0, sizeof p->hook);
  while (p->nscope)
    p->bind[p->scope[--p->nscope]].type = 0;
  memset(&p->init, 0, sizeof p->init);
  forget_owners(p, 0);
  p->nopen = 0;
  p->takes = 0;
  p->live = true;
  if (!open_block(p, f->name))
    return false;
  if (p->script || p->testing) {
    p->exclusive = 0;
    p->result = A_VALUE;
    p->returns = f->returns = U64;
    f->inferred |= 1u << RESULT;
    return body(p);
  }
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
    const unsigned words = byte_type(p);
    if (words) {
      /* What a function returns is never lent, so this is owned. */
      own = true;
      f->elem = U8;
      f->text |= (uint16_t)((words == 1) << RESULT);
      advance(p);
    } else if (own ? !elements(p, &f->elem) : !annotation(p, &f->returns))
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
  const Span tok = p->tok;
  const unsigned kind = p->kind, brackets = p->brackets;
  p->owned = 0;
  for (;;) {
    if (!place(p, proto))
      return false;
    const Mark start = mark(p->front, p->module);
    const unsigned numerals = p->types.numerals;
    bool complete = definition(p, main_name);
    bool wanted = p->wanted;
    if (!wanted && !found_owners(p, complete) && !p->again) {
      /* A contextual reading of an instance starts where this one did. */
      if (!complete && p->mismatch)
        rewind_to(p->front, p->module, &start);
      return complete;
    }
    p->again = p->wanted = p->mismatch = false;
    *p->err = (Error){0};
    p->tok = tok;
    p->kind = kind;
    p->brackets = brackets;
    p->lends = p->tail = false;
    rewind_to(p->front, p->module, &start);
    p->types.numerals = numerals;
    p->nheld = 0;
    p->naming = 0;
    p->pending = p->parsed = p->whole = false;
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
  if (!need(p, p->modern ? TK_DEF : TK_FN))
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
  const bool root = p->module + 1 == module_count(r);
  if (main_name && !root && !p->modern)
    return fail(p, 230, f.name, "main belongs to the root module");
  f.symbol = p->global[id];
  if (!add(p, &f, main_name))
    return false;
  unsigned k = r->nf - 1;
  if (main_name && root)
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
/* What stands outside of all functions, which is main, or the block of a test,
   which is main if it is the one that was asked for. The span is its name. */
bool nameless(Parser *p, Span at, bool test) {
  IR *r = p->ir;
  Function f = {.name = at, .module = (uint16_t)p->module};
  unsigned id;
  if (p->declared == FUNCS)
    return fail(p, 2, at, "function limit");
  /* A test is called by its literal, which no name can be. */
  bool full;
  if (test ? !intern(&p->front->names, p->src + at.start, at.end - at.start,
                     &id, &full) &&
                 !fail(p, full ? 2 : 4, at,
                       full ? "symbol limit" : "allocation failed")
           : !known_name(p, "main", &id))
    return false;
  for (unsigned k = p->ordinal; test && k-- > 0;)
    if (r->f[p->functions[k]].symbol == id)
      return fail(p, 207, at, "duplicate test");
  if (!test && find_item(&p->front->scope[p->module], p->limit, id,
                         1u << ITEM_FUNCTION | 1u << ITEM_GENERIC))
    return fail(p, 207, at, "duplicate function");
  f.symbol = id;
  p->script = !test;
  p->testing = test;
  const bool ok = add(p, &f, true);
  p->script = p->testing = false;
  if (!ok)
    return false;
  const unsigned k = r->nf - 1;
  p->functions[p->ordinal++] = k;
  p->declared++;
  if (test) {
    if (++p->front->tests == p->front->test)
      r->main_id = k;
    return true;
  }
  r->main_id = k;
  Scope *s = &p->front->scope[p->module];
  if (s->count == ITEMS)
    return fail(p, 2, at, "module item limit");
  s->item[s->count++] = (Item){.at = at,
                               .index = k,
                               .name = (uint16_t)id,
                               .kind = ITEM_FUNCTION,
                               .ordinal = (unsigned char)(p->ordinal - 1)};
  return true;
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
  return elaborated(p, 1);
}
