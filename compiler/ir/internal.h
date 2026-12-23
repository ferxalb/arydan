#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
enum { U64 = 1, BOOL };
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
  CALL
};
enum { JUMP = 1, BRANCH, RETURN };
/* One bit per register and per slot, for the validator's dataflow. */
enum { FACTS = (OPS + SLOTS + 63) / 64 };
typedef struct {
  Span at;
  unsigned char op, type, n;
  uint16_t target; /* callee for CALL, slot for LOAD and STORE */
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
  unsigned nf, count, nb, ns, main_id, bytes, terms;
} IR;
struct Program {
  IR ir;
};
/* scratch holds BLOCKS * FACTS words. */
bool validate_with(const IR *, uint64_t *scratch);
bool validate(const IR *);
bool parse(IR *, const unsigned char *, Error *);
int resolve(const IR *, unsigned);
bool evaluate_fuel(const Program *, uint64_t fuel, uint64_t *, Error *);
#endif
