/* The validator's path conditions against a model that shares no code with it.

   Random small control-flow graphs are built directly in EryIR, structurally
   sound by construction, so that only the path conditions of
   docs/internals/ir.md decide acceptance. The model explores every reachable
   combination of block, open regions, defined registers, owned buffers, stale
   views and stored slots, one path state at a time, with no meet and no
   iteration to a fixed point. validate must agree with it on every graph. Most
   of the graphs own buffers, and there the callee may take one, return it or
   return nothing. Half of those have a struct with two buffers as well.

   flow_test [GRAPHS] [SEED] */
#include "../ir_tables.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* The graph under test is function 1. Function 0 is a callee that takes a loan
   or a buffer and a shared slice, and function 2 is main. */
enum { MAXB = 7, MAXI = 58, DEPTH = 4, STATES = 1 << 16 };
enum { FIRST = 3, ENTRY = 1 }; /* its first register and block */
/* The struct: a number, then two buffers. */
enum { RECORD_ = TYPE_FIRST, WHOLE = 2 };

static uint64_t seed;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static bool stored_type(unsigned t) {
  return t == OWN || t == VIEW || t == LOAN || t == HEAP;
}
static bool window(unsigned t) { return t == VIEW || t == LOAN; }
static bool owner(unsigned t) { return t == HEAP || t == RECORD_; }

/* The model. Instructions, blocks and regions are few enough for one bit each.
 */
typedef struct {
  uint64_t defined, stale, slots;
  unsigned block, depth;
  unsigned char open[DEPTH];
} State;
static State states[STATES];
static uint32_t table[2 * STATES];

/* Two windows given to one call. */
typedef struct {
  uint16_t a, b;
} Pair;
/* What a window reaches: a register, and in a struct one of its buffers. */
typedef struct {
  unsigned reg, part;
} Root;
static Root root_of(const IR *p, unsigned r) {
  Root root = {r, 0};
  while (p->ins[root.reg].op == SLICE || p->ins[root.reg].op == BORROW) {
    root.part = p->ins[root.reg].target;
    root.reg = p->ins[root.reg].arg[0];
  }
  return root;
}
/* A bound as one weight for each register and a number, by plain recursion.
   Counts its parts and gives up past the limit, so a cycle ends too. */
typedef struct {
  int weight[64], number;
  unsigned parts;
} Line;
static bool line(const IR *p, unsigned r, int sign, Line *out) {
  const Inst *i = &p->ins[r];
  if (i->op == ADD || i->op == SUB)
    return ++out->parts < BOUND_TERMS && line(p, i->arg[0], sign, out) &&
           line(p, i->arg[1], i->op == ADD ? sign : -sign, out);
  if (i->op == CONSTANT)
    out->number += sign * (int)i->value;
  else if (i->op != LOAD)
    out->weight[r] += sign;
  else {
    /* The last read before it with nothing stored between, again and again. */
    for (unsigned j = r; j-- > 0;) {
      bool same_block = true;
      for (unsigned b = 0; b < p->nb; b++)
        same_block &= p->blocks[b].first <= j || p->blocks[b].first > r;
      if (!same_block ||
          (p->ins[j].op == STORE && p->ins[j].target == i->target))
        break;
      if (p->ins[j].op == LOAD && p->ins[j].target == i->target)
        r = j;
    }
    out->weight[r] += sign;
  }
  return true;
}
/* Whether window a is shown to end where window b begins, or before. */
static bool ends_before(const IR *p, unsigned a, unsigned b) {
  Line high = {0}, low = {0};
  if (!line(p, p->ins[a].arg[2], 1, &high) ||
      !line(p, p->ins[b].arg[1], 1, &low) || low.number < high.number)
    return false;
  for (unsigned r = 0; r < 64; r++)
    if (low.weight[r] < high.weight[r])
      return false;
  return true;
}
static bool sliced(const IR *p, unsigned r) {
  return (p->ins[r].op == SLICE || p->ins[r].op == BORROW) &&
         p->ins[r].arg[0] == root_of(p, r).reg;
}
/* Storage was written, or with WHOLE has left the register. */
static void touch(const IR *p, State *s, unsigned reg, unsigned part) {
  for (unsigned r = 0; r < p->count; r++) {
    Root root = root_of(p, r);
    if (window(p->ins[r].type) && r != reg && root.reg == reg &&
        (part == WHOLE || root.part == part))
      s->stale |= UINT64_C(1) << r;
  }
}
static void give(const IR *p, State *s, unsigned reg) {
  touch(p, s, reg, WHOLE);
  s->defined &= ~(UINT64_C(1) << reg);
}
static bool usable(const IR *p, const State *s, unsigned r) {
  return s->defined >> r & 1 && !(window(p->ins[r].type) && s->stale >> r & 1);
}
static bool equal(const State *a, const State *b) {
  return a->defined == b->defined && a->stale == b->stale &&
         a->slots == b->slots && a->block == b->block && a->depth == b->depth &&
         !memcmp(a->open, b->open, a->depth);
}
static uint64_t digest(const State *s) {
  uint64_t h = s->defined;
  h = h * UINT64_C(1099511628211) ^ s->stale;
  h = h * UINT64_C(1099511628211) ^ s->slots;
  h = h * UINT64_C(1099511628211) ^ s->block;
  for (unsigned i = 0; i < s->depth; i++)
    h = h * UINT64_C(1099511628211) ^ s->open[i];
  return h ^ h >> 29;
}
/* Returns -1 to reject, 1 to accept, 0 if the graph has too many states. */
static int model(const IR *p) {
  unsigned count = 1, next = 0, reached = 1;
  /* The open regions seen on entry to each block; all paths must agree. */
  unsigned char seen[ENTRY + MAXB][DEPTH];
  int depth[ENTRY + MAXB];
  memset(table, 0, sizeof table);
  for (unsigned b = 0; b < ENTRY + MAXB; b++)
    depth[b] = -1;
  depth[ENTRY] = 0;
  /* The buffers owned on entry to each block; all paths must agree. */
  uint64_t held[ENTRY + MAXB], heap = 0;
  for (unsigned r = FIRST; r < p->f[1].end; r++)
    if (owner(p->ins[r].type))
      heap |= UINT64_C(1) << r;
  states[0] = (State){.block = ENTRY};
  table[digest(states) % (2 * STATES)] = 1;
  while (next < count) {
    State s = states[next++];
    const Block *b = &p->blocks[s.block];
    for (unsigned j = b->first; j < b->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == LOAD) {
        if (!(s.slots >> i->target & 1))
          return -1;
      } else {
        /* A REFILL needs its place empty, which is checked below. */
        for (unsigned a = i->op == REFILL; a < i->n; a++)
          if (!usable(p, &s,
                      i->op == MAKE ? p->operands[i->arg[0] + a] : i->arg[a]))
            return -1;
      }
      switch (i->op) {
      case STORE:
        s.slots |= UINT64_C(1) << i->target;
        continue;
      case REGION_ENTER:
        if (s.depth == DEPTH)
          return 0;
        s.open[s.depth++] = (unsigned char)i->target;
        continue;
      case REGION_EXIT:
        if (!s.depth || s.open[s.depth - 1] != i->target)
          return -1;
        s.depth--;
        for (unsigned r = 0; r < p->count; r++)
          if (stored_type(p->ins[r].type)) {
            const Inst *from = &p->ins[root_of(p, r).reg];
            if (from->op == ALLOC && from->target == i->target)
              s.defined &= ~(UINT64_C(1) << r);
          }
        continue;
      case ALLOC:
        if (!s.depth || s.open[s.depth - 1] != i->target)
          return -1;
        touch(p, &s, j, 0);
        break;
      case ARRAY:
      case COPY:
        touch(p, &s, j, 0);
        break;
      case SET:
        touch(p, &s, i->arg[0], i->target);
        break;
      case MAKE:
        for (unsigned a = 1; a < 3; a++) {
          unsigned r = p->operands[i->arg[0] + a];
          if (!(s.defined >> r & 1)) /* one buffer for two members */
            return -1;
          give(p, &s, r);
        }
        break;
      case REPLACE:
        if (i->target) {
          give(p, &s, i->arg[1]);
          touch(p, &s, i->arg[0], i->target - 1u);
        }
        break;
      case SLICE:
      case BORROW:
        s.stale &= ~(UINT64_C(1) << j);
        break;
      case REFILL:
        if (s.defined >> i->arg[0] & 1)
          return -1;
        give(p, &s, i->arg[1]);
        s.defined |= UINT64_C(1) << i->arg[0];
        break;
      case MOVE:
      case DROP:
        give(p, &s, i->arg[0]);
        break;
      case CALL: {
        /* A CALL writes through its loan, or takes an owner, which nothing else
           it is given may reach, unless two windows are shown apart. */
        unsigned a = i->arg[0], b_ = i->arg[1];
        Root to = root_of(p, a), from = root_of(p, b_);
        if (owner(p->ins[a].type)) {
          if (to.reg == from.reg)
            return -1;
          give(p, &s, a);
          break;
        }
        if (to.reg == from.reg && to.part == from.part &&
            !(sliced(p, a) && sliced(p, b_) &&
              (ends_before(p, a, b_) || ends_before(p, b_, a))))
          return -1;
        touch(p, &s, to.reg, to.part);
        break;
      }
      default:
        break;
      }
      /* What is still there would be lost. */
      if (heap & s.defined & UINT64_C(1) << j)
        return -1;
      if (i->op != SET && i->op != REFILL && i->op != DROP && i->op != REPLACE)
        s.defined |= UINT64_C(1) << j;
    }
    bool empty = b->term == RETURN && p->f[1].returns == UNIT;
    if (b->term != JUMP && !empty && !(s.defined >> b->value & 1))
      return -1;
    if (b->term == RETURN) {
      if (owner(p->f[1].returns))
        s.defined &= ~(UINT64_C(1) << b->value);
      if (s.depth || s.defined & heap)
        return -1;
      continue;
    }
    unsigned to[2] = {b->to, b->other};
    for (unsigned e = 0; e < (b->term == BRANCH ? 2u : 1u); e++) {
      State t = s;
      t.block = to[e];
      if (depth[t.block] < 0) {
        depth[t.block] = (int)t.depth;
        memcpy(seen[t.block], t.open, t.depth);
        held[t.block] = t.defined & heap;
        reached++;
      } else if (depth[t.block] != (int)t.depth ||
                 memcmp(seen[t.block], t.open, t.depth) ||
                 held[t.block] != (t.defined & heap))
        return -1;
      unsigned at = (unsigned)(digest(&t) % (2 * STATES));
      while (table[at] && !equal(&states[table[at] - 1], &t))
        at = (at + 1) % (2 * STATES);
      if (table[at])
        continue;
      if (count == STATES)
        return 0;
      states[count] = t;
      table[at] = ++count;
    }
  }
  return reached == p->f[1].block_end - ENTRY ? 1 : -1;
}

/* Generation. Storage operands must come earlier in instruction order; scalar
   operands may name any register, which is what the path conditions police. */
static const Span at = {0, 1};
static unsigned one_of(const IR *p, unsigned before, unsigned type,
                       unsigned op) {
  unsigned found[MAXI], n = 0;
  for (unsigned r = FIRST; r < before; r++)
    if (p->ins[r].type == type &&
        (!op || p->ins[r].op == op || p->ins[r].op == COPY))
      found[n++] = r;
  return n ? found[pick(n)] : MAXI;
}
/* Storage that may be read, or written, by the operands of an instruction. */
static unsigned readable(const IR *p, unsigned j) {
  unsigned r;
  if (!pick(3) && (r = one_of(p, j, HEAP, 0)) != MAXI)
    return r;
  r = pick(3) ? one_of(p, j, VIEW, 0) : one_of(p, j, LOAN, PARAM);
  return pick(2) ? r : one_of(p, j, OWN, 0);
}
static unsigned writable(const IR *p, unsigned j) {
  unsigned r;
  if (!pick(3) && (r = one_of(p, j, HEAP, 0)) != MAXI)
    return r;
  return pick(2) ? one_of(p, j, OWN, 0) : one_of(p, j, LOAN, PARAM);
}
/* Appends an instruction on buffers. */
static void append(IR *p, unsigned op, unsigned type, unsigned a, unsigned b) {
  Inst i = {.op = (unsigned char)op, .type = (unsigned char)type, .at = at};
  i.n = op == REFILL ? 2 : 1;
  i.elem = op == DROP || p->ins[a].type != HEAP ? 0 : U64;
  i.arg[0] = (uint16_t)a;
  i.arg[1] = (uint16_t)b;
  p->ins[p->count++] = i;
}
/* Some register of a set, or MAXI. With a type, one that has it. */
static unsigned some(const IR *p, uint64_t set, unsigned type) {
  unsigned found[64], n = 0;
  for (unsigned r = 0; r < p->count; r++)
    if (set >> r & 1 && (!type || p->ins[r].type == type))
      found[n++] = r;
  return n ? found[pick(n)] : MAXI;
}
/* What the generator expects to be owned, along the layout. Every block after
   the entry starts with what the entry block left and mostly ends with it, so
   that joins often agree. */
static uint64_t kept(const IR *p, uint64_t guess, unsigned j) {
  const Inst *i = &p->ins[j];
  uint64_t a = i->n ? UINT64_C(1) << i->arg[0] : 0;
  if (i->op == DROP || i->op == MOVE ||
      (i->op == CALL && owner(p->ins[0].type)))
    guess &= ~a;
  if (i->op == REFILL)
    guess = (guess | a) & ~(UINT64_C(1) << i->arg[1]);
  if (i->op == REPLACE && i->target)
    guess &= ~(UINT64_C(1) << i->arg[1]);
  if (i->op == MAKE)
    for (unsigned k = 1; k < 3; k++)
      guess &= ~(UINT64_C(1) << p->operands[i->arg[0] + k]);
  return owner(i->type) ? guess | UINT64_C(1) << j : guess;
}
/* Appends an instruction on a struct, unless nothing suits it. */
static void on_struct(IR *p, uint64_t guess) {
  unsigned j = p->count,
           r = pick(8) ? some(p, guess, RECORD_) : one_of(p, j, RECORD_, 0),
           from = pick(8) ? some(p, guess, HEAP) : one_of(p, j, HEAP, 0),
           part = pick(2);
  unsigned op = pick(10);
  Inst i = {.at = at};
  if (op < 3) {
    unsigned other = pick(8) && from != MAXI
                         ? some(p, guess & ~(UINT64_C(1) << from), HEAP)
                         : from;
    if (from == MAXI || other == MAXI || p->noperands + 3 > OPERANDS)
      return;
    i = (Inst){.op = MAKE, .type = RECORD_, .at = at, .n = 3};
    i.arg[0] = (uint16_t)p->noperands;
    unsigned number = one_of(p, j, U64, 0);
    p->operands[p->noperands++] = (uint16_t)number;
    p->operands[p->noperands++] = (uint16_t)from;
    p->operands[p->noperands++] = (uint16_t)other;
  } else if (r == MAXI)
    return;
  else if (op == 3)
    i = (Inst){.op = EXTRACT, .type = U64, .at = at, .n = 1};
  else if (op == 4) {
    i = (Inst){.op = REPLACE, .elem = U64, .at = at, .n = 2};
    i.arg[1] = (uint16_t)one_of(p, j, U64, 0);
  } else if (op == 5) {
    if (from == MAXI)
      return;
    /* Often around the use of a window of one member or the other. */
    if (pick(2)) {
      Inst look = {.op = SLICE, .type = VIEW, .elem = U64, .at = at, .n = 3};
      look.target = (uint16_t)pick(2);
      look.arg[0] = (uint16_t)r;
      p->ins[p->count++] = look;
    }
    i = (Inst){.op = REPLACE,
               .elem = BUFFER + U64,
               .at = at,
               .n = 2,
               .target = (uint16_t)(1 + part)};
    i.arg[1] = (uint16_t)from;
  } else {
    /* The bounds are chosen later, like those of every other window. */
    i = op == 6   ? (Inst){.op = LEN, .type = U64, .at = at, .n = 1}
        : op == 7 ? (Inst){.op = SLICE, .type = VIEW, .elem = U64, .n = 3}
        : op == 8 ? (Inst){.op = BORROW, .type = LOAN, .elem = U64, .n = 3}
                  : (Inst){.op = SET, .elem = U64, .n = 3};
    i.at = at;
    i.target = (uint16_t)part;
  }
  if (op >= 3)
    i.arg[0] = (uint16_t)r;
  p->ins[p->count++] = i;
  if (p->count == j + 2) {
    Inst used = {.op = LEN, .type = U64, .at = at, .n = 1};
    used.arg[0] = (uint16_t)j;
    p->ins[p->count++] = used;
  }
}
/* mode 0 has no owners, 1 buffers and 2 structs with buffers too. */
static void generate(IR *p, unsigned mode) {
  bool owners = mode;
  /* The type of a result or parameter that is an owner. */
  unsigned taken = mode == 2 && pick(2) ? RECORD_ : HEAP;
  ir_blank(p, OPS, 4, BLOCKS, 64, 64);
  p->bytes = 4;
  p->terms = 1;
  p->nf = 3;
  p->main_id = 2;
  /* The callee returns a number, or with a buffer it returns that or drops it.
   */
  if (mode == 2) {
    p->nt = 1;
    p->types[0] = (Type){.name = at, .count = 3, .symbol = 3, .kind = STRUCT};
    p->nfields = 3;
    for (unsigned k = 0; k < 3; k++) {
      p->field_type[k] = k ? BUFFER + U64 : U64;
      p->field_name[k] = (uint16_t)k;
    }
  }
  unsigned returns = !owners || pick(2) ? U64 : pick(2) ? taken : UNIT;
  p->ins[0] = (Inst){.op = PARAM,
                     .type = (unsigned char)(returns == U64 ? LOAN : taken),
                     .elem = returns == U64 || taken == HEAP ? U64 : 0,
                     .at = at};
  p->ins[1] = (Inst){.op = PARAM, .type = VIEW, .elem = U64, .at = at};
  p->ins[2] = (Inst){.op = CONSTANT, .type = U64, .at = at};
  p->count = FIRST;
  if (returns == UNIT)
    p->ins[2] = (Inst){.op = DROP, .at = at, .n = 1};
  p->blocks[0] = (Block){
      .at = at, .end = FIRST, .term = RETURN, .value = returns == U64 ? 2 : 0};
  p->f[0] = (Function){.name = at,
                       .end = FIRST,
                       .block_end = 1,
                       .arity = 2,
                       .symbol = 0,
                       .returns = (unsigned char)returns,
                       .elem = returns == HEAP ? U64 : 0};
  unsigned blocks = 1 + pick(MAXB), arity = pick(3);
  p->nb = ENTRY + blocks;
  p->ns = pick(3);
  for (unsigned s = 0; s < p->ns; s++)
    p->slots[s] = U64;
  /* The graph itself returns a number, a buffer or nothing. */
  unsigned result = !owners || pick(2)     ? U64
                    : !pick(2)             ? UNIT
                    : mode == 2 && pick(2) ? RECORD_
                                           : HEAP;
  uint64_t guess = 0, base = 0;
  Pair meet[MAXI];
  unsigned nmeet = 0;
  unsigned char ending[ENTRY + MAXB];
  unsigned given[ENTRY + MAXB], cap = owners ? MAXI : 43;
  unsigned regions = pick(3), entered = 0, open = 0, wanted[DEPTH];
  for (unsigned x = 0; x < arity; x++) {
    Inst i = {.op = PARAM,
              .type = owners && pick(2) ? HEAP
                      : pick(3)         ? LOAN
                                        : VIEW,
              .elem = U64,
              .at = at};
    if (mode == 2 && pick(2))
      i.type = RECORD_, i.elem = 0;
    p->ins[p->count++] = i;
  }
  for (unsigned x = FIRST; x < p->count; x++)
    guess = kept(p, guess, x);
  /* Two constants open the entry block, so that operands usually exist. */
  unsigned truth = p->count + 1;
  p->ins[p->count++] =
      (Inst){.op = CONSTANT, .type = U64, .at = at, .value = 1};
  p->ins[p->count++] =
      (Inst){.op = CONSTANT, .type = BOOL, .at = at, .value = 1};
  for (unsigned b = ENTRY; b < p->nb; b++) {
    Block *k = &p->blocks[b];
    k->at = at;
    k->first = b == ENTRY ? FIRST : p->count;
    for (unsigned n = pick(6); n && p->count < cap - 4; n--) {
      unsigned j = p->count, r, q;
      Inst i = {.at = at};
      switch (pick(mode == 2 ? 44 : owners ? 28 : 18)) {
      case 0:
        i = (Inst){.op = CONSTANT, .type = U64, .at = at};
        break;
      case 1:
        if (!p->ns)
          continue;
        i = (Inst){
            .op = LOAD, .type = U64, .at = at, .target = (uint16_t)pick(p->ns)};
        break;
      case 2:
        if (!p->ns)
          continue;
        i = (Inst){.op = STORE,
                   .elem = U64,
                   .at = at,
                   .n = 1,
                   .target = (uint16_t)pick(p->ns)};
        /* The operand may be a later register; it is chosen below. */
        break;
      case 3:
        i = (Inst){.op = ADD, .type = U64, .at = at, .n = 2};
        break;
      case 4:
        if (entered == regions || open == DEPTH)
          continue;
        i = (Inst){.op = REGION_ENTER, .at = at, .target = (uint16_t)++entered};
        wanted[open++] = entered;
        break;
      case 5:
        if (!open && pick(8))
          continue;
        if (!entered)
          continue;
        i = (Inst){.op = REGION_EXIT,
                   .at = at,
                   .target = (uint16_t)(open && pick(6) ? wanted[--open]
                                                        : 1 + pick(entered))};
        break;
      case 6:
        if (!entered)
          continue;
        i = (Inst){.op = ALLOC,
                   .elem = U64,
                   .type = OWN,
                   .at = at,
                   .n = 1,
                   .target = (uint16_t)(open && pick(6) ? wanted[open - 1]
                                                        : 1 + pick(entered))};
        break;
      case 7:
        i = (Inst){.op = ARRAY, .type = OWN, .elem = U64, .at = at, .value = 2};
        break;
      case 8:
        r = one_of(p, j, OWN, ARRAY);
        if (r == MAXI)
          continue;
        i = (Inst){.op = COPY, .type = OWN, .elem = U64, .at = at, .n = 1};
        i.arg[0] = (uint16_t)r;
        break;
      case 9:
      case 10:
        r = readable(p, j);
        if (r == MAXI)
          continue;
        i = (Inst){.op = LEN, .type = U64, .at = at, .n = 1};
        i.arg[0] = (uint16_t)r;
        break;
      case 11:
      case 12:
        r = readable(p, j);
        if (r == MAXI)
          continue;
        i = (Inst){.op = SLICE, .type = VIEW, .elem = U64, .at = at, .n = 3};
        i.arg[0] = (uint16_t)r;
        break;
      case 13:
      case 14:
        r = writable(p, j);
        if (r == MAXI)
          continue;
        i = (Inst){.op = BORROW, .type = LOAN, .elem = U64, .at = at, .n = 3};
        i.arg[0] = (uint16_t)r;
        break;
      case 15:
      case 16:
        r = one_of(p, j, p->ins[0].type, 0);
        if (owner(p->ins[0].type) && pick(6))
          r = some(p, guess, p->ins[0].type);
        q = pick(4) ? one_of(p, j, VIEW, 0) : one_of(p, j, LOAN, PARAM);
        /* Often the neighbouring window of the same storage. */
        if (r != MAXI && !owner(p->ins[r].type) && sliced(p, r) && pick(2) &&
            p->count < cap - 5) {
          i = p->ins[r];
          i.op = SLICE;
          i.type = VIEW;
          i.at = at;
          p->ins[p->count++] = i;
          meet[nmeet++] = (Pair){(uint16_t)r, (uint16_t)j};
          q = j;
        }
        if (r == MAXI || q == MAXI)
          continue;
        i = (Inst){.op = CALL,
                   .type = p->f[0].returns,
                   .elem = p->f[0].elem,
                   .at = at,
                   .n = 2};
        i.arg[0] = (uint16_t)r;
        i.arg[1] = (uint16_t)q;
        break;
      case 18:
      case 19:
      case 20:
        i = (Inst){.op = NEW, .type = HEAP, .elem = U64, .at = at, .n = 1};
        break;
      case 21:
      case 22:
        r = pick(8) ? some(p, guess, 0) : one_of(p, j, HEAP, 0);
        if (r == MAXI)
          continue;
        append(p, MOVE, p->ins[r].type, r, 0);
        guess = kept(p, guess, j);
        continue;
      case 23:
      case 24:
        r = pick(8) ? some(p, guess, 0) : one_of(p, j, HEAP, 0);
        if (r == MAXI)
          continue;
        append(p, DROP, 0, r, 0);
        guess = kept(p, guess, j);
        continue;
      case 25:
      case 26:
      case 27:
        r = pick(8) ? some(p, guess, 0) : one_of(p, j, HEAP, 0);
        q = r == MAXI ? r : one_of(p, j, p->ins[r].type, 0);
        if (r == MAXI || q == r || (guess >> q & 1 && pick(8)))
          continue;
        append(p, REFILL, 0, q, r);
        guess = kept(p, guess, j);
        continue;
      case 28:
      case 29:
      case 30:
      case 31:
      case 32:
      case 33:
      case 34:
      case 35:
      case 36:
      case 37:
      case 38:
      case 39:
      case 40:
      case 41:
      case 42:
      case 43:
        on_struct(p, guess);
        for (; j < p->count; j++)
          guess = kept(p, guess, j);
        continue;
      default:
        q = writable(p, j);
        if (q == MAXI)
          continue;
        i = (Inst){.op = SET, .elem = U64, .at = at, .n = 3};
        i.arg[0] = (uint16_t)q;
        break;
      }
      p->ins[p->count++] = i;
      guess = kept(p, guess, p->count - 1);
    }
    /* How the block ends is decided here, so that its buffers can follow. */
    unsigned last = b + 1 == p->nb;
    ending[b] = (unsigned char)(last ? 0 : pick(8));
    given[b] = owner(result) ? some(p, guess, result) : MAXI;
    if (b == ENTRY && ending[b])
      base = guess;
    uint64_t wants = ending[b]          ? base
                     : given[b] != MAXI ? UINT64_C(1) << given[b]
                                        : 0;
    for (unsigned r = FIRST; r < MAXI && pick(24); r++)
      if (guess & ~wants & UINT64_C(1) << r && p->count < cap) {
        unsigned to = some(p, wants & ~guess, p->ins[r].type);
        append(p, to == MAXI ? DROP : REFILL, 0, to == MAXI ? r : to, r);
        guess = kept(p, guess, p->count - 1);
      }
    guess = base;
    /* Usually close what is open before leaving, to keep graphs plausible. */
    while (open && p->count < cap && (b + 1 == p->nb || !pick(2)))
      p->ins[p->count++] = (Inst){
          .op = REGION_EXIT, .at = at, .target = (uint16_t)wanted[--open]};
    k->end = p->count;
  }
  /* Regions that were never entered are not counted, so nothing names them. */
  p->nr = entered;
  /* Scalar operands, mostly near and earlier, sometimes anywhere. */
  for (unsigned j = FIRST; j < p->count; j++) {
    Inst *i = &p->ins[j];
    unsigned from =
        i->op == ADD || i->op == STORE || i->op == ALLOC || i->op == NEW ? 0
        : i->op == SLICE || i->op == BORROW || i->op == SET              ? 1
                                                                         : i->n;
    for (unsigned a = from; a < i->n; a++) {
      unsigned r = pick(5) ? one_of(p, j, U64, 0) : MAXI;
      i->arg[a] = (uint16_t)(r != MAXI ? r : one_of(p, p->count, U64, 0));
    }
  }
  /* Neighbours share the bound between them, or nearly: the low bound of the
     second is the high bound of the first, or something made from it. */
  for (unsigned k = 0; k < nmeet; k++) {
    Inst *first = &p->ins[meet[k].a], *second = &p->ins[meet[k].b];
    bool swap = pick(2);
    uint32_t high = swap ? second->arg[2] : first->arg[2];
    for (unsigned j = FIRST; j < meet[k].b; j++)
      if (p->ins[j].op == ADD && p->ins[j].arg[0] == high && pick(2))
        high = (uint16_t)j;
    (swap ? first : second)->arg[1] = pick(6) ? high : second->arg[1];
  }
  for (unsigned b = ENTRY; b < p->nb; b++) {
    Block *k = &p->blocks[b];
    unsigned choice = ending[b];
    if (choice == 0) {
      k->term = RETURN;
      unsigned r = pick(4) ? one_of(p, k->end, U64, 0) : MAXI;
      k->value = (uint16_t)(r != MAXI ? r : one_of(p, p->count, U64, 0));
      if (owner(result))
        k->value =
            (uint16_t)(given[b] != MAXI ? given[b]
                                        : one_of(p, p->count, result, 0));
      if (result == UNIT || k->value == MAXI)
        k->value = 0;
    } else {
      /* Mostly forward, with some edges back or across. */
      unsigned forward = b + 1, far = ENTRY + 1 + pick(blocks - 1);
      k->term = choice < 4 ? JUMP : BRANCH;
      k->to = (uint16_t)(pick(4) ? forward : far);
      k->other = (uint16_t)(ENTRY + 1 + pick(blocks - 1));
      k->value = (uint16_t)truth;
    }
  }
  p->f[1] = (Function){.name = at,
                       .first = FIRST,
                       .end = p->count,
                       .block = ENTRY,
                       .block_end = p->nb,
                       .slot_end = p->ns,
                       .arity = arity,
                       .symbol = 1,
                       .returns = (unsigned char)result,
                       .elem = result == HEAP ? U64 : 0};
  p->ins[p->count] = (Inst){.op = CONSTANT, .type = U64, .at = at};
  p->blocks[p->nb] = (Block){.at = at,
                             .first = p->count,
                             .end = p->count + 1,
                             .term = RETURN,
                             .value = (uint16_t)p->count};
  p->f[2] = (Function){.name = at,
                       .first = p->count,
                       .end = p->count + 1,
                       .block = p->nb,
                       .block_end = p->nb + 1,
                       .slot = p->ns,
                       .slot_end = p->ns,
                       .symbol = 2,
                       .returns = U64};
  p->count++;
  p->nb++;
}

/* A chain of blocks laid out against the direction of control, with a value
   defined in the entry and used everywhere. */
static void reversed(IR *p, bool defined) {
  ir_blank(p, OPS, 4, BLOCKS, 64, 64);
  p->bytes = 4;
  p->terms = 1;
  p->nf = 1;
  p->nb = BLOCKS;
  p->ins[p->count++] =
      (Inst){.op = CONSTANT, .type = U64, .at = at, .value = 1};
  p->blocks[0] = (Block){.at = at, .end = 1, .term = JUMP, .to = BLOCKS - 1};
  for (unsigned b = 1; b < BLOCKS; b++) {
    Block *k = &p->blocks[b];
    *k = (Block){.at = at,
                 .first = p->count,
                 .term = b == 1 ? RETURN : JUMP,
                 .to = (uint16_t)(b - 1)};
    Inst i = {.op = EQ, .type = BOOL, .elem = U64, .at = at, .n = 2};
    p->ins[p->count++] = i;
    k->end = p->count;
  }
  /* The last block executed is the first laid out. */
  if (!defined)
    p->blocks[1].value = (uint16_t)(p->count);
  if (!defined) {
    Inst i = {.op = CONSTANT, .type = U64, .at = at};
    /* Defined only after its use: in the same block, past the return value. */
    p->ins[p->blocks[BLOCKS - 1].end++] = i;
    p->count++;
    p->ins[p->blocks[BLOCKS - 1].first].arg[0] =
        (uint16_t)(p->blocks[BLOCKS - 1].end - 1);
  }
  p->f[0] = (Function){
      .name = at, .end = p->count, .block_end = BLOCKS, .returns = U64};
}

int main(int argc, char **argv) {
  unsigned graphs = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 200000;
  seed = argc > 2 ? strtoull(argv[2], NULL, 10) : 1;
  static IR ir;
  unsigned accepted = 0, rejected = 0, skipped = 0, lending = 0, moving = 0,
           structs = 0, neighbours = 0;
  for (unsigned n = 0; n < graphs; n++) {
    uint64_t here = seed;
    generate(&ir, n % 4 > 2 ? 2 : n % 4);
    int want = model(&ir);
    if (!want) {
      skipped++;
      continue;
    }
    if (validate(&ir) != (want > 0)) {
      fprintf(stderr, "graph %u seed %" PRIu64 ": model says %s\n", n, here,
              want > 0 ? "valid" : "invalid");
      return 1;
    }
    for (unsigned j = 0; want > 0 && j < ir.count; j++)
      if (ir.ins[j].op == CALL) {
        lending++;
        break;
      }
    for (unsigned j = FIRST; want > 0 && j < ir.count; j++)
      if (ir.ins[j].type == HEAP) {
        moving++;
        break;
      }
    bool made = false, near = false;
    for (unsigned j = FIRST; want > 0 && j < ir.count; j++) {
      const Inst *i = &ir.ins[j];
      made |= i->op == MAKE || i->op == REPLACE;
      if (i->op == CALL && !owner(ir.ins[i->arg[0]].type)) {
        Root a = root_of(&ir, i->arg[0]), b = root_of(&ir, i->arg[1]);
        near |= a.reg == b.reg && a.part == b.part;
      }
    }
    structs += made;
    neighbours += near;
    if (want > 0)
      accepted++;
    else
      rejected++;
  }
  printf("flow: %u graphs, %u valid, %u invalid, %u over the state bound, %u "
         "valid with a call, %u valid with a buffer, %u valid with a struct "
         "made or changed, %u valid with two windows of one buffer lent\n",
         graphs, accepted, rejected, skipped, lending, moving, structs,
         neighbours);
  REQUIRE(structs > graphs / 100);
  REQUIRE(neighbours > graphs / 2000);
  REQUIRE(lending > graphs / 200);
  REQUIRE(moving > graphs / 50);
  REQUIRE(accepted > graphs / 20 && rejected > graphs / 20 &&
          skipped < graphs / 100);
  reversed(&ir, true);
  REQUIRE(validate(&ir));
  reversed(&ir, false);
  REQUIRE(!validate(&ir));
  return 0;
}
