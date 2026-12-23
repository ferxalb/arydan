#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
static bool inside(Span s, unsigned n) { return s.start < s.end && s.end <= n; }
static bool scalar(unsigned t) { return t == U64 || t == BOOL; }
static bool reference(unsigned t) { return t == OWN || t == VIEW || t == LOAN; }
/* Storage that can be written: an owner, or a parameter that is a loan. Loans
   made for a call are not named by anything but that call. */
static bool writable(const Inst *i) {
  return i->type == OWN || (i->type == LOAN && i->op == PARAM);
}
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
  return local(f, r) && r < k &&
         (p->ins[r].type == VIEW || writable(&p->ins[r]));
}
static bool written_to(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && writable(&p->ins[r]);
}
/* An argument has its parameter's type, except that a loan held by the caller
   may be shared for the call. */
static bool argument(const IR *p, const Function *f, unsigned r,
                     unsigned type) {
  return reg(p, f, r, type) ||
         (type == VIEW && reg(p, f, r, LOAN) && p->ins[r].op == PARAM);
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
    return i->n == 3 && !i->type && written_to(p, f, i->arg[0], at) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case SLICE:
    return i->n == 3 && i->type == VIEW && storage(p, f, i->arg[0], at) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case BORROW:
    return i->n == 3 && i->type == LOAN && written_to(p, f, i->arg[0], at) &&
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
    return !i->n && (scalar(i->type) || i->type == VIEW || i->type == LOAN);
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
      if (!argument(p, f, i->arg[j], p->ins[g->first + j].type))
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
enum { NONE = UINT16_MAX };
/* Validator workspace. The per-register arrays have one entry per instruction
   of the program and the per-block arrays one per block.

   A function's dataflow state is `facts` words (one bit per register, then one
   per slot, both counted from the function's first: defined and live on every
   path) followed by `stale` words (one bit per register: a window that may have
   seen a write since it was made). */
typedef struct {
  const IR *p;
  const Function *f;
  uint16_t *root; /* the owner or parameter whose storage a register names */
  uint16_t *view_head; /* by root: windows made from it, linked by view_next */
  uint16_t *view_next;
  uint16_t *region_next; /* the storage a region releases */
  uint16_t *extent;      /* elements of an ARRAY or COPY */
  uint16_t *open;        /* by block: the innermost region on entry */
  uint16_t *order;       /* blocks in reverse postorder */
  uint16_t *stack;       /* depth-first search */
  unsigned char *mark;   /* by block: visited, then pending or reached */
  uint16_t region_head[REGIONS + 1];
  uint16_t parent[REGIONS + 1];
  unsigned slots; /* bit of the function's first slot */
  unsigned facts, stale;
  bool loans; /* the function makes or passes on an exclusive loan */
} Flow;
/* Where each storage register comes from, fixed by the instruction order. */
static void origins(Flow *o) {
  const IR *p = o->p;
  const Function *f = o->f;
  bool views = false;
  o->loans = false;
  for (unsigned r = 0; r <= REGIONS; r++)
    o->region_head[r] = NONE;
  for (unsigned j = f->first; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    o->view_head[j] = NONE;
    if (!reference(i->type))
      continue;
    unsigned root = i->op == SLICE || i->op == BORROW ? o->root[i->arg[0]] : j;
    o->root[j] = (uint16_t)root;
    if (i->type != OWN && i->op != PARAM) {
      views = true;
      o->view_next[j] = o->view_head[root];
      o->view_head[root] = (uint16_t)j;
    }
    o->loans |= i->type == LOAN;
    /* A root comes first, so its own home is already decided. */
    const Inst *from = &p->ins[root];
    if (from->op == ALLOC && region(p, from->target)) {
      o->region_next[j] = o->region_head[from->target];
      o->region_head[from->target] = (uint16_t)j;
    }
  }
  unsigned registers = f->end - f->first;
  o->slots = registers;
  o->facts = (registers + (f->slot_end - f->slot) + 63) / 64;
  o->stale = views ? (registers + 63) / 64 : 0;
}
/* A write to storage makes every window made from it unusable until remade. */
static void written(const Flow *o, uint64_t *stale, unsigned root) {
  for (unsigned r = o->view_head[root]; r != NONE; r = o->view_next[r])
    add(stale, r - o->f->first);
}
/* A call that is given loans. While it runs, storage reached through a loan is
   reached through nothing else, so no other argument may come from the same
   owner or parameter. The callee may write through each loan, and every loan
   ends with it. */
static bool lent(const Flow *o, uint64_t *stale, const Inst *i) {
  const Inst *parameter = &o->p->ins[o->p->f[i->target].first];
  for (unsigned a = 0; a < i->n; a++) {
    if (parameter[a].type != LOAN)
      continue;
    unsigned root = o->root[i->arg[a]];
    for (unsigned b = 0; b < i->n; b++)
      if (b != a && reference(parameter[b].type) && o->root[i->arg[b]] == root)
        return false;
    written(o, stale, root);
  }
  return true;
}
/* Applies one instruction to the facts and the innermost open region. Inline
   in both of its loops, which is where validation spends its time. */
static inline bool step(Flow *o, uint64_t *set, uint16_t *open, unsigned j) {
  const Inst *i = &o->p->ins[j];
  uint64_t *stale = set + o->facts;
  unsigned first = o->f->first;
  switch (i->op) {
  case STORE:
    add(set, o->slots + (i->target - o->f->slot));
    return true;
  case REGION_ENTER:
    o->parent[i->target] = *open;
    *open = i->target;
    return true;
  case REGION_EXIT:
    if (*open != i->target)
      return false;
    *open = o->parent[i->target];
    for (unsigned r = o->region_head[i->target]; r != NONE;
         r = o->region_next[r])
      drop(set, r - first);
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
  case BORROW:
    drop(stale, j - first);
    break;
  case CALL:
    if (o->loans && !lent(o, stale, i))
      return false;
    break;
  default:
    break;
  }
  add(set, j - first);
  return true;
}
static unsigned successors(const Function *f, const Block *b,
                           unsigned next[2]) {
  unsigned edges = b->term == BRANCH ? 2 : b->term == JUMP ? 1 : 0;
  next[0] = edges ? b->to - f->block : 0;
  next[1] = edges == 2 ? b->other - f->block : 0;
  return edges;
}
/* Orders the blocks in reverse postorder, so that forward edges are followed in
   one sweep. False unless every block is reachable from the entry. The stack
   holds each block at most once. */
static bool order(Flow *o) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block, top = 0, left = n;
  memset(o->mark, 0, n);
  o->mark[0] = 1;
  o->stack[top++] = 0;
  while (top) {
    unsigned x = o->stack[top - 1], next[2];
    unsigned edges = successors(f, &p->blocks[f->block + x], next), e = 0;
    while (e < edges && o->mark[next[e]])
      e++;
    if (e < edges) {
      o->mark[next[e]] = 1;
      o->stack[top++] = (uint16_t)next[e];
    } else {
      o->order[--left] = (uint16_t)x;
      top--;
    }
  }
  return !left;
}
/* Meet the facts leaving a predecessor into a block's entry facts. */
static bool meet(const Flow *o, uint64_t *in, const uint64_t *out) {
  uint64_t changed = 0;
  for (unsigned w = 0; w < o->facts; w++) {
    uint64_t next = in[w] & out[w];
    changed |= next ^ in[w];
    in[w] = next;
  }
  for (unsigned w = o->facts; w < o->facts + o->stale; w++) {
    uint64_t next = in[w] | out[w];
    changed |= next ^ in[w];
    in[w] = next;
  }
  return changed;
}
static bool usable(const Flow *o, const uint64_t *live, unsigned r) {
  unsigned bit = r - o->f->first;
  return has(live, bit) &&
         (o->p->ins[r].type < VIEW || !o->stale || !has(live + o->facts, bit));
}
enum { PENDING = 1, REACHED = 2 };
/* Every block is reachable, every use follows a definition on all paths into
   storage that is still live, and each block has one region state. Structure
   and target ranges must already be checked. The facts form a gen and kill
   problem with one greatest fixed point; only blocks whose entry facts changed
   are visited again. */
static bool flow(Flow *o, uint64_t *scratch) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block, width = o->facts + o->stale;
  if (!order(o))
    return false;
  memset(o->mark, 0, n);
  o->mark[0] = PENDING | REACHED;
  o->open[0] = 0;
  memset(scratch, 0, width * sizeof *scratch);
  uint64_t out[FLOW];
  for (bool again = true; again;) {
    again = false;
    for (unsigned k = 0; k < n; k++) {
      unsigned x = o->order[k];
      if (!(o->mark[x] & PENDING))
        continue;
      o->mark[x] = REACHED;
      const Block *b = &p->blocks[f->block + x];
      uint16_t state = o->open[x];
      memcpy(out, scratch + (size_t)x * width, width * sizeof *out);
      for (unsigned j = b->first; j < b->end; j++)
        if (!step(o, out, &state, j))
          return false;
      if (b->term == RETURN && state)
        return false;
      unsigned next[2], edges = successors(f, b, next);
      for (unsigned e = 0; e < edges; e++) {
        unsigned y = next[e];
        uint64_t *in = scratch + (size_t)y * width;
        if (!(o->mark[y] & REACHED)) {
          o->open[y] = state;
          memcpy(in, out, width * sizeof *in);
        } else if (o->open[y] != state)
          return false;
        else if (!meet(o, in, out))
          continue;
        o->mark[y] = PENDING | REACHED;
        again = true;
      }
    }
  }
  for (unsigned x = 0; x < n; x++) {
    const Block *b = &p->blocks[f->block + x];
    uint64_t *live = scratch + (size_t)x * width;
    uint16_t state = o->open[x];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == LOAD) {
        if (!has(live, o->slots + (i->target - f->slot)))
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
    if (b->term != JUMP && !has(live, b->value - f->first))
      return false;
  }
  return true;
}
/* Everything about the program that does not depend on paths. */
static bool structure(const IR *p, Flow *o) {
  unsigned cost[FUNCS], next = 0, block = 0, cell = 0;
  uint64_t elements = 0;
  bool entered[REGIONS + 1] = {false};
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!inside(f->name, p->bytes) || resolve(p, f->symbol) != (int)k ||
        !scalar(f->returns) || f->first != next || f->end < next ||
        f->end > p->count || f->block != block || f->block_end <= block ||
        f->block_end > p->nb || f->slot != cell || f->slot_end < cell ||
        f->slot_end > p->ns || f->arity > ARGS ||
        f->inferred & ~(((1u << f->arity) - 1) | 1u << ARGS) ||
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
          /* A COPY operand is an earlier ARRAY or COPY. */
          uint64_t size = i->op == ARRAY ? i->value : o->extent[i->arg[0]];
          elements += size;
          if (elements > ARRAY_CELLS)
            return false;
          o->extent[next] = (uint16_t)size;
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
    if (next != f->end)
      return false;
  }
  for (unsigned r = 1; r <= p->nr; r++)
    if (!entered[r])
      return false;
  return next == p->count && block == p->nb && cell == p->ns;
}
/* The header bounds every later loop and both workspace sizes. */
static bool header(const IR *p) {
  return p->bytes <= BYTES && p->nf <= FUNCS && p->main_id < p->nf &&
         p->count <= OPS && p->nb <= BLOCKS && p->ns <= SLOTS &&
         p->nr <= REGIONS && p->terms && p->terms <= TERMS &&
         !p->f[p->main_id].arity && p->f[p->main_id].returns == U64;
}
static Verdict check(const IR *p, Flow *o) {
  if (!structure(p, o))
    return IR_INVALID;
  /* The facts of the widest function times its blocks, in one allocation. */
  size_t words = 1;
  for (unsigned k = 0; k < p->nf; k++) {
    o->f = &p->f[k];
    origins(o);
    size_t need =
        (size_t)(o->f->block_end - o->f->block) * (o->facts + o->stale);
    if (need > words)
      words = need;
  }
  uint64_t *scratch = malloc(words * sizeof *scratch);
  if (!scratch)
    return IR_NO_MEMORY;
  Verdict verdict = IR_VALID;
  for (unsigned k = 0; k < p->nf && verdict == IR_VALID; k++) {
    o->f = &p->f[k];
    origins(o);
    if (!flow(o, scratch))
      verdict = IR_INVALID;
  }
  free(scratch);
  return verdict;
}
Verdict check_ir(const IR *p) {
  if (!header(p))
    return IR_INVALID;
  size_t ops = p->count, blocks = p->nb;
  Flow o = {.p = p};
  uint16_t *space =
      calloc(1, (5 * ops + 3 * blocks) * sizeof *space + blocks + 1);
  if (!space)
    return IR_NO_MEMORY;
  o.root = space;
  o.view_head = o.root + ops;
  o.view_next = o.view_head + ops;
  o.region_next = o.view_next + ops;
  o.extent = o.region_next + ops;
  o.open = o.extent + ops;
  o.order = o.open + blocks;
  o.stack = o.order + blocks;
  o.mark = (unsigned char *)(o.stack + blocks);
  Verdict verdict = check(p, &o);
  free(space);
  return verdict;
}
bool validate(const IR *p) { return check_ir(p) == IR_VALID; }
