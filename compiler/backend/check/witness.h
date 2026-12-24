#ifndef WITNESS_H
#define WITNESS_H
/* Shared by the parts of the witness and by nothing else. witness.c walks a
   function, machine.c follows its instructions and meaning.c says what EryIR
   requires of them. */
#include "backend/check/check.h"
#include "backend/check/term.h"
/* A term that belongs to the block being followed, or to an earlier one. */
typedef struct {
  Term term;
  uint32_t stamp;
} Cell;
/* What set the flags last. */
typedef enum { F_NONE, F_ADD, F_SUB, F_LOGIC, F_MUL, F_IMUL } Setter;
enum { GENERAL = 16, KEPT = 6 };
enum {
  R_AX,
  R_CX,
  R_DX,
  R_BX,
  R_SP,
  R_BP,
  R_SI,
  R_DI,
  R_8,
  R_9,
  R_10,
  R_11,
  R_12,
  R_13,
  R_14,
  R_15
};
struct Witness {
  const IR *p;
  const Layout *layout;
  const Claim *c;
  const Function *f;
  const char *reason;
  Terms terms;
  uint32_t stamp;    /* of the block being followed */
  Term reg[GENERAL]; /* what each register holds, 0 when that is not known */
  Cell *frame;       /* by word, from the entry stack pointer down */
  Cell *value;       /* by value of the function */
  struct {
    Setter by;
    Term a, b, result;
  } flags;
  unsigned depth; /* words from the entry stack pointer to rsp */
  unsigned saved; /* the first of them hold registers of the caller */
  unsigned char kept[KEPT];
  uint32_t at, end; /* the next instruction and the end of the block */
  uint32_t link;    /* the next link */
};
typedef enum {
  E_REFUSED,
  E_END,    /* of the code of the block */
  E_BRANCH, /* conditional: `when` */
  E_JUMP,
  E_CALL,  /* followed, with the registers as they were before */
  E_LEAVE, /* the first instruction of a return, not yet followed */
} EventKind;
typedef struct {
  EventKind kind;
  Term when;
  uint32_t to; /* an offset, or the target of a call */
} Event;
/* Keeps the first reason and returns false. */
bool refuse(Witness *, const char *);
/* machine.c. Follows instructions up to one that leaves the straight line. */
Event step_machine(Witness *);
/* The first instructions of a function, up to its first block. */
bool prologue(Witness *);
/* From E_LEAVE to the end of the block. */
bool epilogue(Witness *);
/* The n-th argument of a call as it stands, or 0. */
Term passed(const Witness *, unsigned n);
/* What a call leaves: nothing in the registers it may use, nor in the words
   that held its arguments. */
void returned(Witness *, unsigned arguments, Term result);
/* The cell that a claim names, or NULL. */
Term *place_of(Witness *, uint32_t place);
bool is_kept(unsigned reg);
/* The register of an argument below 6. */
extern const unsigned char argument_register[6];
/* meaning.c. One instruction or terminator of EryIR against the code. */
bool follow(Witness *, unsigned at);
bool conclude(Witness *, const Block *);
/* The term of a register in this block, or 0. */
Term known(Witness *, unsigned reg);
/* witness.c. The branch that leaves for a block, or for a trap. */
bool reaches(Witness *, unsigned block);
bool traps(Witness *, uint32_t to, unsigned code, Span);
#endif
