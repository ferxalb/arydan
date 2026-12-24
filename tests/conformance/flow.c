/* The validator's path conditions against a model that shares no code with it.

   Random small control-flow graphs are built directly in EryIR, structurally
   sound by construction, so that only the path conditions of
   docs/internals/ir.md decide acceptance. The model explores every reachable
   combination of block, open regions, defined registers, stale views and stored
   slots, one path state at a time, with no meet and no iteration to a fixed
   point. validate must agree with it on every graph.

   flow_test [GRAPHS] [SEED] */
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
/* The graph under test is function 1. Function 0 is a callee that takes an
   exclusive and a shared slice, and function 2 is main. */
enum { MAXB = 7, MAXI = 43, DEPTH = 4, STATES = 1 << 16 };
enum { FIRST = 3, ENTRY = 1 }; /* its first register and block */

static uint64_t seed;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static bool stored_type(unsigned t) {
  return t == OWN || t == VIEW || t == LOAN;
}
static bool window(unsigned t) { return t == VIEW || t == LOAN; }

/* The model. Instructions, blocks and regions are few enough for one bit each.
 */
typedef struct {
  uint64_t defined, stale, slots;
  unsigned block, depth;
  unsigned char open[DEPTH];
} State;
static State states[STATES];
static uint32_t table[2 * STATES];

static unsigned root_of(const IR *p, unsigned r) {
  while (p->ins[r].op == SLICE || p->ins[r].op == BORROW)
    r = p->ins[r].arg[0];
  return r;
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
        for (unsigned a = 0; a < i->n; a++) {
          unsigned r = i->arg[a];
          if (!(s.defined >> r & 1) ||
              (window(p->ins[r].type) && s.stale >> r & 1))
            return -1;
        }
      }
      unsigned written = MAXI;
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
            const Inst *from = &p->ins[root_of(p, r)];
            if (from->op == ALLOC && from->target == i->target)
              s.defined &= ~(UINT64_C(1) << r);
          }
        continue;
      case ALLOC:
        if (!s.depth || s.open[s.depth - 1] != i->target)
          return -1;
        written = j;
        break;
      case ARRAY:
      case COPY:
        written = j;
        break;
      case SET:
        written = i->arg[0];
        break;
      case SLICE:
      case BORROW:
        s.stale &= ~(UINT64_C(1) << j);
        break;
      default:
        break;
      }
      /* The storage each effect writes: a CALL writes through its loan, which
         nothing else it is given may reach. */
      if (i->op == CALL) {
        written = root_of(p, i->arg[0]);
        if (root_of(p, i->arg[1]) == written)
          return -1;
      }
      if (written != MAXI)
        for (unsigned r = 0; r < p->count; r++)
          if (window(p->ins[r].type) && r != written &&
              root_of(p, r) == written)
            s.stale |= UINT64_C(1) << r;
      if (i->op != SET)
        s.defined |= UINT64_C(1) << j;
    }
    if (b->term != JUMP && !(s.defined >> b->value & 1))
      return -1;
    if (b->term == RETURN) {
      if (s.depth)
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
        reached++;
      } else if (depth[t.block] != (int)t.depth ||
                 memcmp(seen[t.block], t.open, t.depth))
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
  unsigned r = pick(3) ? one_of(p, j, VIEW, 0) : one_of(p, j, LOAN, PARAM);
  return pick(2) ? r : one_of(p, j, OWN, 0);
}
static unsigned writable(const IR *p, unsigned j) {
  return pick(2) ? one_of(p, j, OWN, 0) : one_of(p, j, LOAN, PARAM);
}
static void generate(IR *p) {
  memset(p, 0, sizeof *p);
  p->bytes = 4;
  p->terms = 1;
  p->nf = 3;
  p->main_id = 2;
  /* The callee. */
  p->ins[0] = (Inst){.op = PARAM, .type = LOAN, .elem = U64, .at = at};
  p->ins[1] = (Inst){.op = PARAM, .type = VIEW, .elem = U64, .at = at};
  p->ins[2] = (Inst){.op = CONSTANT, .type = U64, .at = at};
  p->count = FIRST;
  p->blocks[0] = (Block){.at = at, .end = FIRST, .term = RETURN, .value = 2};
  p->f[0] = (Function){.name = at,
                       .end = FIRST,
                       .block_end = 1,
                       .arity = 2,
                       .symbol = 0,
                       .returns = U64};
  unsigned blocks = 1 + pick(MAXB), arity = pick(3);
  p->nb = ENTRY + blocks;
  p->ns = pick(3);
  for (unsigned s = 0; s < p->ns; s++)
    p->slots[s] = U64;
  unsigned regions = pick(3), entered = 0, open = 0, wanted[DEPTH];
  for (unsigned x = 0; x < arity; x++)
    p->ins[p->count++] = (Inst){
        .op = PARAM, .type = pick(3) ? LOAN : VIEW, .elem = U64, .at = at};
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
    for (unsigned n = pick(6); n && p->count < MAXI - 4; n--) {
      unsigned j = p->count, r, q;
      Inst i = {.at = at};
      switch (pick(18)) {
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
        r = one_of(p, j, LOAN, 0);
        q = pick(4) ? one_of(p, j, VIEW, 0) : one_of(p, j, LOAN, PARAM);
        if (r == MAXI || q == MAXI)
          continue;
        i = (Inst){.op = CALL, .type = U64, .at = at, .n = 2};
        i.arg[0] = (uint16_t)r;
        i.arg[1] = (uint16_t)q;
        break;
      default:
        q = writable(p, j);
        if (q == MAXI)
          continue;
        i = (Inst){.op = SET, .elem = U64, .at = at, .n = 3};
        i.arg[0] = (uint16_t)q;
        break;
      }
      p->ins[p->count++] = i;
    }
    /* Usually close what is open before leaving, to keep graphs plausible. */
    while (open && p->count < MAXI && (b + 1 == p->nb || !pick(2)))
      p->ins[p->count++] = (Inst){
          .op = REGION_EXIT, .at = at, .target = (uint16_t)wanted[--open]};
    k->end = p->count;
  }
  /* Regions that were never entered are not counted, so nothing names them. */
  p->nr = entered;
  /* Scalar operands, mostly near and earlier, sometimes anywhere. */
  for (unsigned j = FIRST; j < p->count; j++) {
    Inst *i = &p->ins[j];
    unsigned from = i->op == ADD || i->op == STORE || i->op == ALLOC    ? 0
                    : i->op == SLICE || i->op == BORROW || i->op == SET ? 1
                                                                        : i->n;
    for (unsigned a = from; a < i->n; a++) {
      unsigned r = pick(5) ? one_of(p, j, U64, 0) : MAXI;
      i->arg[a] = (uint16_t)(r != MAXI ? r : one_of(p, p->count, U64, 0));
    }
  }
  for (unsigned b = ENTRY; b < p->nb; b++) {
    Block *k = &p->blocks[b];
    unsigned last = b + 1 == p->nb, choice = last ? 0 : pick(8);
    if (choice == 0) {
      k->term = RETURN;
      unsigned r = pick(4) ? one_of(p, k->end, U64, 0) : MAXI;
      k->value = (uint16_t)(r != MAXI ? r : one_of(p, p->count, U64, 0));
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
                       .returns = U64};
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
  memset(p, 0, sizeof *p);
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
  unsigned graphs = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 100000;
  seed = argc > 2 ? strtoull(argv[2], NULL, 10) : 1;
  static IR ir;
  unsigned accepted = 0, rejected = 0, skipped = 0, lending = 0;
  for (unsigned n = 0; n < graphs; n++) {
    uint64_t here = seed;
    generate(&ir);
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
    if (want > 0)
      accepted++;
    else
      rejected++;
  }
  printf("flow: %u graphs, %u valid, %u invalid, %u over the state bound, %u "
         "valid with a loan\n",
         graphs, accepted, rejected, skipped, lending);
  REQUIRE(lending > graphs / 200);
  REQUIRE(accepted > graphs / 20 && rejected > graphs / 20 &&
          skipped < graphs / 100);
  reversed(&ir, true);
  REQUIRE(validate(&ir));
  reversed(&ir, false);
  REQUIRE(!validate(&ir));
  return 0;
}
