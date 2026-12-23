#include "ir/internal.h"
#include <inttypes.h>
/* Every value is a uint64_t, bool as 0 or 1. Control flow uses goto only: C may
   assume some iteration statements terminate, and Erydan loops need not. */
static void trap(FILE *out, unsigned code, Span at) {
  fprintf(out, "{puts(\"E%u %u %u\");exit(1);}\n", code, at.start, at.end);
}
static const char *infix(unsigned op) {
  static const char *const text[] = {
      [ADD] = "+", [SUB] = "-", [MUL] = "*", [DIV] = "/",
      [REM] = "%", [EQ] = "==", [NE] = "!=", [LT] = "<",
      [LE] = "<=", [GT] = ">",  [GE] = ">="};
  return text[op];
}
static bool instruction(FILE *out, const Inst *i, unsigned j) {
  unsigned a = 0, b = 0;
  if (i->op >= ADD && i->op <= GE) {
    a = i->arg[0];
    b = i->arg[1];
  }
  switch (i->op) {
  case CONSTANT:
    fprintf(out, "v%u=UINT64_C(%" PRIu64 ");\n", j, i->value);
    return true;
  case ADD:
    fprintf(out, "if(UINT64_MAX-v%u<v%u)", a, b);
    trap(out, 401, i->at);
    break;
  case SUB:
    fprintf(out, "if(v%u<v%u)", a, b);
    trap(out, 401, i->at);
    break;
  case MUL:
    fprintf(out, "if(v%u!=0&&v%u>UINT64_MAX/v%u)", b, a, b);
    trap(out, 401, i->at);
    break;
  case DIV:
  case REM:
    fprintf(out, "if(v%u==0)", b);
    trap(out, 402, i->at);
    break;
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    break;
  case NOT:
    fprintf(out, "v%u=!v%u;\n", j, (unsigned)i->arg[0]);
    return true;
  case LOAD:
    fprintf(out, "v%u=s%u;\n", j, (unsigned)i->target);
    return true;
  case STORE:
    fprintf(out, "s%u=v%u;\n", (unsigned)i->target, (unsigned)i->arg[0]);
    return true;
  case CALL:
    fprintf(out, "v%u=f%u(", j, (unsigned)i->target);
    for (unsigned x = 0; x < i->n; x++)
      fprintf(out, "%sv%u", x ? "," : "", (unsigned)i->arg[x]);
    fputs(");\n", out);
    return true;
  default:
    return false;
  }
  fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
  return true;
}
static bool function(FILE *out, const IR *p, unsigned k) {
  const Function *f = &p->f[k];
  fprintf(out, "static uint64_t f%u(", k);
  if (!f->arity)
    fputs("void", out);
  for (unsigned x = 0; x < f->arity; x++)
    fprintf(out, "%suint64_t v%u", x ? "," : "", f->first + x);
  fputs("){\n", out);
  for (unsigned j = f->first + f->arity; j < f->end; j++)
    if (p->ins[j].op != STORE)
      fprintf(out, "uint64_t v%u=0;\n", j);
  for (unsigned s = f->slot; s < f->slot_end; s++)
    fprintf(out, "uint64_t s%u=0;\n", s);
  for (unsigned n = f->block; n < f->block_end; n++) {
    const Block *b = &p->blocks[n];
    /* Every block but the entry is some terminator's target. */
    if (n != f->block)
      fprintf(out, "b%u:;\n", n);
    for (unsigned j = b->first; j < b->end; j++)
      if (p->ins[j].op != PARAM && !instruction(out, &p->ins[j], j))
        return false;
    switch (b->term) {
    case JUMP:
      fprintf(out, "goto b%u;\n", (unsigned)b->to);
      break;
    case BRANCH:
      fprintf(out, "if(v%u)goto b%u;\ngoto b%u;\n", (unsigned)b->value,
              (unsigned)b->to, (unsigned)b->other);
      break;
    case RETURN:
      fprintf(out, "return v%u;\n", (unsigned)b->value);
      break;
    default:
      return false;
    }
  }
  fputs("}\n", out);
  return true;
}
bool emit_c(const Program *program, FILE *out) {
  const IR *p = &program->ir;
  fputs("#include <inttypes.h>\n#include <stdio.h>\n#include <stdlib.h>\n",
        out);
  for (unsigned k = 0; k < p->nf; k++)
    if (!function(out, p, k))
      return false;
  fprintf(out,
          "int main(void){return printf(\"%%\" PRIu64 \"\\n\",f%u())<0?2:0;}\n",
          p->main_id);
  return !ferror(out);
}
