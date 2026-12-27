/* What EryIR says, in terms, and the comparison with what the code does. This
   is the witness's own account of each operation. Nothing is asked of the code
   but the same traps in the same order, the same calls and the same results. */
#include "backend/check/witness.h"
/* What a call gives that the claim leaves out, or 0 if that is not the same for
   every run and all that its function does. The callee is looked at in EryIR
   each time: it takes nothing and holds one instruction, a constant, which it
   returns. So it writes to nothing, cannot trap and always ends. */
static Term spared(Witness *w, const Inst *i) {
  if (i->op != CALL || i->n || i->target >= w->p->nf)
    return 0;
  const Function *g = &w->p->f[i->target];
  if (g->arity || g->end != g->first + 1 || g->block_end != g->block + 1 ||
      g->slot_end != g->slot || g->returns != i->type)
    return 0;
  const Block *b = &w->p->blocks[g->block];
  const Inst *only = &w->p->ins[g->first];
  if (b->term != RETURN || b->value != g->first || only->type != i->type)
    return 0;
  if (only->op == CONSTANT)
    return t_constant(&w->terms, only->value);
  if (only->op != SIZE_OF && only->op != ALIGN_OF)
    return 0;
  Shape s = shape_of(w->p, w->layout, only->target);
  return t_constant(&w->terms, only->op == SIZE_OF ? s.size : s.align);
}
Term fixed(Witness *w, unsigned reg) {
  const Inst *i = &w->p->ins[reg];
  Shape s;
  switch (i->op) {
  case CALL:
    return omits(w, i, OMIT_CALL) ? spared(w, i) : 0;
  case CONSTANT:
    return t_constant(&w->terms, i->value);
  case SIZE_OF:
  case ALIGN_OF:
    s = shape_of(w->p, w->layout, i->target);
    return t_constant(&w->terms, i->op == SIZE_OF ? s.size : s.align);
  case LEN: /* of an array, which has one length everywhere */
    if (w->p->ins[i->arg[0]].op != ARRAY && w->p->ins[i->arg[0]].op != COPY)
      return 0;
    return t_constant(&w->terms, w->extent[i->arg[0] - w->f->first]);
  default:
    return 0;
  }
}
Term part_of(Witness *w, unsigned reg, uint32_t k) {
  const Inst *i = &w->p->ins[reg];
  uint32_t at = reg - w->f->first;
  if (i->op == ARRAY || i->op == COPY) {
    bool made = w->now[w->rank[at] / 64] >> w->rank[at] % 64 & 1;
    return !made ? 0
           : k   ? t_constant(&w->terms, w->extent[at])
                 : area_name(w, reg);
  }
  /* A constant is the same everywhere and needs no place. */
  Term x = fixed(w, reg);
  const Cell *cell = &w->value[w->base[at] + k];
  return x ? x : cell->stamp == w->stamp ? cell->term : 0;
}
Term known_part(Witness *w, unsigned reg, uint32_t k) {
  Term x = part_of(w, reg, k);
  if (!x)
    refuse(w, "a value is used that did not reach its block");
  return x;
}
Term known(Witness *w, unsigned reg) { return known_part(w, reg, 0); }
Event next_event(Witness *w) {
  Event e;
  do
    e = step_machine(w);
  while (e.kind == E_BRANCH && t_never(&w->terms, e.when));
  return e;
}
bool guard(Witness *w, Term bad, unsigned code, Span at) {
  if (!bad)
    return refuse(w, "a condition has no term");
  for (;;) {
    Event e = step_machine(w);
    if (e.kind == E_REFUSED)
      return false;
    const char *why = "a check is missing or tests something else";
    if (e.kind == E_BRANCH && e.when == bad) {
      why = misreports(w, e.to, code, at);
      if (!why)
        return true;
    }
    /* A check before this one that cannot fail, perhaps of the same. */
    if (e.kind != E_BRANCH || !t_never(&w->terms, e.when))
      return refuse(w, why);
  }
}
/* An exact result that must lie in a type narrower than 64 bits does if cutting
   it to the type and extending it again changes nothing. Every operand here is
   below 2^32 in magnitude, so 64 bits hold every exact result but that of a
   conversion, which the caller restricts. */
static bool fits(Witness *w, Term r, unsigned type, unsigned code, Span at) {
  Terms *t = &w->terms;
  Term again = t_extend(t, r, type_bytes(type), is_signed(type));
  return guard(w, t_not(t, t_is(t, IS_EQUAL, again, r)), code, at);
}
/* Whether an operand is written as a constant, and which. A check that this one
   passes is not asked for. One that only turns out to be constant is checked
   like any other. */
static bool written(Witness *w, unsigned reg, uint64_t *v) {
  Term x = fixed(w, reg);
  *v = x ? w->terms.node[x].value : 0;
  return x;
}
/* + - * of any integer type, checked. */
static Term sum(Witness *w, const Inst *i, Term a, Term b) {
  Terms *t = &w->terms;
  Term r = t_make(t, i->op == ADD ? T_ADD : i->op == SUB ? T_SUB : T_MUL, a, b);
  bool sign = is_signed(i->type);
  if (type_bytes(i->type) < 8) {
    if (!sign && (i->op == ADD || i->op == SUB) && omits(w, i, OMIT_FIRST)) {
      if (!narrow_fits(w, i->op, i->type, a, b))
        return refuse(w, "a check is left out that is not shown to pass"), 0;
    } else if (!fits(w, r, i->type, 401, i->at))
      return 0;
    if (!sign) /* in 64 bits these are the exact values */
      learn(w, i->op, r, a, b);
    return r;
  }
  Condition over = i->op == ADD   ? sign ? IS_ADD_OVER : IS_CARRY
                   : i->op == SUB ? sign ? IS_SUB_OVER : IS_BELOW
                   : sign         ? IS_MUL_OVER
                                  : IS_HIGH;
  if (sign)
    return guard(w, t_is(t, over, a, b), 401, i->at) ? r : 0;
  if (!passes(w, i, OMIT_FIRST, t_is(t, over, a, b), 401))
    return 0;
  learn(w, i->op, r, a, b);
  return r;
}
static Term quotient(Witness *w, const Inst *i, Term a, Term b) {
  Terms *t = &w->terms;
  bool sign = is_signed(i->type), whole = i->op == DIV;
  uint64_t divisor;
  bool constant = written(w, i->arg[1], &divisor);
  uint64_t least = 0 - type_sign(i->type);
  Term q = t_make(t, sign ? T_SDIV : T_UDIV, a, b);
  if (!q)
    return 0;
  /* Both checks are those of an earlier division of the same operands. */
  bool again = omits(w, i, OMIT_FIRST) && t->node[q].divides;
  if (!again && (!constant || !divisor) &&
      !passes(w, i, OMIT_FIRST, t_is(t, IS_EQUAL, b, t_constant(t, 0)), 402))
    return 0;
  if (!again && sign && (!constant || divisor == UINT64_MAX)) {
    /* a is the least value and b is -1: both terms below are 0. */
    Term first = t_make(t, T_XOR, t_constant(t, least), a),
         second = t_make(t, T_NOT, b, 0);
    Term both = t_make(t, T_OR, first, second);
    if (!guard(w, t_is(t, IS_EQUAL, both, t_constant(t, 0)), 401, i->at))
      return 0;
  }
  /* From here on the division cannot fault. The values of a narrow type never
     reach the one quotient that 64 bits do not hold. */
  t->node[q].divides = true;
  Term r = whole ? q : t_make(t, sign ? T_SREM : T_UREM, a, b);
  if (r && !sign)
    learn(w, i->op, r, a, b);
  return r;
}
static Term shifted(Witness *w, const Inst *i, Term a, Term n) {
  Terms *t = &w->terms;
  bool sign = is_signed(i->type);
  unsigned bits = 8 * type_bytes(i->type);
  uint64_t count;
  if ((!written(w, i->arg[1], &count) || count >= bits) &&
      !passes(w, i, OMIT_FIRST,
              t_not(t, t_is(t, IS_BELOW, n, t_constant(t, bits))), 408))
    return 0;
  if (i->op == SHR) {
    Term r = t_make(t, sign ? T_SAR : T_SHR, a, n);
    if (r && !sign)
      learn(w, SHR, r, a, n);
    return r;
  }
  Term r = t_make(t, T_SHL, a, n);
  if (bits < 64)
    return fits(w, r, i->type, 401, i->at) ? r : 0;
  Term back = t_make(t, sign ? T_SAR : T_SHR, r, n);
  return guard(w, t_not(t, t_is(t, IS_EQUAL, back, a)), 401, i->at) ? r : 0;
}
static Term compared(Witness *w, const Inst *i, Term a, Term b) {
  Terms *t = &w->terms;
  Condition less = is_signed(i->elem) ? IS_LESS : IS_BELOW;
  switch (i->op) {
  case EQ:
    return t_is(t, IS_EQUAL, a, b);
  case NE:
    return t_not(t, t_is(t, IS_EQUAL, a, b));
  case LT:
    return t_is(t, less, a, b);
  case GT:
    return t_is(t, less, b, a);
  case LE:
    return t_not(t, t_is(t, less, b, a));
  default:
    return t_not(t, t_is(t, less, a, b));
  }
}
static Term converted(Witness *w, const Inst *i, Term a) {
  Terms *t = &w->terms;
  unsigned from = i->elem, to = i->type;
  if (to >= TYPE_FIRST)
    return is_enum(w->p, to) ? to_enum(w, i, a) : 0;
  if (is_enum(w->p, from)) /* its discriminant */
    return a;
  if (!is_integer(from) || !is_integer(to))
    return 0;
  bool was = is_signed(from), is = is_signed(to);
  bool shorter = type_bytes(to) < type_bytes(from);
  bool fine = true;
  if ((was && to == U64) ||
      (!was && to == I64 && type_bytes(from) == 8)) /* the sign bit decides */
    fine = guard(w, t_is(t, IS_LESS, a, t_constant(t, 0)), 407, i->at);
  else if (!was && is && type_bytes(to) <= type_bytes(from))
    /* Cutting would also accept values that look negative. */
    fine = guard(w, t_is(t, IS_BELOW, t_constant(t, type_sign(to) - 1), a), 407,
                 i->at);
  else if (shorter || (was && !is))
    fine = fits(w, a, to, 407, i->at);
  return fine ? a : 0;
}
/* Arguments and results go over as words, one for each value. Loans end with
   the call, owners are the callee's from here on, and an owner that comes back
   is the caller's. */
static bool called(Witness *w, const Inst *i, unsigned at) {
  const Function *g = &w->p->f[i->target];
  Event e = next_event(w);
  if (e.kind == E_REFUSED)
    return false;
  if (e.kind != E_CALL || e.to != i->target)
    return refuse(w, "a call is missing or goes elsewhere");
  if (!kept_apart(w, i, g->first))
    return false;
  uint32_t words = 0;
  for (unsigned n = 0; n < i->n; n++) {
    unsigned count = count_of(w, w->p->ins[i->arg[n]].type);
    for (unsigned k = 0; k < count; k++) {
      Term x = known_part(w, i->arg[n], k);
      if (!x || passed(w, words++) != x)
        return refuse(w, "an argument is not where it belongs");
    }
  }
  for (unsigned n = 0; n < i->n; n++) {
    unsigned type = w->p->ins[g->first + n].type;
    if (type == LOAN)
      changed(w, i->arg[n], 0);
    else if (owner_type(w, type))
      give_up(w, i->arg[n]);
  }
  if (owner_type(w, i->type) && holds_owner(w, at))
    return refuse(w, "a buffer is lost to a new one");
  uint32_t results = i->type == UNIT ? 0 : count_of(w, i->type), room = 0;
  if (words > ARGUMENTS)
    room = words - ARGUMENTS;
  if (results > RESULTS && results - RESULTS > room)
    room = results - RESULTS;
  if (!returned(w, room))
    return false;
  for (uint32_t k = 0, v = value_at(w, at); k < results; k++, v++) {
    Term x = t_name(&w->terms, w->address[v] ? NAME_MADE : NAME_RESULT, v);
    delivered(w, k, x);
    set_value(w, v, x);
  }
  return true;
}
/* The term of a result, 0 after a refusal. */
static Term result(Witness *w, const Inst *i) {
  Terms *t = &w->terms;
  Term a = i->n > 0 ? known(w, i->arg[0]) : 0,
       b = i->n > 1 ? known(w, i->arg[1]) : 0, r;
  bool narrow = type_bytes(i->type) < 8, sign = is_signed(i->type);
  if (!a || (i->n > 1 && !b))
    return 0;
  switch (i->op) {
  case ADD:
  case SUB:
  case MUL:
    return sum(w, i, a, b);
  case DIV:
  case REM:
    return quotient(w, i, a, b);
  case SHL:
  case SHR:
    return shifted(w, i, a, b);
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    return compared(w, i, a, b);
  case CAST:
    return converted(w, i, a);
  case NOT:
    return t_make(t, T_XOR, a, t_constant(t, 1));
  case BAND:
    r = t_make(t, T_AND, a, b);
    if (r && !sign)
      learn(w, BAND, r, a, b);
    return r;
  case BOR:
    return t_make(t, T_OR, a, b);
  case BXOR:
    return t_make(t, T_XOR, a, b);
  case BNOT:
    r = t_make(t, T_NOT, a, 0);
    return narrow && !sign ? t_extend(t, r, type_bytes(i->type), false) : r;
  case NEG:
    r = t_make(t, T_NEG, a, 0);
    if (narrow)
      return fits(w, r, i->type, 401, i->at) ? r : 0;
    return guard(w, t_is(t, IS_SUB_OVER, t_constant(t, 0), a), 401, i->at) ? r
                                                                           : 0;
  case WADD:
  case WSUB:
  case WMUL:
    r = t_make(t, i->op == WADD ? T_ADD : i->op == WSUB ? T_SUB : T_MUL, a, b);
    return narrow ? t_extend(t, r, type_bytes(i->type), sign) : r;
  default:
    return 0;
  }
}
/* Whether an operation that copies would leave an owner in two places. */
static bool duplicates(const Witness *w, const Inst *i) {
  switch (i->op) {
  case LOAD:
  case FIELD:
  case INSERT:
  case EXTRACT:
    return owner_type(w, i->type);
  case STORE:
    return owner_type(w, i->elem);
  default:
    return false;
  }
}
bool follow(Witness *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  uint32_t v = value_at(w, at), slot;
  unsigned n;
  Term x;
  if (duplicates(w, i))
    return refuse(w, "an owner is copied");
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case SIZE_OF:
  case ALIGN_OF:
    return true;
  /* What did not reach the block leaves nothing known where it is copied to,
     and that matters only if something uses the copy. */
  case LOAD:
    slot = w->slot[i->target - w->f->slot];
    n = count_of(w, i->type);
    for (unsigned k = 0; k < n; k++)
      w->value[v + k] = w->value[slot + k];
    return true;
  case STORE:
    slot = w->slot[i->target - w->f->slot];
    n = count_of(w, i->elem);
    for (unsigned k = 0; k < n; k++)
      set_value(w, slot + k, part_of(w, i->arg[0], k));
    return true;
  case CALL:
    if (omits(w, i, OMIT_CALL))
      return spared(w, i) ||
             refuse(w, "a call is left out that gives more than a constant");
    return called(w, i, at);
  default:
    if ((i->op > CALL && i->op < BAND) || i->op >= MAKE)
      return follow_storage(w, at);
    x = result(w, i);
    set_value(w, v, x);
    return x || refuse(w, "an operation is outside what the witness knows");
  }
}
/* The code goes on to one block, by a jump or because it comes next. */
static bool proceed(Witness *w, unsigned block, Term taken) {
  Event e = next_event(w);
  uint32_t start = start_of(w, block);
  if (e.kind == E_REFUSED)
    return false;
  if (!(e.kind == E_END && start == w->end) &&
      !(e.kind == E_JUMP && e.to == start && w->at == w->end))
    return refuse(w, "a block does not lead where it must");
  return reaches(w, block, taken) && keeps(w, block);
}
bool conclude(Witness *w, const Block *b) {
  Terms *t = &w->terms;
  if (b->term == JUMP)
    return proceed(w, b->to, 0);
  if (b->term == RETURN) {
    Event e = next_event(w);
    if (e.kind == E_REFUSED)
      return false;
    if (e.kind != E_LEAVE)
      return refuse(w, "a return is missing");
    if (reference(w->f->returns) && w->f->returns != HEAP)
      return refuse(w, "a function returns storage that it borrows");
    if (w->f->returns != UNIT) {
      unsigned n = count_of(w, w->f->returns);
      for (unsigned k = 0; k < n; k++) {
        Term x = known_part(w, b->value, k);
        if (!x || handed(w, k) != x)
          return refuse(w, "the result is not what the function returns");
      }
      if (owner_type(w, w->f->returns))
        give_up(w, b->value);
    }
    return keeps_nothing(w) && epilogue(w);
  }
  Term chosen = known(w, b->value);
  if (!chosen)
    return false;
  uint64_t constant;
  if (written(w, b->value, &constant))
    return proceed(w, constant ? b->to : b->other, 0);
  if (b->to == b->other)
    return proceed(w, b->to, 0);
  chosen = t_truth(t, chosen);
  /* A check that cannot fail may still stand before the branch. */
  Term other = t_not(t, chosen);
  Event e;
  do
    e = step_machine(w);
  while (e.kind == E_BRANCH && t_never(t, e.when) &&
         !(e.when == chosen && e.to == start_of(w, b->to)) &&
         !(e.when == other && e.to == start_of(w, b->other)));
  if (e.kind == E_REFUSED)
    return false;
  bool straight = e.when == chosen;
  unsigned there = straight ? b->to : b->other;
  if (e.kind != E_BRANCH || (!straight && e.when != other) ||
      e.to != start_of(w, there))
    return refuse(w, "a branch tests or reaches something else");
  return reaches(w, there, straight ? chosen : other) && keeps(w, there) &&
         proceed(w, straight ? b->other : b->to, straight ? other : chosen);
}
