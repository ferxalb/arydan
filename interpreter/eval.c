#include "ir/internal.h"
typedef struct {
  const IR *p;
  Error *e;
  uint64_t fuel, v[OPS], s[SLOTS];
} Machine;
static bool stop(Machine *m, unsigned code, Span at, const char *message) {
  *m->e = (Error){code, at, message};
  return false;
}
static bool spend(Machine *m, Span at) {
  if (!m->fuel)
    return stop(m, 3, at, "interpreter fuel budget exhausted");
  m->fuel--;
  return true;
}
/* Calls form a DAG, so a function never re-enters and each owns a disjoint
   register and slot interval. */
static bool call(Machine *m, unsigned k, uint64_t *result) {
  const IR *p = m->p;
  uint64_t *v = m->v;
  unsigned next = p->f[k].block;
  for (;;) {
    const Block *b = &p->blocks[next];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == PARAM)
        continue;
      if (!spend(m, i->at))
        return false;
      uint64_t x = 0, y = 0;
      if (i->op >= ADD && i->op <= GE) {
        x = v[i->arg[0]];
        y = v[i->arg[1]];
      }
      switch (i->op) {
      case CONSTANT:
        v[j] = i->value;
        break;
      case ADD:
        if (x > UINT64_MAX - y)
          return stop(m, 401, i->at, "u64 addition overflow");
        v[j] = x + y;
        break;
      case SUB:
        if (x < y)
          return stop(m, 401, i->at, "u64 subtraction underflow");
        v[j] = x - y;
        break;
      case MUL:
        if (y && x > UINT64_MAX / y)
          return stop(m, 401, i->at, "u64 multiplication overflow");
        v[j] = x * y;
        break;
      case DIV:
        if (!y)
          return stop(m, 402, i->at, "u64 division by zero");
        v[j] = x / y;
        break;
      case REM:
        if (!y)
          return stop(m, 402, i->at, "u64 remainder by zero");
        v[j] = x % y;
        break;
      case EQ:
        v[j] = x == y;
        break;
      case NE:
        v[j] = x != y;
        break;
      case LT:
        v[j] = x < y;
        break;
      case LE:
        v[j] = x <= y;
        break;
      case GT:
        v[j] = x > y;
        break;
      case GE:
        v[j] = x >= y;
        break;
      case NOT:
        v[j] = !v[i->arg[0]];
        break;
      case LOAD:
        v[j] = m->s[i->target];
        break;
      case STORE:
        m->s[i->target] = v[i->arg[0]];
        break;
      case CALL: {
        const Function *g = &p->f[i->target];
        for (unsigned a = 0; a < i->n; a++)
          v[g->first + a] = v[i->arg[a]];
        if (!call(m, i->target, &v[j]))
          return false;
        break;
      }
      default:
        return stop(m, 301, i->at, "invalid instruction");
      }
    }
    if (!spend(m, b->at))
      return false;
    switch (b->term) {
    case JUMP:
      next = b->to;
      break;
    case BRANCH:
      next = v[b->value] ? b->to : b->other;
      break;
    case RETURN:
      *result = v[b->value];
      return true;
    default:
      return stop(m, 301, b->at, "invalid terminator");
    }
  }
}
bool evaluate_fuel(const Program *program, uint64_t fuel, uint64_t *result,
                   Error *e) {
  Machine m;
  m.p = &program->ir;
  m.e = e;
  m.fuel = fuel;
  return call(&m, m.p->main_id, result);
}
bool evaluate(const Program *p, uint64_t *result, Error *e) {
  return evaluate_fuel(p, FUEL, result, e);
}
