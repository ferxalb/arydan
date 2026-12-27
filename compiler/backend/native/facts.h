/* Shared by the three files that decide what native code may leave out:
   orders.c compares values, facts.c follows the instructions of a block, and
   carry.c takes what is known from one block to the next. All of it belongs to
   one Inference, which carry.c fills for one function at a time. Private to
   them. */
#ifndef NATIVE_FACTS_H
#define NATIVE_FACTS_H
#include "backend/native/native.h"
#define FAR (INT64_C(1) << 60)
#define UNREACHED INT64_MIN
enum {
  RELEVANT = 96, /* instructions of a block that anything is learned from */
  EDGES = 128,
  NODES = 160,
  NAMES = 12,  /* values that facts speak of */
  KNOWNS = 12, /* elements, and divisions, at hand in a block */
  CARRIED = 4, /* and of each at the start of one */
  ORDERS = FACTS - 2 * CARRIED,
  ROUNDS = 12
};
_Static_assert((unsigned)ORDERS < FACTS, "facts of a block");
/* Node `node` and `add` more. */
typedef struct {
  uint32_t node;
  int64_t add;
} Ref;
#define ZERO NOWHERE
typedef struct {
  int64_t by;
  uint32_t from, to, fact; /* the fact of the block that it is, or NOWHERE */
} Edge;
/* Storage at address `base` holds `value` at `index`, both as values that are
   the same whenever they have the same number. */
typedef struct {
  uint32_t base, index, value, fact;
  uint64_t constant; /* the index, if `index` is NOWHERE */
  Ref at;            /* the index in the block being walked */
  unsigned char type;
  bool array; /* of the frame */
} Held;
/* A division, and the one that has its other result once there is one. */
typedef struct {
  uint32_t x, d, at, other, fact;
  uint64_t constant; /* the divisor, if `d` is NOWHERE */
} Divided;
typedef struct {
  Fact order[ORDERS];
  Held held[CARRIED];
  /* x and d are names at the start of the block. */
  Divided divided[CARRIED];
  uint8_t orders, helds, divideds;
  uint32_t alive; /* one bit for each order that every way in shows */
  bool entered, dirty;
  unsigned char walks;
  uint32_t ways;   /* how many edges lead here */
  uint32_t gone;   /* one bit for each name that may have no value here, or
                      whose storage may not exist */
  uint32_t needed; /* one bit for each: orders, elements, divisions */
  /* For each of those of the next two blocks, what it rests on here. */
  uint32_t rests[2][FACTS];
} Entry;
_Static_assert((unsigned)ORDERS + 2 * CARRIED <= 32, "one bit each");
struct Inference {
  Work *w;
  Entry *entry; /* by block */
  /* By value, for the block being walked if `stamp` says so. */
  Ref *ref;
  uint32_t *same, *stamp, *number;
  uint32_t now, block;
  uint32_t node[NODES], nnodes;
  int64_t far[NODES];
  /* `far` is for `from`, and still right if no edge came or went. */
  uint32_t from;
  bool fresh, sound;
  bool alone; /* no edge starts at `from`: nothing is known and `far` is not set
               */
  uint32_t first[NODES]; /* no edge before this one starts at a node */
  uint32_t by[NODES];    /* the edge that the best way to a node ends with */
  Edge edge[EDGES];
  uint32_t nedges, relevant;
  Held held[KNOWNS];
  Divided divided[KNOWNS];
  uint32_t helds, divideds;
  uint32_t name[NAMES], names;
  /* The register that a name is the length of, or NOWHERE, and what of its kind
     the witness forgets when. */
  uint32_t owner[NAMES], gone;
  bool owners; /* whether any name has one */
  /* Where the facts are marked that a conclusion rests on, or NULL. */
  uint32_t *needs;
};

static inline uint32_t slot_value(const Work *w, const Inst *i) {
  return w->slot_base[i->target - w->f->slot];
}

/* What a value is in this block. One that the block has not made is itself. */
static inline Ref ref_of(const Inference *s, uint32_t v) {
  return s->stamp[v] == s->now ? s->ref[v] : (Ref){v, 0};
}
static inline uint32_t same_of(const Inference *s, uint32_t v) {
  return s->stamp[v] == s->now ? s->same[v] : v;
}
static inline void define(Inference *s, uint32_t v, Ref r, uint32_t same) {
  s->stamp[v] = s->now;
  s->ref[v] = r;
  s->same[v] = same;
}
static inline void fresh(Inference *s, uint32_t v) {
  define(s, v, (Ref){v, 0}, v);
}
static inline Ref whole(uint64_t v, uint32_t otherwise) {
  return v <= (uint64_t)FAR ? (Ref){ZERO, (int64_t)v} : (Ref){otherwise, 0};
}
static inline Ref operand(const Inference *s, unsigned reg) {
  uint64_t v;
  uint32_t x = value_of(s->w, reg);
  return constant_value(s->w, reg, &v) ? whole(v, x) : ref_of(s, x);
}
static inline bool numeral(Ref r) { return r.node == ZERO; }

/* orders.c. An order says that x + k <= y. `fact` is the claimed one that it
   is, or NOWHERE. The questions are for what the orders so far show. */
void order(Inference *, Ref x, int64_t k, Ref y, uint32_t fact);
bool distances(Inference *, uint32_t from);
int64_t best(const Inference *, uint32_t node);
void needs_fact(Inference *, uint32_t fact);
void rests_on(Inference *, uint32_t node);
bool ordered(Inference *, Ref x, int64_t k, Ref y);
/* Whether a + b, or a * b, stays below 2^64 (or `limit`). */
bool sums(Inference *, Ref a, Ref b);
bool sums_within(Inference *, Ref a, Ref b, uint64_t limit);
bool within(Inference *, Ref a, uint64_t limit);
bool multiplies(Inference *, Ref a, Ref b);

/* facts.c. */
void infer_instruction(Inference *, unsigned at);
void infer_branch(Inference *, const Block *, bool taken);
/* Whether a conversion keeps every value. */
bool converts_all(const Work *, const Inst *);
#endif
