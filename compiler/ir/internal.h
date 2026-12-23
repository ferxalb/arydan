#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
/* OWN is owning element storage, VIEW a read-only window onto it and LOAN an
   exclusive writable window that lasts for one call. Elements are
   always u64. None can be held in a slot or returned. */
enum { U64 = 1, BOOL, OWN, VIEW, LOAN };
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
  SET,   /* owner, index, value */
  SLICE, /* a VIEW */
  BORROW /* a LOAN, only ever an argument of a call */
};
enum { JUMP = 1, BRANCH, RETURN };
/* The most dataflow words the validator keeps for one block: one bit per
   register and slot, then one bit per register for stale windows. */
enum { FLOW = (OPS + SLOTS + 63) / 64 + (OPS + 63) / 64 };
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
  uint16_t inferred; /* one bit per parameter, then the result at bit ARGS */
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
typedef enum { IR_VALID, IR_INVALID, IR_NO_MEMORY } Verdict;
Verdict check_ir(const IR *);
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
