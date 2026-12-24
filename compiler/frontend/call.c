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
static bool fits(Parser *p, const Value *arg, unsigned k, unsigned x) {
  const Inst *param = &p->ir->ins[p->ir->f[k].first + x];
  uint16_t want = param->type == LOAN ? VIEW
                  : param->type       ? param->type
                                      : term_of(k, x);
  if (!is(p, arg, want))
    return false;
  if (arg->type < OPEN && arg->type != VIEW && arg->type != HEAP)
    return true;
  return same_elements(p, arg->type, arg->elem,
                       param->elem ? param->elem : term_of(k, ELEMENT + x));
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
bool call_function(Parser *p, int k, Span at, Value *out, unsigned depth) {
  if (k < 0)
    return fail(p, 205, at, "expected earlier function");
  const Function *g = &p->ir->f[k];
  Inst i = {.op = CALL, .at = at, .target = (uint16_t)k};
  Value args[ARGS];
  unsigned outer = p->nheld;
  if (!take(p, ')')) {
    do {
      Value *arg = &args[i.n];
      if (i.n == ARGS)
        return fail(p, 206, at, "argument limit");
      if (!expression(p, arg, depth + 1))
        return false;
      i.arg[i.n++] = arg->reg;
      if (arg->type == VIEW ||
          (arg->type >= OPEN && possible(&p->types, arg->type, WINDOW)))
        p->held[p->nheld++] = arg->root;
    } while (take(p, ','));
    if (!need(p, ')'))
      return false;
  }
  if (i.n != g->arity)
    return fail(p, 206, at, "wrong argument count");
  bool lends = false;
  for (unsigned x = 0; x < i.n; x++) {
    if (!fits(p, &args[x], (unsigned)k, x))
      return fail(p, 208, args[x].at, "type mismatch");
    lends |= p->ir->ins[g->first + x].type == LOAN;
  }
  if (lends && !loans(p, g, &i, args, outer))
    return false;
  p->nheld = outer;
  uint16_t returns = g->returns ? g->returns : term_of((unsigned)k, RESULT);
  if (g->returns != HEAP && !(p->owning && owns(&p->types, returns)))
    return emit_open(p, i, returns, out);
  uint16_t elem = g->elem ? g->elem
                  : g->returns >= TYPE_FIRST
                      ? 0
                      : term_of((unsigned)k, RESULT_ELEMENT);
  return new_owner(p, i, returns, elem, out);
}
/* name(...) as a statement, with '(' the current token. Only a function without
   a result can be called for its effect alone, so no value is lost silently. */
bool unit_call(Parser *p, unsigned id, Span at) {
  int k = resolve(p->ir, id);
  if (k < 0 || p->ir->f[k].returns != UNIT)
    return fail(p, 102, at, "unexpected token");
  Value v = {.at = at};
  return counted(p, at) && named(p, id, at, &v, 0);
}
