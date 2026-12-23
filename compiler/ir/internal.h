#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
enum { U64 = 1 };
enum { PARAM = 1, CONST64, ADD, CALL };
typedef struct {
  Span at;
  unsigned char op, type, n;
  uint16_t target;
  union {
    uint64_t value;
    uint16_t arg[ARGS];
  };
} Inst;
typedef struct {
  Span name;
  unsigned first, end, result, arity, symbol;
} Function;
typedef struct {
  Function f[FUNCS];
  Inst ins[OPS];
  unsigned nf, count, main_id, bytes, terms;
} IR;
struct Program {
  IR ir;
};
bool validate(const IR *);
bool parse(IR *, const unsigned char *, Error *);
int resolve(const IR *, unsigned);
#endif
