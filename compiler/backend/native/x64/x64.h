#ifndef X64_H
#define X64_H
/* The instructions of one function between selection and encoding. Private to
   this directory. Every operand is final: a register, a word of the frame or a
   constant. rax, rcx and rdx are never lent out, so any operation can load
   through them, and no instruction needs a register that does not exist. */
#include "backend/native/native.h"
enum {
  RAX,
  RCX,
  RDX,
  RBX,
  RSP,
  RBP,
  RSI,
  RDI,
  R8,
  R9,
  R10,
  R11,
  R12,
  R13,
  R14,
  R15
};
typedef enum {
  M_MOV, /* to, from. A constant 0 also clears the flags */
  M_ADD,
  M_OR,
  M_AND,
  M_SUB,
  M_XOR,
  M_CMP,
  M_TEST, /* to with itself */
  M_IMUL, /* to = to * from, or to = from * value */
  M_IMUL3,
  M_MUL,
  M_DIV,
  M_IDIV,
  M_NEG,
  M_NOT,
  M_CQO,
  M_SHL, /* by rcx or by a constant */
  M_SHR,
  M_SAR,
  M_SET,    /* the low byte of `to`, by cc */
  M_EXTEND, /* to = the low `bytes` of from, with the sign if `sign` */
  M_JUMP,   /* to `label`, if cc says so or always */
  M_CALL,   /* the function `label`, or the trap routine */
  M_RET,
  M_PUSH,
  M_POP,
  M_STOP, /* int3 */
  M_LABEL
} MachineOp;
enum { ALWAYS = 16 };
enum { /* condition codes of the architecture */
       CC_O = 0,
       CC_B = 2,
       CC_AE = 3,
       CC_E = 4,
       CC_NE = 5,
       CC_BE = 6,
       CC_A = 7,
       CC_L = 12,
       CC_GE = 13,
       CC_LE = 14,
       CC_G = 15
};
typedef enum { REGISTER, STACK, NUMBER } OperandKind;
typedef struct {
  OperandKind kind;
  union {
    uint32_t reg;
    uint32_t offset; /* bytes above rsp */
    uint64_t value;
  };
} Operand;
typedef struct {
  unsigned char op, cc, bytes, length; /* the last is the encoder's */
  bool sign;
  uint32_t label; /* a block, `blocks` + a trap, or the trap routine */
  Operand to, from;
  uint64_t value;
} Machine;
struct Selection {
  const IR *p;
  Work *w;
  Machine *code;
  uint32_t n, room;
  struct TrapSite {
    uint32_t what[2];
  } *trap;
  uint32_t traps, trap_room;
  uint32_t *label; /* the encoder's: offsets of blocks and traps */
  bool overflow;   /* more instructions than were reckoned with */
};
#endif
