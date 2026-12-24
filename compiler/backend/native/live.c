/* Which values of a function need a place, and where they live. One pass over
   the instructions counts uses, two more within each block find values that can
   share the place of a slot, and one dataflow over the blocks finds what lives
   across them. */
#include "backend/native/native.h"
#include <string.h>
static bool has(const uint64_t *row, uint32_t bit) {
  return row[bit / 64] >> (bit % 64) & 1;
}
static void set(uint64_t *row, uint32_t bit) {
  row[bit / 64] |= UINT64_C(1) << (bit % 64);
}
bool constant_value(const IR *p, const Layout *l, const Inst *i, uint64_t *v) {
  if (i->op == CONSTANT)
    *v = i->value;
  else if (i->op == SIZE_OF)
    *v = shape_of(p, l, i->target).size;
  else if (i->op == ALIGN_OF)
    *v = shape_of(p, l, i->target).align;
  else
    return false;
  return true;
}
static bool compares(unsigned op) { return op >= EQ && op <= GE; }
static bool returns_value(const Work *w, const Block *b) {
  return b->term == RETURN && w->f->returns != UNIT;
}
static uint32_t slot_of(const Work *w, const Inst *i) {
  return w->registers + i->target - w->f->slot;
}
static void used(Work *w, unsigned reg, unsigned block, unsigned at) {
  uint32_t v = reg - w->f->first;
  w->uses[v]++;
  if (w->home[v] != block)
    w->last[v] = NOWHERE; /* it crosses a block */
  else if (w->last[v] != NOWHERE)
    w->last[v] = at;
}
/* Uses and constants. A register is written by one instruction, so its block is
   known before any use is looked at. */
static void count(Work *w) {
  const Function *f = w->f;
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &w->p->blocks[f->block + b];
    for (unsigned k = block->first; k < block->end; k++)
      w->home[k - f->first] = b;
  }
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &w->p->blocks[f->block + b];
    for (unsigned k = block->first; k < block->end; k++) {
      const Inst *i = &w->p->ins[k];
      w->calls[k - f->first + 1] = w->calls[k - f->first] + (i->op == CALL);
      if (i->op == LOAD)
        w->uses[slot_of(w, i)]++;
      for (unsigned n = 0; n < i->n; n++)
        used(w, i->arg[n], b, k);
    }
    if (block->term == BRANCH || returns_value(w, block))
      used(w, block->value, b, block->end);
  }
  uint64_t v;
  for (unsigned k = 0; k < w->values; k++)
    w->role[k] =
        !w->uses[k] ? ROLE_NONE
        : k < w->registers &&
                constant_value(w->p, w->layout, &w->p->ins[f->first + k], &v)
            ? ROLE_CONSTANT
            : ROLE_PLACE;
}
/* A LOAD whose last use comes no later than the next STORE to its slot is that
   slot. The STORE may be that use, since it reads before it writes. */
static void share_loads(Work *w, const Block *b) {
  const Function *f = w->f;
  for (unsigned k = b->end; k-- > b->first;) {
    const Inst *i = &w->p->ins[k];
    uint32_t v = k - f->first;
    if (i->op == STORE)
      w->seen[i->target - f->slot] = k + 1;
    else if (i->op == LOAD && w->role[v] == ROLE_PLACE &&
             w->last[v] != NOWHERE) {
      /* `seen` of an earlier block is left from a higher or lower number. */
      uint32_t store = w->seen[i->target - f->slot];
      if (store <= k || store > b->end || w->last[v] < store) {
        w->role[v] = ROLE_SHARED;
        w->same[v] = slot_of(w, i);
      }
    }
  }
}
/* A result whose only use is a STORE goes straight to the slot, unless the old
   value of the slot is still wanted in between. Nothing else can see the early
   write: a trap ends the program and a call has no way to reach a slot. */
static void share_stores(Work *w, const Block *b) {
  const Function *f = w->f;
  for (unsigned k = b->first; k < b->end; k++) {
    const Inst *i = &w->p->ins[k];
    if (i->op == LOAD) {
      uint32_t v = k - f->first, *seen = &w->seen[i->target - f->slot];
      uint32_t until = w->role[v] == ROLE_SHARED ? w->last[v] : k;
      if (*seen <= b->first || *seen > b->end + 1 || *seen < until + 1)
        *seen = until + 1;
    } else if (i->op == STORE) {
      uint32_t s = slot_of(w, i), v = i->arg[0] - f->first,
               *seen = &w->seen[i->target - f->slot];
      const Inst *made = &w->p->ins[i->arg[0]];
      bool wanted = *seen > i->arg[0] + 1 && *seen <= b->end + 1;
      if (w->role[v] == ROLE_PLACE && w->uses[v] == 1 &&
          w->last[v] != NOWHERE && made->op != PARAM && made->op != LOAD &&
          !wanted) {
        w->role[v] = ROLE_SHARED;
        w->same[v] = s;
      }
      *seen = k + 1;
    }
  }
}
static void touch(Work *w, uint32_t v, uint32_t at, unsigned block) {
  unsigned nest = w->nest[block] < LOOP_MOST ? w->nest[block] : LOOP_MOST;
  w->weight[v] += UINT32_C(1) << (LOOP_SHIFT * nest);
  if (at < w->from[v])
    w->from[v] = at;
  if (at > w->to[v])
    w->to[v] = at;
}
/* The value whose place holds this register, or NOWHERE. */
static uint32_t held(const Work *w, uint32_t v) {
  if (w->role[v] == ROLE_SHARED)
    v = w->same[v];
  return w->role[v] == ROLE_PLACE ? v : NOWHERE;
}
static void reads(Work *w, uint32_t v, uint32_t at, unsigned block) {
  v = held(w, v);
  if (v == NOWHERE)
    return;
  touch(w, v, at, block);
  uint32_t d = w->dense[v];
  if (d != NOWHERE && !has(&w->kill[(size_t)block * w->words], d))
    set(&w->live[(size_t)block * w->words], d);
}
static void writes(Work *w, uint32_t v, uint32_t at, unsigned block) {
  v = held(w, v);
  if (v == NOWHERE)
    return;
  touch(w, v, at, block);
  if (w->dense[v] != NOWHERE)
    set(&w->kill[(size_t)block * w->words], w->dense[v]);
}
static void block_facts(Work *w, unsigned b) {
  const Function *f = w->f;
  const Block *block = &w->p->blocks[f->block + b];
  for (unsigned k = block->first; k < block->end; k++) {
    const Inst *i = &w->p->ins[k];
    uint32_t v = k - f->first, at = reads_at(w, k);
    switch (i->op) {
    case PARAM: /* all arrive at once */
      writes(w, v, 1, b);
      break;
    case LOAD:
      if (w->role[v] == ROLE_PLACE) {
        reads(w, slot_of(w, i), at, b);
        writes(w, v, at + 1, b);
      }
      break;
    case STORE:
      /* A shared value was written to the slot when it was made. */
      if (w->role[i->arg[0] - f->first] == ROLE_SHARED &&
          w->same[i->arg[0] - f->first] == slot_of(w, i))
        break;
      reads(w, i->arg[0] - f->first, at, b);
      writes(w, slot_of(w, i), at + 1, b);
      break;
    default:
      for (unsigned n = 0; n < i->n; n++)
        reads(w, i->arg[n] - f->first, at, b);
      if (i->type && i->type != UNIT)
        writes(w, v, at + 1, b);
    }
  }
  if (block->term == BRANCH || returns_value(w, block))
    reads(w, block->value - f->first, 2 * (block->end - f->first) + 1, b);
}
static unsigned successors(const Work *w, unsigned b, unsigned to[2]) {
  const Block *block = &w->p->blocks[w->f->block + b];
  to[0] = block->to - w->f->block;
  to[1] = block->other - w->f->block;
  return block->term == JUMP ? 1 : block->term == BRANCH ? 2 : 0;
}
/* Loops, taken as the blocks between a branch backwards and its target. */
static void nesting(Work *w) {
  unsigned to[2];
  for (unsigned b = 0; b < w->blocks; b++)
    for (unsigned k = successors(w, b, to); k-- > 0;)
      if (to[k] <= b) {
        w->nest[to[k]]++;
        w->nest[b + 1]--;
      }
  /* The differences wrap and their sums do not. */
  for (unsigned b = 1; b < w->blocks; b++)
    w->nest[b] += w->nest[b - 1];
}
/* live = read before written, or live in a successor and not written. Sweeps
   against the order of the blocks need one round for each loop around a block
   as the frontend lays them out. Any other layout ends too, after at most as
   many rounds as there are blocks. */
static void flow(Work *w) {
  unsigned to[2];
  bool changed = true;
  while (changed) {
    changed = false;
    for (unsigned b = w->blocks; b-- > 0;) {
      uint64_t *in = &w->live[(size_t)b * w->words];
      const uint64_t *kill = &w->kill[(size_t)b * w->words];
      for (unsigned k = successors(w, b, to); k-- > 0;) {
        const uint64_t *out = &w->live[(size_t)to[k] * w->words];
        for (uint32_t n = 0; n < w->words; n++) {
          uint64_t more = out[n] & ~kill[n] & ~in[n];
          in[n] |= more;
          changed |= more != 0;
        }
      }
    }
  }
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &w->p->blocks[w->f->block + b];
    unsigned enter = 2 * (block->first - w->f->first) + 1,
             leave = 2 * (block->end - w->f->first) + 1,
             n = successors(w, b, to);
    for (uint32_t word = 0; word < w->words; word++) {
      uint64_t in = w->live[(size_t)b * w->words + word], out = 0;
      for (unsigned k = 0; k < n; k++)
        out |= w->live[(size_t)to[k] * w->words + word];
      for (uint64_t both = in | out; both; both &= both - 1) {
        uint32_t bit = 0;
        while (!(both >> bit & 1))
          bit++;
        uint32_t v = w->global[64 * word + bit];
        if (in >> bit & 1 && enter < w->from[v])
          w->from[v] = enter;
        if (in >> bit & 1 && enter > w->to[v])
          w->to[v] = enter;
        if (out >> bit & 1 && leave > w->to[v])
          w->to[v] = leave;
        if (out >> bit & 1 && leave < w->from[v])
          w->from[v] = leave;
      }
    }
  }
}
void analyze(Work *w, unsigned function) {
  const Function *f = w->f = &w->p->f[function];
  w->registers = f->end - f->first;
  w->values = w->registers + f->slot_end - f->slot;
  w->blocks = f->block_end - f->block;
  size_t n = w->values * sizeof(uint32_t);
  memset(w->uses, 0, n);
  memset(w->last, 0, n);
  memset(w->weight, 0, n);
  memset(w->to, 0, n);
  memset(w->place, 0, n);
  memset(w->from, 0xff, n);
  memset(w->dense, 0xff, n);
  memset(w->seen, 0, (f->slot_end - f->slot) * sizeof *w->seen);
  memset(w->nest, 0, (w->blocks + 1) * sizeof *w->nest);
  w->calls[0] = 0;
  count(w);
  for (unsigned b = f->block; b < f->block_end; b++)
    share_loads(w, &w->p->blocks[b]);
  memset(w->seen, 0, (f->slot_end - f->slot) * sizeof *w->seen);
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &w->p->blocks[f->block + b];
    share_stores(w, block);
    /* A comparison just before the branch that alone uses it leaves its answer
       in the flags. */
    uint32_t v = block->value - f->first;
    if (block->term == BRANCH && block->end > block->first &&
        block->value == block->end - 1 && w->uses[v] == 1 &&
        block->to != block->other && compares(w->p->ins[block->value].op))
      w->role[v] = ROLE_FLAGS;
  }
  w->nglobal = 0;
  for (uint32_t v = 0; v < w->values; v++)
    if (w->role[v] == ROLE_PLACE &&
        (v >= w->registers || w->last[v] == NOWHERE)) {
      w->dense[v] = w->nglobal;
      w->global[w->nglobal++] = v;
    }
  w->words = (w->nglobal + 63) / 64;
  size_t row = (size_t)w->blocks * w->words * sizeof(uint64_t);
  memset(w->live, 0, row);
  memset(w->kill, 0, row);
  nesting(w);
  for (unsigned b = 0; b < w->blocks; b++)
    block_facts(w, b);
  flow(w);
}
