#ifndef VALIDATOR_H
#define VALIDATOR_H
/* Shared by the parts of the validator and by nothing else. validate.c checks
   the tables and drives the rest, rules.c each instruction by itself and flow.c
   the conditions that depend on paths and separate.c the ranges that one call
   reaches. */
#include "ir/internal.h"
/* Validator workspace. The per-register arrays have one entry per instruction
   of the program and the per-block arrays one per block.

   A function's dataflow state is `facts` words (one bit per register, then one
   per slot, both counted from the function's first: defined and live on every
   path, where a buffer is live while its register owns it) followed by `stale`
   words (one bit per register: a window that may have seen a write since it was
   made). */
typedef struct {
  const IR *p;
  const Function *f;
  const Layout *layout;
  uint32_t *root;      /* the storage a register names, as an origin */
  uint32_t *view_head; /* by owner or parameter: windows made from it, linked by
                          view_next */
  uint32_t *view_next;
  uint32_t *region_next; /* the storage a region releases */
  uint32_t *extent;      /* elements of an ARRAY or COPY. Later, by separate.c,
                            the first LOAD in a block with the same value */
  uint32_t *open;        /* by block: the innermost region on entry */
  uint32_t *order;       /* blocks in reverse postorder */
  uint32_t *stack;       /* depth-first search */
  uint32_t *cost;        /* by function: what it expands to */
  uint32_t *depth;       /* by function: functions active while it runs */
  unsigned char *mark;   /* by block: visited, then pending or reached */
  uint32_t region_head[REGIONS + 1];
  uint32_t parent[REGIONS + 1];
  unsigned slots; /* bit of the function's first slot */
  unsigned facts, stale;
  unsigned char *windows; /* by function: it has a VIEW or a LOAN, which only a
                             parameter, a SLICE and a BORROW are */
  bool structs;     /* the program declares an owning struct */
  bool loans;  /* the function makes or passes on an exclusive loan, or gives
                  something it owns away */
  bool owners; /* it has registers that can own something */
} Flow;
/* An origin is the owner or parameter that a window reaches, with the index of
   one buffer if that is an owning struct. Every buffer of a program is one
   origin, and two origins of one activation never share an element. */
enum { ORIGIN_BITS = 24, ORIGIN_REG = (1 << ORIGIN_BITS) - 1 };
_Static_assert(PROGRAM_OPS <= 1 << ORIGIN_BITS &&
                   HANDLES <= 1 << (32 - ORIGIN_BITS),
               "an origin fits 32 bits");
static inline bool region(const IR *p, unsigned id) {
  return id && id <= p->nr;
}
#define NONE UINT32_MAX /* the end of a list of registers */
/* Bit sets of dataflow facts. */
static inline bool has(const uint64_t *set, unsigned bit) {
  return (set[bit / 64] >> (bit % 64)) & 1;
}
static inline void add(uint64_t *set, unsigned bit) {
  set[bit / 64] |= UINT64_C(1) << (bit % 64);
}
static inline void drop(uint64_t *set, unsigned bit) {
  set[bit / 64] &= ~(UINT64_C(1) << (bit % 64));
}
static inline bool inside(Span s, unsigned n) {
  return s.start < s.end && s.end <= n;
}
/* graph.c. The import table, and one identity for each name and instance. */
bool valid_modules(const IR *);
Verdict valid_identities(const IR *);
/* rules.c. The instructions and the terminator of a block of function k, whose
   ranges are checked. `used` counts the operand pool, which MAKE instructions
   consume in order. */
bool valid_block(const IR *, const Layout *, unsigned k, const Block *,
                 unsigned *used);
bool valid_result(const IR *, const Function *);
/* flow.c. set_widths comes first and says how many words a state has, then
   trace_origins. scratch holds one state for each block. */
void set_widths(Flow *);
void trace_origins(Flow *);
bool valid_paths(Flow *, uint64_t *scratch);
/* separate.c. Whether every call keeps the storage it lends or gives away apart
   from its other arguments. Needs trace_origins. */
bool valid_separation(Flow *);
#endif
