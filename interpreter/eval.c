#include "ir/internal.h"
// The DAG prevents re-entry. Each function owns a disjoint register interval.
static bool call(const IR *p, unsigned k, uint64_t *v, Error *e) {
  const Function *f = &p->f[k];
  for (unsigned j = f->first + f->arity; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    switch (i->op) {
    case CONST64:
      v[j] = i->value;
      break;
    case ADD: {
      uint64_t a = v[i->arg[0]], b = v[i->arg[1]];
      if (a > UINT64_MAX - b) {
        *e = (Error){401, i->at, "u64 addition overflow"};
        return false;
      }
      v[j] = a + b;
      break;
    }
    case CALL: {
      const Function *g = &p->f[i->target];
      for (unsigned x = 0; x < i->n; x++)
        v[g->first + x] = v[i->arg[x]];
      if (!call(p, i->target, v, e))
        return false;
      v[j] = v[g->result];
      break;
    }
    default:
      *e = (Error){301, i->at, "invalid instruction"};
      return false;
    }
  }
  return true;
}
bool evaluate(const Program *p, uint64_t *result, Error *e) {
  uint64_t v[OPS];
  if (!call(&p->ir, p->ir.main_id, v, e))
    return false;
  *result = v[p->ir.f[p->ir.main_id].result];
  return true;
}
