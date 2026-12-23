#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
static bool inside(Span s, unsigned n) { return s.start < s.end && s.end <= n; }
static bool typed(unsigned t) { return t == U64 || t == BOOL; }
/* A register of this function holding a value of this type. */
static bool reg(const IR *p, const Function *f, unsigned r, unsigned type) {
  return r >= f->first && r < f->end && p->ins[r].type == type;
}
static bool slot(const Function *f, unsigned s) {
  return s >= f->slot && s < f->slot_end;
}
static bool instruction(const IR *p, const Function *f, unsigned k,
                        const Inst *i) {
  unsigned in = U64, out = U64, count = 2;
  switch (i->op) {
  case PARAM:
    return !i->n && typed(i->type);
  case CONSTANT:
    return !i->n && typed(i->type) && (i->type != BOOL || i->value <= 1);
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
    return false;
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
static void define(uint64_t *set, const IR *p, unsigned j) {
  if (p->ins[j].op == STORE)
    add(set, OPS + p->ins[j].target);
  else
    add(set, j);
}
/* Meet the facts leaving a predecessor into a block's entry facts. */
static bool meet(uint64_t *in, bool *reached, const uint64_t *out) {
  bool changed = !*reached;
  for (unsigned w = 0; w < FACTS; w++) {
    uint64_t next = *reached ? in[w] & out[w] : out[w];
    changed = changed || next != in[w];
    in[w] = next;
  }
  *reached = true;
  return changed;
}
/* Every block is reachable and every use follows a definition on all paths.
   Structure and target ranges must already be checked. */
static bool flow(const IR *p, const Function *f, uint64_t *scratch) {
  unsigned n = f->block_end - f->block;
  bool reached[BLOCKS] = {true}, changed = true;
  memset(scratch, 0, (size_t)n * FACTS * sizeof *scratch);
  while (changed) {
    changed = false;
    for (unsigned x = 0; x < n; x++) {
      if (!reached[x])
        continue;
      const Block *b = &p->blocks[f->block + x];
      uint64_t out[FACTS];
      memcpy(out, scratch + (size_t)x * FACTS, sizeof out);
      for (unsigned j = b->first; j < b->end; j++)
        define(out, p, j);
      unsigned next[2] = {b->to, b->other};
      unsigned edges = b->term == BRANCH ? 2 : b->term == JUMP ? 1 : 0;
      for (unsigned e = 0; e < edges; e++) {
        unsigned y = next[e] - f->block;
        if (meet(scratch + (size_t)y * FACTS, &reached[y], out))
          changed = true;
      }
    }
  }
  for (unsigned x = 0; x < n; x++) {
    if (!reached[x])
      return false;
    const Block *b = &p->blocks[f->block + x];
    uint64_t *live = scratch + (size_t)x * FACTS;
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == LOAD) {
        if (!has(live, OPS + i->target))
          return false;
      } else if (i->op != PARAM && i->op != CONSTANT) {
        for (unsigned a = 0; a < i->n; a++)
          if (!has(live, i->arg[a]))
            return false;
      }
      define(live, p, j);
    }
    if (b->term != JUMP && !has(live, b->value))
      return false;
  }
  return true;
}
bool validate_with(const IR *p, uint64_t *scratch) {
  unsigned cost[FUNCS], next = 0, block = 0, cell = 0;
  if (p->bytes > BYTES || p->nf > FUNCS || p->main_id >= p->nf ||
      p->count > OPS || p->nb > BLOCKS || p->ns > SLOTS || !p->terms ||
      p->terms > TERMS || p->f[p->main_id].arity ||
      p->f[p->main_id].returns != U64)
    return false;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!inside(f->name, p->bytes) || resolve(p, f->symbol) != (int)k ||
        !typed(f->returns) || f->first != next || f->end < next ||
        f->end > p->count || f->block != block || f->block_end <= block ||
        f->block_end > p->nb || f->slot != cell || f->slot_end < cell ||
        f->slot_end > p->ns || f->arity > ARGS ||
        f->arity > p->blocks[block].end - next)
      return false;
    for (; cell < f->slot_end; cell++)
      if (!typed(p->slots[cell]))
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
            !instruction(p, f, k, i))
          return false;
        if (i->op == CALL)
          cost[k] += cost[i->target];
        if (++cost[k] > WORK)
          return false;
      }
      if (!terminator(p, f, b))
        return false;
    }
    if (next != f->end || !flow(p, f, scratch))
      return false;
  }
  return next == p->count && block == p->nb && cell == p->ns;
}
bool validate(const IR *p) {
  uint64_t *scratch = calloc((size_t)BLOCKS * FACTS, sizeof *scratch);
  bool ok = scratch && validate_with(p, scratch);
  free(scratch);
  return ok;
}
