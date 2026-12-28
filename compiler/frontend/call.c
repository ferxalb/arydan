/* Calls: arguments against parameters, and the exclusive loans a call makes. */
#include "frontend/parser.h"
/* The storage behind a loan is a parameter of this function: record that the
   parameter itself must be exclusive. */
void written(Parser *p, unsigned origin) {
  unsigned reg = origin_reg(origin), x = reg - p->fn->first;
  if (reg >= p->fn->first && x < p->fn->arity)
    p->exclusive |= 1u << x;
}
/* Does a named slice, other than the parameter itself, read this storage? */
bool viewed(Parser *p, unsigned origin) {
  return viewed_parts(p, origin_reg(origin), origin_part(origin), 1);
}
bool viewed_parts(Parser *p, unsigned reg, unsigned first, unsigned n) {
  for (unsigned h = 0; h < p->iterated; h++)
    if (origin_reg(p->held[h]) == reg && origin_part(p->held[h]) - first < n)
      return true;
  for (unsigned s = 0; s < p->nscope; s++) {
    const Bind *held = &p->bind[p->scope[s]];
    if (origin_reg(held->root) == reg && origin_part(held->root) - first < n &&
        !held->lend && !held->owner && settle(&p->types, held->type) == VIEW)
      return true;
  }
  return false;
}
/* Turns the arguments for exclusive parameters into loans. For the length of
   the call nothing else may reach the storage: no argument that an enclosing
   call already holds, no named slice and no other argument, unless that is a
   slice shown to end before this one begins or to begin after it ends. */
static bool loans(Parser *p, const Function *g, const Inst *call,
                  const Value *args, unsigned outer) {
  unsigned char next[ARGS] = {0};
  bool ordered = false;
  for (unsigned x = 0; x < call->n; x++) {
    if (p->ir->ins[g->first + x].type != LOAN)
      continue;
    const Value *a = &args[x];
    if (!a->lend)
      return fail(p, 225, a->at, "exclusive loan needs writable storage");
    bool shared = viewed(p, a->root);
    for (unsigned y = 0; y < call->n && !shared; y++) {
      if (y == x || args[y].root != a->root ||
          settle(&p->types, args[y].type) != VIEW)
        continue;
      if (!ordered)
        order_slices(p, args, call->n, next);
      ordered = true;
      shared = !apart(next, x, y);
    }
    for (unsigned h = 0; h < outer && !shared; h++)
      shared = p->held[h] == a->root;
    if (shared)
      return fail(p, 223, a->at, "exclusive loan of storage in use");
    if (a->text)
      return fail(p, 242, a->at, "bytes of Text cannot be changed");
    written(p, a->root);
    if (a->fresh) {
      p->ir->ins[a->reg].op = BORROW;
      p->ir->ins[a->reg].type = LOAN;
    }
  }
  return true;
}
bool same_elements(Parser *p, uint16_t type_, uint16_t a, uint16_t b) {
  return a == b || !possible(&p->types, type_, WINDOW | BUFFERED) ||
         unify(&p->types, a, b);
}
/* An argument has its parameter's type and, if that is a slice, its element
   type. A position of open type constrains both sides, so every call of one
   function sees the same signature. */
static bool fits(Parser *p, const Value *arg, unsigned k, unsigned ordinal,
                 unsigned x) {
  const Inst *param = &p->ir->ins[p->ir->f[k].first + x];
  uint16_t want = param->type == LOAN ? VIEW
                  : param->type       ? param->type
                                      : term_of(ordinal, x);
  if (!is(p, arg, want))
    return false;
  if (arg->type < OPEN && arg->type != VIEW && arg->type != HEAP)
    return true;
  return same_elements(p, arg->type, arg->elem,
                       param->elem ? param->elem : term_of(ordinal, ELEMENT + x));
}
/* A new buffer or owning struct that no binding holds yet. */
bool new_owner(Parser *p, Inst i, uint16_t type_, uint16_t elem, Value *out) {
  i.type = fixed(p, type_);
  i.elem = i.type == HEAP ? fixed(p, elem) : 0;
  *out = (Value){
      .type = type_, .elem = elem, .at = out->at, .fresh = true, .owner = true};
  if (!push(p, i, &out->reg))
    return false;
  out->root = out->reg;
  return true;
}
/* Whether a slice can be the next argument of this callee: the parameter is
   one, or its type is still open. */
static bool window(Parser *p, const Item *callee, unsigned x) {
  if (callee->kind == ITEM_GENERIC)
    return p->front->generic[callee->index].windows >> x & 1;
  const Function *g = &p->ir->f[callee->index];
  if (x >= g->arity)
    return false;
  unsigned t = p->ir->ins[g->first + x].type;
  return t ? t == VIEW || t == LOAN
           : possible(&p->types, term_of(callee->ordinal, x), WINDOW);
}
/* One argument. Where a slice is wanted, storage named without a range stands
   for all of itself, and a byte literal for a slice of new read-only storage.
 */
void hold(Parser *p, const Value *v) {
  if (p->nheld < sizeof p->held / sizeof *p->held)
    p->held[p->nheld++] = v->root;
}
/* The same in the 2026 edition, where text can also be made for a parameter
   that takes it, and an owner without a name is lent until the call ends. */
static bool edition_argument(Parser *p, const Item *callee, unsigned x,
                             Value *out, unsigned depth) {
  const Function *g =
      callee->kind == ITEM_FUNCTION ? &p->ir->f[callee->index] : NULL;
  const bool lent = window(p, callee, x);
  if (p->kind == TK_TEXT && !lent && g && x < g->arity &&
      p->ir->ins[g->first + x].type == HEAP)
    return text_value(p, out, depth + 1);
  p->lends = true;
  if (!expression(p, out, depth + 1))
    return false;
  if (lent && (out->implied || (out->owner && possible(&p->types, out->type,
                                                       BUFFERED))) &&
      !lend(p, out))
    return false;
  return !out->implied ||
         fail(p, 213, out->at, "owning storage cannot be copied or passed");
}
static bool argument(Parser *p, const Item *callee, unsigned x, Value *out,
                     unsigned depth) {
  if (p->modern)
    return edition_argument(p, callee, x, out, depth);
  if (p->kind == TK_BYTES && window(p, callee, x))
    return byte_argument(p, out);
  p->whole = p->kind == TK_ID && window(p, callee, x) && names_whole(p);
  if (!expression(p, out, depth + 1))
    return false;
  p->whole = false;
  return true;
}
/* The arguments, to the ')'. Storage they read is held until the call. */
bool arguments(Parser *p, const Item *callee, unsigned module, Span at, Inst *i,
               Value *args, unsigned depth) {
  unsigned given = (1u << i->n) - 1;
  bool by_name = false;
  if (take(p, ')'))
    return true;
  do {
    if (p->modern && i->n && p->kind == ')')
      break;
    unsigned x = i->n;
    if (x == ARGS)
      return fail(p, 206, at, "argument limit");
    int named_ = p->modern ? parameter_named(p, callee, module) : -1;
    if (named_ >= 0) {
      x = (unsigned)named_;
      if (x == ARGS)
        return fail(p, 247, p->tok, "no parameter has this name");
      if (given >> x & 1)
        return fail(p, 207, p->tok, "duplicate argument");
      by_name = true;
      advance(p);
      advance(p);
    } else if (by_name)
      return fail(p, 247, p->tok, "no parameter has this name");
    given |= 1u << x;
    Value *arg = &args[x];
    if (!argument(p, callee, x, arg, depth))
      return false;
    i->n++;
    i->arg[x] = arg->reg;
    if (arg->type == VIEW ||
        (arg->type >= OPEN && possible(&p->types, arg->type, WINDOW)))
      p->held[p->nheld++] = arg->root;
  } while (take(p, ','));
  if (given & (given + 1))
    return fail(p, 206, at, "wrong argument count");
  return need(p, ')');
}
/* The instance of a generic for the types of these arguments. If there is none
   yet, the reading stops so that it can be made first. */
static bool instance_of(Parser *p, unsigned generic, const Inst *i,
                        const Value *args, unsigned *out) {
  const Frontend *f = p->front;
  Instance want = {.generic = generic};
  for (unsigned x = 0; x < i->n; x++) {
    if (!(f->generic[generic].open >> x & 1))
      continue;
    /* The instance is needed now, so a number that nothing has decided is u64.
     */
    unsigned char t = preferred(&p->types, args[x].type), e = 0;
    if (t == VIEW || t == HEAP) {
      e = preferred(&p->types, args[x].elem);
      if (!e)
        t = 0;
    }
    if (!t)
      return fail(p, 232, args[x].at,
                  "type of a generic argument is not decided");
    if (t == UNIT)
      return fail(p, 208, args[x].at, "type mismatch");
    want.type[x] = t;
    want.elem[x] = e;
  }
  for (unsigned k = 0; k < f->ninstance; k++) {
    const Instance *n = &f->instance[k];
    if (n->generic == generic && !memcmp(n->type, want.type, sizeof want.type) &&
        !memcmp(n->elem, want.elem, sizeof want.elem)) {
      *out = n->function;
      return true;
    }
  }
  p->wanted = true;
  p->want = want;
  p->want_at = i->at;
  return false;
}
bool call_function(Parser *p, const Item *callee, unsigned module, Span at,
                   Value *out, unsigned depth) {
  if (!callee)
    return fail(p, 205, at, "expected earlier function");
  /* A copy, as reading the arguments may add items. */
  const Item item = *callee;
  Inst i = {.op = CALL, .at = at};
  Value args[ARGS];
  const unsigned outer = p->nheld, temps = p->ntemps;
  return arguments(p, &item, module, at, &i, args, depth) &&
         finish_call(p, &item, module, &i, args, outer, out) &&
         drop_temps(p, temps, at);
}
bool finish_call(Parser *p, const Item *callee, unsigned module, Inst *call,
                 Value *args, unsigned outer, Value *out) {
  const Item item = *callee;
  Inst i = *call;
  const Span at = i.at;
  unsigned k = item.index;
  if (item.kind == ITEM_GENERIC) {
    if (i.n != p->front->generic[k].arity)
      return fail(p, 206, at, "wrong argument count");
    if (!instance_of(p, k, &i, args, &k))
      return false;
  } else if (p->as && module == p->module &&
             !(p->front->generic[p->as->generic].callable >> item.ordinal & 1))
    return fail(p, 232, at, "type of a function called here is not decided");
  i.target = k;
  const Function *g = &p->ir->f[k];
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  bool lends = false;
  for (unsigned x = 0; x < i.n; x++) {
    if (!fits(p, &args[x], k, item.ordinal, x))
      return fail(p, 208, args[x].at, "type mismatch");
    if (g->text >> x & 1 && !args[x].text && !p->library)
      return fail(p, 242, args[x].at, "expected Text");
    lends |= p->ir->ins[g->first + x].type == LOAN;
  }
  /* An instance may have a type of its module that only that module names. */
  for (unsigned x = 0; module != p->module && x <= i.n; x++) {
    unsigned t = x == i.n ? g->returns : p->ir->ins[g->first + x].type;
    if (hidden(p->front, t, module))
      return fail(p, 233, at, "private type in a public signature");
  }
  if (lends && !loans(p, g, &i, args, outer))
    return false;
  p->nheld = outer;
  const bool text = g->text >> RESULT & 1;
  uint16_t returns = g->returns ? g->returns : term_of(item.ordinal, RESULT);
  if (g->returns != HEAP && !(p->owning && owns(&p->types, returns)))
    return emit_open(p, i, returns, out);
  uint16_t elem = g->elem                    ? g->elem
                  : g->returns >= TYPE_FIRST ? 0
                                             : term_of(item.ordinal,
                                                       RESULT_ELEMENT);
  if (!new_owner(p, i, returns, elem, out))
    return false;
  out->text = text;
  return true;
}
/* A call, or a qualified one, as a statement, with '(' or '::' the current
   token. Only a function without a result can be called for its effect alone,
   so no value is lost silently. */
bool unit_call(Parser *p, unsigned id, Span at) {
  if (p->kind == TK_PATH) {
    if (!here(p, id, 1u << ITEM_IMPORT))
      return fail(p, 234, at, "unknown module");
  } else {
    const Item *f = here(p, id, 1u << ITEM_FUNCTION | 1u << ITEM_GENERIC);
    if (!f || (f->kind == ITEM_FUNCTION && p->ir->f[f->index].returns != UNIT))
      return fail(p, 102, at, "unexpected token");
  }
  Value v = {.at = at};
  return counted(p, at) && named(p, id, at, &v, 0) &&
         (v.type == UNIT || fail(p, 102, at, "unexpected token"));
}
