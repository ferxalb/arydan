#include "ir/internal.h"
#include <inttypes.h>
bool emit_c(const Program *program, FILE *out) {
  const IR *p = &program->ir;
  fputs("#include <inttypes.h>\n#include <stdio.h>\n#include <stdlib.h>\n",
        out);
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    fprintf(out, "static uint64_t f%u(", k);
    if (!f->arity)
      fputs("void", out);
    for (unsigned x = 0; x < f->arity; x++)
      fprintf(out, "%suint64_t v%u", x ? "," : "", f->first + x);
    fputs("){\n", out);
    for (unsigned j = f->first + f->arity; j < f->end; j++) {
      const Inst *i = &p->ins[j];
      if (i->op == ADD)
        fprintf(out, "if(UINT64_MAX-v%u<v%u){puts(\"E401 %u %u\");exit(1);}\n",
                (unsigned)i->arg[0], (unsigned)i->arg[1], i->at.start,
                i->at.end);
      fprintf(out, "uint64_t v%u=", j);
      switch (i->op) {
      case CONST64:
        fprintf(out, "UINT64_C(%" PRIu64 ")", i->value);
        break;
      case ADD:
        fprintf(out, "v%u+v%u", (unsigned)i->arg[0], (unsigned)i->arg[1]);
        break;
      case CALL:
        fprintf(out, "f%u(", (unsigned)i->target);
        for (unsigned x = 0; x < i->n; x++)
          fprintf(out, "%sv%u", x ? "," : "", (unsigned)i->arg[x]);
        fputc(')', out);
        break;
      default:
        return false;
      }
      fputs(";\n", out);
    }
    fprintf(out, "return v%u;\n}\n", f->result);
  }
  fprintf(out,
          "int main(void){return printf(\"%%\" PRIu64 \"\\n\",f%u())<0?2:0;}\n",
          p->main_id);
  return !ferror(out);
}
