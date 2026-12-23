#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
/* OWN is owning element storage, VIEW a read-only window onto it. Elements are
   always u64. Neither can be held in a slot or returned. */
enum { U64 = 1, BOOL, OWN, VIEW };
enum {
  PARAM = 1,
  CONSTANT,
  ADD,
  SUB,
  MUL,
  DIV,
  REM,
  EQ,
  NE,
  LT,
  LE,
  GT,
  GE,
  NOT,
  LOAD,
  STORE,
  CALL,
  REGION_ENTER,
  REGION_EXIT,
  ALLOC, /* zeroed buffer in the innermost region */
  ARRAY, /* zeroed fixed array of value elements */
  COPY,  /* independent copy of a fixed array */
  LEN,
  INDEX,
  SET, /* owner, index, value */
  SLICE
};
enum { JUMP = 1, BRANCH, RETURN };
/* Validator dataflow words per block: one bit per register and slot that is
   defined on every path, then one bit per register for views that may have seen
   a write since they were made. */
enum {
  FACTS = (OPS + SLOTS + 63) / 64,
  STALE = (OPS + 63) / 64,
  FLOW = FACTS + STALE
};
typedef struct {
  Span at;
  unsigned char op, type, n;
  /* callee for CALL, slot for LOAD and STORE, region for ALLOC and
     REGION_ENTER and REGION_EXIT */
  uint16_t target;
  union {
    uint64_t value;
    uint16_t arg[ARGS];
  };
} Inst;
typedef struct {
  Span at;
  unsigned first, end;
  unsigned char term;
  uint16_t value, to, other;
} Block;
typedef struct {
  Span name;
  unsigned first, end, block, block_end, slot, slot_end, arity, symbol;
  unsigned char returns;
} Function;
typedef struct {
  Function f[FUNCS];
  Inst ins[OPS];
  Block blocks[BLOCKS];
  unsigned char slots[SLOTS];
  unsigned nf, count, nb, ns, nr, main_id, bytes, terms; /* regions are 1..nr */
} IR;
struct Program {
  IR ir;
};
/* scratch holds BLOCKS * FLOW words. */
bool validate_with(const IR *, uint64_t *scratch);
bool validate(const IR *);
bool parse(IR *, const unsigned char *, Error *);
int resolve(const IR *, unsigned);
bool evaluate_fuel(const Program *, uint64_t fuel, uint64_t *, Error *);
/* Test seam: fail one host allocation and count allocations and releases. */
typedef struct {
  uint64_t fuel;
  unsigned fail_at; /* 1-based allocation that reports host failure, 0 never */
  unsigned allocations, releases;
} Run;
bool evaluate_run(const Program *, Run *, uint64_t *, Error *);
#endif
