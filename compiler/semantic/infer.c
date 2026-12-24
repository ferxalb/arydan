/* Monomorphic inference by unification over a fixed set of variables. A
   constraint costs one or two finds, and elaborate one pass over the IR. */
#include "semantic/infer.h"
#define CANDIDATES UINT32_C(0x80000000)
uint16_t term_of(unsigned function, unsigned position) {
  return (uint16_t)(OPEN + function * POSITIONS + position);
}
unsigned backed_by(unsigned type) {
  return type == U64   ? ENUM_U64
         : type == U8  ? ENUM_U8
         : type == U16 ? ENUM_U16
         : type == U32 ? ENUM_U32
                       : 0;
}
unsigned set_of(const Types *t, unsigned type) {
  if (type == VIEW || is_primitive(type))
    return 1u << type;
  if (type == HEAP)
    return BUFFERED;
  const Type *d = declared(t->ir, type);
  return !d                                   ? 0
         : d->kind == ENUM                    ? backed_by(d->backing)
         : buffers_in(t->ir, t->layout, type) ? OWNING
                                              : RECORD;
}
/* What a representative with these candidates holds: a type if just one is
   left. A class of declared types is not one candidate, even if the file has
   declared only one of them. */
static uint32_t narrowed(unsigned set) {
  if (!(set & (set - 1)) && set & (PRIMITIVE | WINDOW))
    for (unsigned t = U64; t < PRIMITIVES; t++)
      if (set == 1u << t)
        return t;
  return set == BUFFERED ? HEAP : CANDIDATES | set;
}
uint16_t variable(Types *t, unsigned function, unsigned position,
                  unsigned candidates) {
  uint16_t term = term_of(function, position);
  t->cell[term - OPEN] = CANDIDATES | candidates;
  t->used = true;
  return term;
}
uint16_t settle(Types *t, uint16_t term) {
  while (term >= OPEN) {
    uint32_t *cell = &t->cell[term - OPEN];
    if (*cell & CANDIDATES)
      break;
    if (*cell >= OPEN && !(t->cell[*cell - OPEN] & CANDIDATES))
      *cell = t->cell[*cell - OPEN];
    term = (uint16_t)*cell;
  }
  return term;
}
unsigned char decided(Types *t, uint16_t term) {
  term = settle(t, term);
  return term < OPEN ? (unsigned char)term : 0;
}
static unsigned candidates_of(const Types *t, uint16_t settled) {
  return settled < OPEN ? set_of(t, settled)
                        : t->cell[settled - OPEN] & ~CANDIDATES;
}
bool possible(Types *t, uint16_t term, unsigned candidates) {
  return candidates_of(t, settle(t, term)) & candidates;
}
bool owns(Types *t, uint16_t term) {
  unsigned set = candidates_of(t, settle(t, term));
  return set && !(set & ~(unsigned)OWNED);
}
bool constrain(Types *t, uint16_t term, unsigned candidates) {
  term = settle(t, term);
  unsigned left = candidates_of(t, term) & candidates;
  if (left && term >= OPEN)
    t->cell[term - OPEN] = narrowed(left);
  return left;
}
bool unify(Types *t, uint16_t a, uint16_t b) {
  a = settle(t, a);
  b = settle(t, b);
  if (a == b)
    return true;
  /* The earlier declaration represents both, and a type represents any. */
  uint16_t first = a < b ? a : b, second = a < b ? b : a;
  unsigned left = candidates_of(t, a) & candidates_of(t, b);
  if (!left || second < OPEN)
    return false;
  if (first >= OPEN)
    t->cell[first - OPEN] = narrowed(left);
  t->cell[second - OPEN] = first;
  return true;
}
/* An instruction's types follow from its operands, which are earlier. The first
   instruction to name a slot of open type stores its initial value, and the
   first to name an array of open element type stores its first element. */
static void complete(IR *p, Inst *i) {
  if (i->op == LOAD)
    i->type = p->slots[i->target];
  else if (i->op == CALL) {
    i->type = p->f[i->target].returns;
    i->elem = p->f[i->target].elem;
  }
  if (!i->n || i->op == CALL || i->op == MAKE)
    return;
  Inst *from = &p->ins[i->arg[0]];
  /* A buffer in a struct names its element type itself. */
  if (from->type >= TYPE_FIRST &&
      (i->op == INDEX || i->op == SET || i->op == SLICE || i->op == BORROW))
    return;
  switch (i->op) {
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
  case SHL:
  case SHR:
  case BAND:
  case BOR:
  case BXOR:
  case BNOT:
  case NEG:
  case WADD:
  case WSUB:
  case WMUL:
    i->type = from->type;
    break;
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
  case CAST:
    i->elem = from->type;
    break;
  case INDEX:
    i->type = from->elem;
    break;
  case SLICE:
  case BORROW:
  case COPY:
  case REFILL:
    i->elem = from->elem;
    break;
  case MOVE:
    i->type = from->type;
    i->elem = from->elem;
    break;
  case SET:
    if (!from->elem)
      from->elem = p->ins[i->arg[2]].type;
    i->elem = from->elem;
    break;
  case STORE:
    if (!p->slots[i->target])
      p->slots[i->target] = from->type;
    i->elem = p->slots[i->target];
    break;
  default:
    break;
  }
}
static bool windowed(const Inst *i) {
  return i->type == VIEW || i->type == LOAN || i->type == HEAP;
}
bool decide_signature(Types *t, IR *p, unsigned function, unsigned k,
                      Span *open) {
  Function *f = &p->f[function];
  for (unsigned x = 0; x < f->arity; x++) {
    Inst *i = &p->ins[f->first + x];
    if (!i->type)
      i->type = decided(t, term_of(k, x));
    if (!i->elem && windowed(i))
      i->elem = decided(t, term_of(k, ELEMENT + x));
    if (!i->type || (!i->elem && windowed(i))) {
      *open = i->at;
      return false;
    }
  }
  if ((!f->returns && !(f->returns = decided(t, term_of(k, RESULT)))) ||
      (f->returns == HEAP && !f->elem &&
       !(f->elem = decided(t, term_of(k, RESULT_ELEMENT))))) {
    *open = f->name;
    return false;
  }
  return true;
}
bool elaborate(Types *t, IR *p, const uint32_t *functions, unsigned n,
               Span *open) {
  if (!t->used)
    return true;
  for (unsigned k = 0; k < n; k++) {
    if (!decide_signature(t, p, functions[k], k, open))
      return false;
    const Function *f = &p->f[functions[k]];
    for (unsigned j = f->first + f->arity; j < f->end; j++)
      complete(p, &p->ins[j]);
  }
  return true;
}
