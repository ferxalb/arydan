#ifndef DECODE_H
#define DECODE_H
/* The x86-64 instructions that generated functions may contain, read back from
   bytes. Private to the witness. The decoder knows one encoding for each of
   them, the shortest, so a prefix, an address form or an opcode that nothing
   here should have produced is refused and not guessed at. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef enum {
  D_MOV = 1,
  D_EXT, /* from bytes low bytes, sign or zero extended to 64 bits */
  D_ADD,
  D_OR,
  D_AND,
  D_SUB,
  D_XOR,
  D_CMP,
  D_TEST,
  D_IMUL, /* a = b * c */
  D_MUL,  /* rdx:rax = rax * b */
  D_DIV,
  D_IDIV,
  D_NEG,
  D_NOT,
  D_CQO,
  D_SHL,
  D_SHR,
  D_SAR,
  D_SETCC,
  D_JCC,
  D_JMP,
  D_CALL,
  D_RET,
  D_PUSH,
  D_POP,
  D_INT3,
  D_LEA,   /* a = the address of b */
  D_STORE, /* the low bytes of b into memory, fewer than 8 */
  D_FILL,  /* rcx words at rdi become rax */
  D_COPY   /* rcx words at rdi become those at rsi */
} DecodedOp;
typedef enum { AT_NONE, AT_REG, AT_STACK, AT_VALUE, AT_MEMORY } At;
/* A register, the stack at a distance from rsp, a constant of 64 bits, or
   memory at reg + index * scale + offset, where a scale of 0 means no index. */
typedef struct {
  uint64_t value;
  int32_t offset;
  unsigned char at; /* At */
  unsigned char reg, index, scale;
} Where;
typedef struct {
  DecodedOp op;
  Where a, b, c; /* the destination first */
  unsigned char cc;
  unsigned char bytes; /* D_EXT and D_STORE: how many are kept */
  bool sign;           /* D_EXT */
  int32_t distance;    /* D_JCC, D_JMP and D_CALL: from the next instruction */
} Decoded;
/* The length of the instruction at `code`, or 0 if the first n bytes do not
   start with one of those above. */
unsigned decode(const unsigned char *code, size_t n, Decoded *);
#endif
