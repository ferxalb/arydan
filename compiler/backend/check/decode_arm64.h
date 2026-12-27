#ifndef DECODE_ARM64_H
#define DECODE_ARM64_H
/* The ARM64 instructions that generated functions may contain, read back from
   bytes. Private to the witness. A few that only mean something together, such
   as a constant in several parts, are read as one. No jump leads to the middle
   of one, since every jump has to reach a block or a trap where the witness
   starts to read. Whatever is not listed is refused and not guessed at. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef enum {
  A_CONSTANT = 1, /* d = value */
  A_ADD,          /* d = n + (m << shift) or value, and so on */
  A_SUB,
  A_AND,
  A_OR,
  A_XOR,
  A_NOT, /* d = ~m */
  A_MUL,
  A_HIGH,    /* the upper half of an unsigned product */
  A_PRODUCT, /* d = n * m, and the flags say whether it has a sign too many */
  A_UDIV,
  A_SDIV,
  A_REST, /* d = a - n * m */
  A_SHL,
  A_SHR,
  A_SAR,
  A_EXTEND, /* d = the low bytes of n */
  A_SET,    /* d = whether cc holds */
  A_LOAD,   /* d = bytes at n + (m << shift) + value */
  A_STORE,
  A_LOAD_TWO, /* d and a from n + value on, the stack */
  A_STORE_TWO,
  A_FILL, /* x3 words at x0 become 0 */
  A_COPY, /* x3 words at x0 become those at x1. x16 is lost */
  A_PUT,  /* the copy of many bytes */
  A_FIND,
  A_COUNT,
  A_EQ,
  A_PREFIX,
  A_JUMP,
  A_BRANCH, /* if cc holds */
  A_CALL,
  A_RETURN,
  A_STOP
} ArmOp;
enum { A_ZERO = 31, A_STACK }; /* as numbers of registers */
typedef struct {
  ArmOp op;
  unsigned char d, n, m, a;
  bool number; /* value stands for m */
  bool flags, sign, indexed;
  unsigned char bytes, shift, cc;
  uint64_t value;
  int32_t distance; /* of a jump: from its first byte */
} Arm;
/* The length of what stands at `code`, or 0 if the first n bytes do not start
   with one of those above. */
unsigned decode_arm64(const unsigned char *code, size_t n, Arm *);
#endif
