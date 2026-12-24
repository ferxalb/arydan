/* What EryIR says, in terms, and the comparison with what the code does. This
   is the witness's own account of each operation. Nothing is asked of the code
   but the same traps in the same order, the same calls and the same results. */
#include "backend/check/witness.h"
static Term fixed(Witness *w, const Inst *i) {
  Shape s;
  switch (i->op) {
  case CONSTANT:
    return t_constant(&w->terms, i->value);
  case SIZE_OF:
  case ALIGN_OF:
    s = shape_of(w->p, w->layout, i->target);
    return t_constant(&w->terms, i->op == SIZE_OF ? s.size : s.align);
  default:
    return 0;
  }
}
/* The term of a register, or 0 if nothing is known of it here. */
static Term look(Witness *w, unsigned reg) {
  /* A constant is the same everywhere and needs no place. */
  Term x = fixed(w, &w->p->ins[reg]);
  const Cell *cell = &w->value[reg - w->f->first];
  return x ? x : cell->stamp == w->stamp ? cell->term : 0;
}
Term known(Witness *w, unsigned reg) {
  Term x = look(w, reg);
  if (!x)
    refuse(w, "a value is used that did not reach its block");
  return x;
}
/* The next thing the code does is leave for this trap if the condition holds,
   and only then. */
static bool guard(Witness *w, Term bad, unsigned code, Span at) {
  if (!bad)
    return refuse(w, "a condition has no term");
  Event e = step_machine(w);
  if (e.kind == E_REFUSED)
    return false;
  if (e.kind != E_BRANCH || e.when != bad)
    return refuse(w, "a check is missing or tests something else");
  return traps(w, e.to, code, at);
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
  Term x = fixed(w, &w->p->ins[reg]);
  *v = x ? w->terms.node[x].value : 0;
  return x;
}
/* + - * of any integer type, checked. */
static Term sum(Witness *w, const Inst *i, Term a, Term b) {
  Terms *t = &w->terms;
  Term r = t_make(t, i->op == ADD ? T_ADD : i->op == SUB ? T_SUB : T_MUL, a, b);
  if (type_bytes(i->type) < 8)
    return fits(w, r, i->type, 401, i->at) ? r : 0;
  bool sign = is_signed(i->type);
  Condition over = i->op == ADD   ? sign ? IS_ADD_OVER : IS_CARRY
                   : i->op == SUB ? sign ? IS_SUB_OVER : IS_BELOW
                   : sign         ? IS_MUL_OVER
                                  : IS_HIGH;
  return guard(w, t_is(t, over, a, b), 401, i->at) ? r : 0;
}
static Term quotient(Witness *w, const Inst *i, Term a, Term b) {
  Terms *t = &w->terms;
  bool sign = is_signed(i->type), whole = i->op == DIV;
  uint64_t divisor;
  bool constant = written(w, i->arg[1], &divisor);
  uint64_t least = 0 - type_sign(i->type);
  if ((!constant || !divisor) &&
      !guard(w, t_is(t, IS_EQUAL, b, t_constant(t, 0)), 402, i->at))
    return 0;
  if (sign && (!constant || divisor == UINT64_MAX)) {
    /* a is the least value and b is -1: both terms below are 0. */
    Term first = t_make(t, T_XOR, t_constant(t, least), a),
         second = t_make(t, T_NOT, b, 0);
    Term both = t_make(t, T_OR, first, second);
    if (!guard(w, t_is(t, IS_EQUAL, both, t_constant(t, 0)), 401, i->at))
      return 0;
  }
  Term q = t_make(t, sign ? T_SDIV : T_UDIV, a, b);
  if (!q)
    return 0;
  /* From here on the division cannot fault. The values of a narrow type never
     reach the one quotient that 64 bits do not hold. */
  t->node[q].divides = true;
  return whole ? q : t_make(t, sign ? T_SREM : T_UREM, a, b);
}
static Term shifted(Witness *w, const Inst *i, Term a, Term n) {
  Terms *t = &w->terms;
  bool sign = is_signed(i->type);
  unsigned bits = 8 * type_bytes(i->type);
  uint64_t count;
  if ((!written(w, i->arg[1], &count) || count >= bits) &&
      !guard(w, t_not(t, t_is(t, IS_BELOW, n, t_constant(t, bits))), 408,
             i->at))
    return 0;
  if (i->op == SHR)
    return t_make(t, sign ? T_SAR : T_SHR, a, n);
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
static bool called(Witness *w, const Inst *i, unsigned at) {
  Event e = step_machine(w);
  if (e.kind == E_REFUSED)
    return false;
  if (e.kind != E_CALL || e.to != i->target)
    return refuse(w, "a call is missing or goes elsewhere");
  for (unsigned n = 0; n < i->n; n++) {
    Term x = known(w, i->arg[n]);
    if (!x || passed(w, n) != x)
      return refuse(w, "an argument is not where it belongs");
  }
  Term result = i->type == UNIT ? 0 : t_name(&w->terms, NAME_RESULT, at);
  returned(w, i->n, result);
  w->value[at - w->f->first] = (Cell){result, w->stamp};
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
    return t_make(t, T_AND, a, b);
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
bool follow(Witness *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  const Function *f = w->f;
  unsigned registers = f->end - f->first;
  Term x;
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case SIZE_OF:
  case ALIGN_OF:
    return true;
  /* What did not reach the block leaves nothing known where it is copied to,
     and that matters only if something uses the copy. */
  case LOAD:
    w->value[at - f->first] = w->value[registers + i->target - f->slot];
    return true;
  case STORE:
    x = look(w, i->arg[0]);
    w->value[registers + i->target - f->slot] = (Cell){x, w->stamp};
    return true;
  case CALL:
    return called(w, i, at);
  default:
    x = result(w, i);
    w->value[at - f->first] = (Cell){x, w->stamp};
    return x || refuse(w, "an operation is outside what the witness knows");
  }
}
/* The code goes on to one block, by a jump or because it comes next. */
static bool proceed(Witness *w, unsigned block) {
  Event e = step_machine(w);
  uint32_t start = w->c->block[block - w->f->block];
  if (e.kind == E_REFUSED)
    return false;
  if (!(e.kind == E_END && start == w->end) &&
      !(e.kind == E_JUMP && e.to == start && w->at == w->end))
    return refuse(w, "a block does not lead where it must");
  return reaches(w, block);
}
bool conclude(Witness *w, const Block *b) {
  Terms *t = &w->terms;
  if (b->term == JUMP)
    return proceed(w, b->to);
  if (b->term == RETURN) {
    Event e = step_machine(w);
    if (e.kind == E_REFUSED)
      return false;
    if (e.kind != E_LEAVE)
      return refuse(w, "a return is missing");
    if (w->f->returns != UNIT) {
      Term x = known(w, b->value);
      if (!x || w->reg[R_AX] != x)
        return refuse(w, "the result is not what the function returns");
    }
    return epilogue(w);
  }
  Term chosen = known(w, b->value);
  if (!chosen)
    return false;
  uint64_t constant;
  if (written(w, b->value, &constant))
    return proceed(w, constant ? b->to : b->other);
  if (b->to == b->other)
    return proceed(w, b->to);
  chosen = t_truth(t, chosen);
  Event e = step_machine(w);
  if (e.kind == E_REFUSED)
    return false;
  bool straight = e.when == chosen;
  unsigned there = straight ? b->to : b->other;
  if (e.kind != E_BRANCH || (!straight && e.when != t_not(t, chosen)) ||
      e.to != w->c->block[there - w->f->block])
    return refuse(w, "a branch tests or reaches something else");
  return reaches(w, there) && proceed(w, straight ? b->other : b->to);
}
