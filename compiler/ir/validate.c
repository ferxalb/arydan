#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
static bool inside(Span s, unsigned n) { return s.start < s.end && s.end <= n; }
static bool scalar(unsigned t) { return t == U64 || t == BOOL; }
static bool reference(unsigned t) { return t == OWN || t == VIEW; }
static bool local(const Function *f, unsigned r) {
  return r >= f->first && r < f->end;
}
/* A register of this function holding a value of this type. */
static bool reg(const IR *p, const Function *f, unsigned r, unsigned type) {
  return local(f, r) && p->ins[r].type == type;
}
/* Storage operands must also come earlier, so their origin is known when a
   later instruction is classified. */
static bool storage(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && reference(p->ins[r].type);
}
static bool owned(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && p->ins[r].type == OWN;
}
static bool slot(const Function *f, unsigned s) {
  return s >= f->slot && s < f->slot_end;
}
static bool region(const IR *p, unsigned id) { return id && id <= p->nr; }
static bool memory(const IR *p, const Function *f, unsigned at, const Inst *i) {
  switch (i->op) {
  case REGION_ENTER:
  case REGION_EXIT:
    return !i->n && !i->type && region(p, i->target);
  case ALLOC:
    return i->n == 1 && i->type == OWN && region(p, i->target) &&
           reg(p, f, i->arg[0], U64);
  case ARRAY:
    return !i->n && i->type == OWN && i->value <= ARRAY_CELLS;
  case COPY:
    return i->n == 1 && i->type == OWN && owned(p, f, i->arg[0], at) &&
           (p->ins[i->arg[0]].op == ARRAY || p->ins[i->arg[0]].op == COPY);
  case LEN:
    return i->n == 1 && i->type == U64 && storage(p, f, i->arg[0], at);
  case INDEX:
    return i->n == 2 && i->type == U64 && storage(p, f, i->arg[0], at) &&
           reg(p, f, i->arg[1], U64);
  case SET:
    return i->n == 3 && !i->type && owned(p, f, i->arg[0], at) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case SLICE:
    return i->n == 3 && i->type == VIEW && storage(p, f, i->arg[0], at) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  default:
    return false;
  }
}
static bool instruction(const IR *p, const Function *f, unsigned k, unsigned at,
                        const Inst *i) {
  unsigned in = U64, out = U64, count = 2;
  switch (i->op) {
  case PARAM:
    return !i->n && (scalar(i->type) || i->type == VIEW);
  case CONSTANT:
    return !i->n && scalar(i->type) && (i->type != BOOL || i->value <= 1);
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
    if (i->at.end - i->at.start != 1)
      return false;
    break;
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    out = BOOL;
    break;
  case NOT:
    in = out = BOOL;
    count = 1;
    break;
  case LOAD:
    return !i->n && slot(f, i->target) && i->type == p->slots[i->target];
  case STORE:
    return i->n == 1 && !i->type && slot(f, i->target) &&
           reg(p, f, i->arg[0], p->slots[i->target]);
  case CALL: {
    if (i->target >= k)
      return false;
    const Function *g = &p->f[i->target];
    if (i->n != g->arity || i->type != g->returns)
      return false;
    for (unsigned j = 0; j < i->n; j++)
      if (!reg(p, f, i->arg[j], p->ins[g->first + j].type))
        return false;
    return true;
  }
  default:
    return memory(p, f, at, i);
  }
  if (i->n != count || i->type != out)
    return false;
  for (unsigned j = 0; j < count; j++)
    if (!reg(p, f, i->arg[j], in))
      return false;
  return true;
}
static bool target(const Function *f, unsigned b) {
  return b > f->block && b < f->block_end;
}
static bool terminator(const IR *p, const Function *f, const Block *b) {
  switch (b->term) {
  case JUMP:
    return target(f, b->to);
  case BRANCH:
    return reg(p, f, b->value, BOOL) && target(f, b->to) && target(f, b->other);
  case RETURN:
    return reg(p, f, b->value, f->returns);
  default:
    return false;
  }
}
static bool has(const uint64_t *set, unsigned bit) {
  return (set[bit / 64] >> (bit % 64)) & 1;
}
static void add(uint64_t *set, unsigned bit) {
  set[bit / 64] |= UINT64_C(1) << (bit % 64);
}
static void drop(uint64_t *set, unsigned bit) {
  set[bit / 64] &= ~(UINT64_C(1) << (bit % 64));
}
/* Where each storage register comes from, fixed by the instruction order. */
typedef struct {
  const IR *p;
  const Function *f;
  uint16_t root[OPS]; /* the owner, or the parameter, a register reads */
  uint16_t refs[OPS]; /* every storage register of the function */
  uint16_t home[OPS]; /* by root: its region, or 0 for the activation */
  uint16_t parent[REGIONS + 1];
  unsigned nrefs;
} Origins;
static void origins(Origins *o) {
  const IR *p = o->p;
  o->nrefs = 0;
  for (unsigned j = o->f->first; j < o->f->end; j++) {
    const Inst *i = &p->ins[j];
    if (!reference(i->type))
      continue;
    o->refs[o->nrefs++] = (uint16_t)j;
    o->root[j] = i->op == SLICE ? o->root[i->arg[0]] : (uint16_t)j;
    o->home[j] = i->op == ALLOC ? i->target : 0;
  }
}
/* A write to an owner makes every other view of it unusable until remade. */
static void written(const Origins *o, uint64_t *stale, unsigned owner) {
  for (unsigned x = 0; x < o->nrefs; x++) {
    unsigned r = o->refs[x];
    if (o->p->ins[r].type == VIEW && o->root[r] == owner)
      add(stale, r);
  }
}
/* Applies one instruction to the facts and the innermost open region. */
static bool step(Origins *o, uint64_t *set, uint16_t *open, unsigned j) {
  const Inst *i = &o->p->ins[j];
  uint64_t *stale = set + FACTS;
  switch (i->op) {
  case STORE:
    add(set, OPS + i->target);
    return true;
  case REGION_ENTER:
    o->parent[i->target] = *open;
    *open = i->target;
    return true;
  case REGION_EXIT:
    if (*open != i->target)
      return false;
    *open = o->parent[i->target];
    for (unsigned x = 0; x < o->nrefs; x++)
      if (o->home[o->root[o->refs[x]]] == i->target)
        drop(set, o->refs[x]);
    return true;
  case ALLOC:
    if (*open != i->target)
      return false;
    written(o, stale, j);
    break;
  case ARRAY:
  case COPY:
    written(o, stale, j);
    break;
  case SET:
    written(o, stale, i->arg[0]);
    break;
  case SLICE:
    drop(stale, j);
    break;
  default:
    break;
  }
  add(set, j);
  return true;
}
/* Meet the facts leaving a predecessor into a block's entry facts. */
static bool meet(uint64_t *in, bool *reached, const uint64_t *out) {
  bool changed = !*reached;
  for (unsigned w = 0; w < FLOW; w++) {
    uint64_t next = !*reached   ? out[w]
                    : w < FACTS ? in[w] & out[w]
                                : in[w] | out[w];
    changed = changed || next != in[w];
    in[w] = next;
  }
  *reached = true;
  return changed;
}
static bool usable(const Origins *o, const uint64_t *live, unsigned r) {
  return has(live, r) && (o->p->ins[r].type != VIEW || !has(live + FACTS, r));
}
/* Every block is reachable, every use follows a definition on all paths into
   storage that is still live, and each block has one region state. Structure
   and target ranges must already be checked. */
static bool flow(Origins *o, uint64_t *scratch) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block;
  bool reached[BLOCKS] = {true}, changed = true;
  uint16_t open[BLOCKS] = {0};
  origins(o);
  memset(scratch, 0, (size_t)n * FLOW * sizeof *scratch);
  while (changed) {
    changed = false;
    for (unsigned x = 0; x < n; x++) {
      if (!reached[x])
        continue;
      const Block *b = &p->blocks[f->block + x];
      uint64_t out[FLOW];
      uint16_t state = open[x];
      memcpy(out, scratch + (size_t)x * FLOW, sizeof out);
      for (unsigned j = b->first; j < b->end; j++)
        if (!step(o, out, &state, j))
          return false;
      if (b->term == RETURN && state)
        return false;
      unsigned next[2] = {b->to, b->other};
      unsigned edges = b->term == BRANCH ? 2 : b->term == JUMP ? 1 : 0;
      for (unsigned e = 0; e < edges; e++) {
        unsigned y = next[e] - f->block;
        if (reached[y] && open[y] != state)
          return false;
        open[y] = state;
        if (meet(scratch + (size_t)y * FLOW, &reached[y], out))
          changed = true;
      }
    }
  }
  for (unsigned x = 0; x < n; x++) {
    if (!reached[x])
      return false;
    const Block *b = &p->blocks[f->block + x];
    uint64_t *live = scratch + (size_t)x * FLOW;
    uint16_t state = open[x];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == LOAD) {
        if (!has(live, OPS + i->target))
          return false;
      } else {
        /* n is zero wherever the union holds a value instead. */
        for (unsigned a = 0; a < i->n; a++)
          if (!usable(o, live, i->arg[a]))
            return false;
      }
      if (!step(o, live, &state, j))
        return false;
    }
    if (b->term != JUMP && !has(live, b->value))
      return false;
  }
  return true;
}
/* Elements in the fixed array an ARRAY or COPY makes. COPY operands are
   strictly earlier, so the walk ends. */
static uint64_t extent(const IR *p, const Inst *i) {
  while (i->op == COPY)
    i = &p->ins[i->arg[0]];
  return i->value;
}
static bool check(const IR *p, Origins *o, uint64_t *scratch) {
  unsigned cost[FUNCS], next = 0, block = 0, cell = 0;
  uint64_t elements = 0;
  bool entered[REGIONS + 1] = {false};
  if (p->bytes > BYTES || p->nf > FUNCS || p->main_id >= p->nf ||
      p->count > OPS || p->nb > BLOCKS || p->ns > SLOTS || p->nr > REGIONS ||
      !p->terms || p->terms > TERMS || p->f[p->main_id].arity ||
      p->f[p->main_id].returns != U64)
    return false;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!inside(f->name, p->bytes) || resolve(p, f->symbol) != (int)k ||
        !scalar(f->returns) || f->first != next || f->end < next ||
        f->end > p->count || f->block != block || f->block_end <= block ||
        f->block_end > p->nb || f->slot != cell || f->slot_end < cell ||
        f->slot_end > p->ns || f->arity > ARGS ||
        f->arity > p->blocks[block].end - next)
      return false;
    for (; cell < f->slot_end; cell++)
      if (!scalar(p->slots[cell]))
        return false;
    cost[k] = 1;
    for (; block < f->block_end; block++) {
      const Block *b = &p->blocks[block];
      if (!inside(b->at, p->bytes) || b->first != next || b->end < next ||
          b->end > f->end)
        return false;
      for (; next < b->end; next++) {
        const Inst *i = &p->ins[next];
        if (i->n > ARGS || !inside(i->at, p->bytes) ||
            (i->op == PARAM) != (next - f->first < f->arity) ||
            !instruction(p, f, k, next, i))
          return false;
        if (i->op == CALL)
          cost[k] += cost[i->target];
        if (i->op == ARRAY || i->op == COPY) {
          elements += extent(p, i);
          if (elements > ARRAY_CELLS)
            return false;
        }
        if (i->op == REGION_ENTER) {
          if (entered[i->target])
            return false;
          entered[i->target] = true;
        }
        if (++cost[k] > WORK)
          return false;
      }
      if (!terminator(p, f, b))
        return false;
    }
    o->f = f;
    if (next != f->end || !flow(o, scratch))
      return false;
  }
  for (unsigned r = 1; r <= p->nr; r++)
    if (!entered[r])
      return false;
  return next == p->count && block == p->nb && cell == p->ns;
}
bool validate_with(const IR *p, uint64_t *scratch) {
  Origins *o = calloc(1, sizeof *o);
  if (!o)
    return false;
  o->p = p;
  bool ok = check(p, o, scratch);
  free(o);
  return ok;
}
bool validate(const IR *p) {
  uint64_t *scratch = calloc((size_t)BLOCKS * FLOW, sizeof *scratch);
  bool ok = scratch && validate_with(p, scratch);
  free(scratch);
  return ok;
}
