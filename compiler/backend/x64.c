#include "ir/internal.h"
#include <inttypes.h>

static const char *mnemonic(unsigned op) {
  switch (op) {
  case WADD:
    return "addq";
  case WSUB:
    return "subq";
  case WMUL:
    return "imulq";
  case BAND:
    return "andq";
  case BOR:
    return "orq";
  case BXOR:
    return "xorq";
  default:
    return NULL;
  }
}

/* One caller-saved register per definition, no spills. Only accept a
   straight-line leaf whose operations cannot trap. */
bool emit_x64_body(const Program *program, FILE *out) {
  static const char *const reg[] = {"%rax", "%rcx", "%rdx", "%rsi", "%rdi",
                                    "%r8",  "%r9",  "%r10", "%r11"};
  const IR *ir = &program->ir;
  if (ir->nf != 1 || ir->nb != 1 || ir->count > sizeof reg / sizeof reg[0])
    return false;
  const Block *b = &ir->blocks[0];
  if (b->term != RETURN || b->value >= ir->count)
    return false;
  for (unsigned i = 0; i < ir->count; ++i) {
    const Inst *x = &ir->ins[i];
    if (x->type != U64)
      return false;
    if (x->op != CONSTANT &&
        (!mnemonic(x->op) || x->arg[0] >= i || x->arg[1] >= i))
      return false;
  }
  for (unsigned i = 0; i < ir->count; ++i) {
    const Inst *x = &ir->ins[i];
    if (x->op == CONSTANT) {
      if (fprintf(out, "\tmovabsq $0x%" PRIx64 ", %s\n", x->value, reg[i]) < 0)
        return false;
    } else if (fprintf(out, "\tmovq %s, %s\n\t%s %s, %s\n", reg[x->arg[0]],
                       reg[i], mnemonic(x->op), reg[x->arg[1]], reg[i]) < 0)
      return false;
  }
  if (b->value && fprintf(out, "\tmovq %s, %%rax\n", reg[b->value]) < 0)
    return false;
  return fputs("\tret\n", out) >= 0;
}
