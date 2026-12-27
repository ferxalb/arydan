/* What must hold on every path: definitions before uses, live storage, regions
   in order, exclusive loans and one owner for each buffer. */
#include "ir/validator.h"
#include <string.h>
/* Whether registers of this type own something. */
static inline bool holds(const Flow *o, unsigned type) {
  return type == HEAP ||
         (o->structs && type >= TYPE_FIRST && is_owner(o->p, o->layout, type));
}
/* Where each storage register comes from, fixed by the instruction order. */
void trace_origins(Flow *o) {
  const IR *p = o->p;
  const Function *f = o->f;
  o->loans = o->owners = false;
  for (unsigned r = 0; r <= REGIONS; r++)
    o->region_head[r] = NONE;
  for (unsigned j = f->first; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    bool owner = i->type == HEAP;
    if (!reference(i->type)) {
      if (!o->structs || !holds(o, i->type))
        continue;
      owner = true;
    }
    o->view_head[j] = NONE;
    unsigned origin = j;
    if (i->op == SLICE || i->op == BORROW) {
      /* A window of a window keeps its origin, and names no buffer itself. */
      origin = o->root[i->arg[0]];
      if (p->ins[i->arg[0]].type >= TYPE_FIRST)
        origin |= (unsigned)i->target << ORIGIN_BITS;
    }
    unsigned root = origin & ORIGIN_REG;
    o->root[j] = origin;
    o->owners |= owner;
    o->loans |= owner || i->type == LOAN;
    if (root != j) {
      o->view_next[j] = o->view_head[root];
      o->view_head[root] = j;
    }
    /* A root comes first, so its own home is already decided. */
    const Inst *from = &p->ins[root];
    if (from->op == ALLOC && region(p, from->target)) {
      o->region_next[j] = o->region_head[from->target];
      o->region_head[from->target] = j;
    }
  }
}
void set_widths(Flow *o) {
  const Function *f = o->f;
  unsigned registers = f->end - f->first;
  o->slots = registers;
  o->facts = (registers + (f->slot_end - f->slot) + 63) / 64;
  o->stale = o->windows[f - o->p->f] ? (registers + 63) / 64 : 0;
}
/* A write to storage makes every window made from it unusable until remade. The
   other buffers of the same struct are other storage. */
static void written(const Flow *o, uint64_t *stale, unsigned origin) {
  for (unsigned r = o->view_head[origin & ORIGIN_REG]; r != NONE;
       r = o->view_next[r])
    if (o->root[r] == origin)
      add(stale, r - o->f->first);
}
/* Takes what a register owns, all of it. Every window goes with it. That it
   owns something is what makes it usable, which every operand has to be. */
static void give(const Flow *o, uint64_t *set, unsigned r) {
  drop(set, r - o->f->first);
  for (unsigned v = o->view_head[r]; v != NONE; v = o->view_next[v])
    add(set + o->facts, v - o->f->first);
}
/* A call that is given loans, or owners for good. That each is apart from the
   other arguments does not depend on paths: see separate.c. The callee may
   write through each loan, and every loan ends with it. */
static OUTLINE void lent(const Flow *o, uint64_t *set, const Inst *i) {
  const Inst *parameter = &o->p->ins[o->p->f[i->target].first];
  for (unsigned a = 0; a < i->n; a++)
    if (parameter[a].type == LOAN)
      written(o, set + o->facts, o->root[i->arg[a]]);
    else if (holds(o, parameter[a].type))
      give(o, set, i->arg[a]);
}
/* A struct takes what its owning members are made from, each once. */
static OUTLINE bool gathered(const Flow *o, uint64_t *set, const Inst *i) {
  for (unsigned a = 0; a < i->n; a++) {
    unsigned r = o->p->operands[i->arg[0] + a];
    if (!holds(o, o->p->ins[r].type))
      continue;
    if (!has(set, r - o->f->first))
      return false;
    give(o, set, r);
  }
  return true;
}
/* A member of an owning struct is replaced. The struct keeps the rest, so it
   stays whole, and only windows of the buffers that go become unusable. */
static OUTLINE void replaced(const Flow *o, uint64_t *set, const Inst *i) {
  Place place;
  unsigned base = i->arg[0];
  if (!holds(o, o->p->ins[i->arg[1]].type) ||
      !find_member(o->p, o->layout, o->p->ins[base].type, i->target, i->elem,
                   &place))
    return;
  give(o, set, i->arg[1]);
  unsigned n = shape_of(o->p, o->layout, i->elem).buffers;
  for (unsigned k = place.buffer; k < place.buffer + n; k++)
    written(o, set + o->facts, base | k << ORIGIN_BITS);
}
/* Applies one instruction to the facts and the innermost open region. */
static bool step(Flow *o, uint64_t *set, uint32_t *open, unsigned j) {
  const Inst *i = &o->p->ins[j];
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
  case SET:
    written(o, set + o->facts,
            o->root[i->arg[0]] | (unsigned)i->target << ORIGIN_BITS);
    return true;
  case ALLOC:
    if (*open != i->target)
      return false;
    /* fallthrough */
  case ARRAY:
  case COPY:
    written(o, set + o->facts, j);
    add(set, j - first);
    return true;
  case SLICE:
  case BORROW:
    drop(set + o->facts, j - first);
    add(set, j - first);
    return true;
  case CALL:
    if (o->loans)
      lent(o, set, i);
    break;
  case MAKE:
    if (o->structs && !gathered(o, set, i))
      return false;
    break;
  case REPLACE:
    replaced(o, set, i);
    return true;
  case MOVE:
  case DROP:
    give(o, set, i->arg[0]);
    if (i->op == DROP)
      return true;
    break;
  case REFILL:
    if (has(set, i->arg[0] - first))
      return false;
    give(o, set, i->arg[1]);
    add(set, i->arg[0] - first);
    return true;
  case READ_IN:
    /* The host may write every element. */
    written(o, set + o->facts, o->root[i->arg[0]]);
    break;
  case ARG_GET:
  case READ_FILE:
    /* The same for the bytes of an argument or a file. */
    written(o, set + o->facts, o->root[i->arg[1]]);
    break;
  case NET_LISTEN:
  case NET_CONNECT:
  case NET_WAIT:
  case NET_ACCEPT:
  case NET_RECEIVE:
    /* What a loan is given for counts as written, the cell of a socket too. */
    written(o, set + o->facts, o->root[i->arg[1]]);
    break;
  case NET_CLOSE:
  case PUT_BYTES:
    written(o, set + o->facts, o->root[i->arg[0]]);
    break;
  case NETX_RECV:
  case NETX_WAIT:
  case NETX_RESOLVE:
    written(o, set + o->facts, o->root[i->arg[1]]);
    break;
  default:
    break;
  }
  /* What is still owned would be lost. */
  if (o->owners && holds(o, i->type) && has(set, j - first))
    return false;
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
      o->stack[top++] = next[e];
    } else {
      o->order[--left] = x;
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
/* Whether what an instruction reads is defined, live and not stale. Only
   windows are ever marked stale, and only in functions that have some. */
static inline bool ready(const Flow *o, const uint64_t *set,
                         const uint64_t *stale, unsigned first, const Inst *i) {
  unsigned a = 0;
  if (i->op == LOAD)
    return has(set, o->slots + (i->target - o->f->slot));
  /* The first operand of a REFILL must own nothing, which step checks. */
  if (i->op == REFILL)
    a = 1;
  /* A MAKE names its operands in the pool. n is zero wherever the union holds a
     value instead. */
  const uint32_t *arg = i->op == MAKE ? &o->p->operands[i->arg[0]] : i->arg;
  for (; a < i->n; a++)
    if (!has(set, arg[a] - first) || (stale && has(stale, arg[a] - first)))
      return false;
  return true;
}
/* Runs one block over a state, in which every operand must be usable where it
   is used. */
static bool walk(Flow *o, const Block *b, uint64_t *set, uint32_t *open) {
  const Function *f = o->f;
  const Inst *ins = o->p->ins;
  const uint64_t *stale = o->stale ? set + o->facts : NULL;
  unsigned first = f->first, end = b->end;
  for (unsigned j = b->first; j < end; j++) {
    const Inst *i = &ins[j];
    if (!ready(o, set, stale, first, i))
      return false;
    /* Most instructions only define their register. */
    if ((i->op < STORE || (i->op > SLICE && i->op < BORROW)) && i->op != MAKE)
      add(set, j - first);
    else if (!step(o, set, open, j))
      return false;
  }
  return b->term == JUMP || (b->term == RETURN && f->returns == UNIT) ||
         has(set, b->value - f->first);
}
/* The registers of a function that can own something, as dataflow bits. */
static void owners(const Flow *o, uint64_t *mask) {
  memset(mask, 0, o->facts * sizeof *mask);
  for (unsigned j = o->f->first; j < o->f->end; j++)
    if (holds(o, o->p->ins[j].type))
      add(mask, j - o->f->first);
}
/* Whether the same registers own something in two states. */
static bool agree(const Flow *o, const uint64_t *mask, const uint64_t *a,
                  const uint64_t *b) {
  uint64_t differ = 0;
  for (unsigned w = 0; w < o->facts; w++)
    differ |= (a[w] ^ b[w]) & mask[w];
  return !differ;
}
/* Whether a function that returns this register owns nothing else. */
static bool settled(const Flow *o, const uint64_t *mask, uint64_t *set,
                    unsigned value) {
  if (holds(o, o->f->returns))
    give(o, set, value);
  uint64_t left = 0;
  for (unsigned w = 0; w < o->facts; w++)
    left |= set[w] & mask[w];
  return !left;
}
enum { PENDING = 1, REACHED = 2 };
/* Every block is reachable, every use follows a definition on all paths into
   storage that is still live, and each block has one region state and one set
   of owned buffers, whichever way it is reached. No return leaves one.
   Structure and target ranges must already be checked. The facts form a gen and
   kill problem with one greatest fixed point; only blocks whose entry facts
   changed are visited again. Facts are only ever lost, so a use that fails on
   the way fails in the end too, and the last visit to a block sees its final
   facts. Each visit therefore checks every use, and nothing remains to check
   afterwards. */
bool valid_paths(Flow *o, uint64_t *scratch) {
  const IR *p = o->p;
  const Function *f = o->f;
  unsigned n = f->block_end - f->block, width = o->facts + o->stale;
  if (!order(o))
    return false;
  memset(o->mark, 0, n);
  o->mark[0] = PENDING | REACHED;
  o->open[0] = 0;
  memset(scratch, 0, width * sizeof *scratch);
  uint64_t out[FLOW], owned_[FLOW]; /* the second only with owners */
  if (o->owners)
    owners(o, owned_);
  for (bool again = true; again;) {
    again = false;
    for (unsigned k = 0; k < n; k++) {
      unsigned x = o->order[k];
      if (!(o->mark[x] & PENDING))
        continue;
      o->mark[x] = REACHED;
      const Block *b = &p->blocks[f->block + x];
      uint32_t state = o->open[x];
      memcpy(out, scratch + (size_t)x * width, width * sizeof *out);
      if (!walk(o, b, out, &state))
        return false;
      if (b->term == RETURN &&
          (state || (o->owners && !settled(o, owned_, out, b->value))))
        return false;
      unsigned next[2], edges = successors(f, b, next);
      for (unsigned e = 0; e < edges; e++) {
        unsigned y = next[e];
        uint64_t *in = scratch + (size_t)y * width;
        if (!(o->mark[y] & REACHED)) {
          o->open[y] = state;
          memcpy(in, out, width * sizeof *in);
        } else if (o->open[y] != state ||
                   (o->owners && !agree(o, owned_, in, out)))
          return false;
        else if (!meet(o, in, out))
          continue;
        o->mark[y] = PENDING | REACHED;
        again = true;
      }
    }
  }
  return true;
}
