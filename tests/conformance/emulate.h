#ifndef EMULATE_H
#define EMULATE_H
/* A processor for the bytes of the native runtimes, written for tests alone. It
   knows the integer instructions of x86-64 that a runtime is made of and their
   neighbours and the moves of 16 bytes, keeps account of which flags have a
   value, and asks for every byte of memory whether it may be read or written.
   What it does not know stops it. It runs nothing on the host and so works on
   every one. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { AX, CX, DX, BX, SP, BP, SI, DI, GENERAL_REGISTERS = 16 };
enum { FLAG_C = 1, FLAG_Z = 2, FLAG_S = 4, FLAG_O = 8, FLAG_ALL = 15 };
typedef enum {
  RAN,         /* one instruction */
  STOP_TRAP,   /* ud2 */
  STOP_SYSTEM, /* a system call: rip is behind it, and the caller answers */
  STOP_CODE,   /* rip has left the code */
  BAD_MEMORY,  /* an access that is not allowed */
  BAD_FLAGS,   /* a condition on a flag without a value */
  BAD_DIVIDE,
  UNKNOWN /* an instruction outside of what is known here */
} Ran;
typedef struct Emulated Emulated;
/* The byte at an address, for a read or a write, or NULL if that is not
   allowed. */
typedef unsigned char *Reach(void *context, uint64_t at, bool write);
struct Emulated {
  uint64_t reg[GENERAL_REGISTERS];
  uint64_t rip; /* an offset into `code`, or an address outside of it */
  unsigned flags, valid;
  const unsigned char *code;
  size_t size;
  Reach *reach;
  void *context;
  unsigned char (*vector)[16]; /* xmm0 and on, or NULL if there are none */
};
/* Follows one instruction. */
Ran emulate(Emulated *);
/* The length of the instruction at an offset, 0 if it is unknown. Nothing
   changes. `immediate` and `displacement` are where the last bytes of each kind
   are and how many, 0 without them. */
typedef struct {
  unsigned length;
  unsigned immediate, immediates;
  unsigned displacement, displacements;
  bool conditional; /* a jump, with the condition in the byte at `opcode` */
  unsigned opcode;
} Form;
Form form_at(const unsigned char *code, size_t size, size_t at);
/* Whether two codes are the same instruction, written in two ways: with bits
   that its form ignores, or with two registers in the other order. */
bool same_instruction(const unsigned char *, const unsigned char *,
                      size_t size);
#endif
