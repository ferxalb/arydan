#include "ir/internal.h"
static bool inside(Span s, unsigned n) { return s.start < s.end && s.end <= n; }
bool validate(const IR *p) {
  unsigned cost[FUNCS], next = 0;
  if (p->bytes > BYTES || p->nf > FUNCS || p->main_id >= p->nf ||
      p->f[p->main_id].arity || p->count > OPS || !p->terms || p->terms > TERMS)
    return false;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!inside(f->name, p->bytes) || resolve(p, f->symbol) != (int)k ||
        f->first != next || f->end > p->count || f->result < next ||
        f->result >= f->end || f->arity > ARGS || f->arity > f->end - next)
      return false;
    cost[k] = 1;
    for (; next < f->end; next++) {
      const Inst *i = &p->ins[next];
      if (i->type != U64 || !inside(i->at, p->bytes) ||
          (i->op == PARAM) != (next - f->first < f->arity))
        return false;
      switch (i->op) {
      case PARAM:
      case CONST64:
        if (i->n)
          return false;
        break;
      case ADD:
        if (i->n != 2 || i->at.end - i->at.start != 1)
          return false;
        break;
      case CALL:
        if (i->target >= k || i->n != p->f[i->target].arity)
          return false;
        cost[k] += cost[i->target];
        break;
      default:
        return false;
      }
      if (++cost[k] > WORK)
        return false;
      for (unsigned j = 0; j < i->n; j++)
        if (i->arg[j] < f->first || i->arg[j] >= next)
          return false;
    }
  }
  return next == p->count;
}
