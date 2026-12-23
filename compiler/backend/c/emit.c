#include "ir/internal.h"
#include <inttypes.h>
/* Every scalar is a uint64_t, bool as 0 or 1. Storage is a pointer p and an
   element count n. Control flow uses goto only: C may assume some iteration
   statements terminate, and Erydan loops need not. */
typedef struct {
  FILE *out;
  const IR *p;
} Unit;
static bool reference(unsigned t) { return t == OWN || t == VIEW || t == LOAN; }
static void trap(const Unit *u, unsigned code, Span at) {
  fprintf(u->out, "{%sputs(\"E%u %u %u\");exit(1);}\n",
          u->p->nr ? "ery_release(0);" : "", code, at.start, at.end);
}
static const char *infix(unsigned op) {
  static const char *const text[] = {
      [ADD] = "+", [SUB] = "-", [MUL] = "*", [DIV] = "/",
      [REM] = "%", [EQ] = "==", [NE] = "!=", [LT] = "<",
      [LE] = "<=", [GT] = ">",  [GE] = ">="};
  return text[op];
}
static bool memory(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned a = i->n > 0 ? i->arg[0] : 0, b = i->n > 1 ? i->arg[1] : 0,
           c = i->n > 2 ? i->arg[2] : 0;
  switch (i->op) {
  case REGION_ENTER:
    fprintf(out, "m%u=ery_top;\n", (unsigned)i->target);
    return true;
  case REGION_EXIT:
    fprintf(out, "ery_release(m%u);\n", (unsigned)i->target);
    return true;
  case ALLOC:
    fprintf(out, "p%u=ery_alloc(v%u,%u,%u);n%u=v%u;\n", j, a, i->at.start,
            i->at.end, j, a);
    return true;
  case ARRAY:
    fprintf(out, "memset(a%u,0,sizeof a%u);p%u=a%u;n%u=%" PRIu64 ";\n", j, j, j,
            j, j, i->value);
    return true;
  case COPY:
    fprintf(out, "memcpy(a%u,p%u,(size_t)n%u*sizeof *a%u);p%u=a%u;n%u=n%u;\n",
            j, a, a, j, j, j, j, a);
    return true;
  case LEN:
    fprintf(out, "v%u=n%u;\n", j, a);
    return true;
  case INDEX:
    fprintf(out, "if(v%u>=n%u)", b, a);
    trap(u, 403, i->at);
    fprintf(out, "v%u=p%u[v%u];\n", j, a, b);
    return true;
  case SET:
    fprintf(out, "if(v%u>=n%u)", b, a);
    trap(u, 403, i->at);
    fprintf(out, "p%u[v%u]=v%u;\n", a, b, c);
    return true;
  case SLICE:
  case BORROW:
    fprintf(out, "if(v%u>v%u||v%u>n%u)", b, c, c, a);
    trap(u, 404, i->at);
    fprintf(out, "p%u=p%u+v%u;n%u=v%u-v%u;\n", j, a, b, j, c, b);
    return true;
  default:
    return false;
  }
}
static bool instruction(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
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
    trap(u, 401, i->at);
    break;
  case SUB:
    fprintf(out, "if(v%u<v%u)", a, b);
    trap(u, 401, i->at);
    break;
  case MUL:
    fprintf(out, "if(v%u!=0&&v%u>UINT64_MAX/v%u)", b, a, b);
    trap(u, 401, i->at);
    break;
  case DIV:
  case REM:
    fprintf(out, "if(v%u==0)", b);
    trap(u, 402, i->at);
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
  case CALL: {
    const Function *g = &u->p->f[i->target];
    fprintf(out, "v%u=f%u(", j, (unsigned)i->target);
    for (unsigned x = 0; x < i->n; x++) {
      unsigned r = i->arg[x];
      if (reference(u->p->ins[g->first + x].type))
        fprintf(out, "%sp%u,n%u", x ? "," : "", r, r);
      else
        fprintf(out, "%sv%u", x ? "," : "", r);
    }
    fputs(");\n", out);
    return true;
  }
  default:
    return memory(u, i, j);
  }
  fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
  return true;
}
static void declarations(const Unit *u, const Function *f) {
  const IR *p = u->p;
  for (unsigned j = f->first; j < f->end; j++) {
    const Inst *i = &p->ins[j];
    if (i->op == ARRAY || i->op == COPY) {
      const Inst *s = i;
      while (s->op == COPY)
        s = &p->ins[s->arg[0]];
      /* C has no zero-length array. */
      fprintf(u->out, "uint64_t a%u[%" PRIu64 "];\n", j,
              s->value ? s->value : 1);
    }
    if (i->op == REGION_ENTER)
      fprintf(u->out, "size_t m%u=0;\n", (unsigned)i->target);
    if (i->op == PARAM)
      continue;
    if (reference(i->type))
      fprintf(u->out, "%suint64_t *p%u=0;uint64_t n%u=0;\n",
              i->type == VIEW ? "const " : "", j, j);
    else if (i->type)
      fprintf(u->out, "uint64_t v%u=0;\n", j);
  }
  for (unsigned s = f->slot; s < f->slot_end; s++)
    fprintf(u->out, "uint64_t s%u=0;\n", s);
}
static bool function(const Unit *u, unsigned k) {
  FILE *out = u->out;
  const IR *p = u->p;
  const Function *f = &p->f[k];
  fprintf(out, "static uint64_t f%u(", k);
  if (!f->arity)
    fputs("void", out);
  for (unsigned x = 0; x < f->arity; x++) {
    unsigned r = f->first + x;
    if (reference(p->ins[r].type))
      fprintf(out, "%s%suint64_t *p%u,uint64_t n%u", x ? "," : "",
              p->ins[r].type == VIEW ? "const " : "", r, r);
    else
      fprintf(out, "%suint64_t v%u", x ? "," : "", r);
  }
  fputs("){\n", out);
  declarations(u, f);
  for (unsigned n = f->block; n < f->block_end; n++) {
    const Block *b = &p->blocks[n];
    /* Every block but the entry is some terminator's target. */
    if (n != f->block)
      fprintf(out, "b%u:;\n", n);
    for (unsigned j = b->first; j < b->end; j++)
      if (p->ins[j].op != PARAM && !instruction(u, &p->ins[j], j))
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
/* The region runtime: a bounded stack of live allocations. ERY_ALLOC and
   ERY_FREE exist so that tests can inject failure and count releases. */
static void runtime(FILE *out) {
  fprintf(out,
          "#ifndef ERY_ALLOC\n"
          "#define ERY_ALLOC(n) calloc((n),sizeof(uint64_t))\n"
          "#define ERY_FREE(p) free(p)\n"
          "#endif\n"
          "static uint64_t ery_empty[1];\n"
          "static uint64_t *ery_held[%d];\n"
          "static uint64_t ery_size[%d];\n"
          "static size_t ery_top;\n"
          "static uint64_t ery_live;\n",
          ALLOCS, ALLOCS);
  fputs("static void ery_release(size_t mark){\n"
        "next:;\n"
        "if(ery_top>mark){\n"
        "--ery_top;\n"
        "ery_live-=ery_size[ery_top];\n"
        "if(ery_size[ery_top])ERY_FREE(ery_held[ery_top]);\n"
        "goto next;\n"
        "}\n"
        "}\n"
        "static void ery_fail(unsigned code,unsigned start,unsigned end){\n"
        "ery_release(0);\n"
        "printf(\"E%u %u %u\\n\",code,start,end);\n"
        "exit(1);\n"
        "}\n",
        out);
  fprintf(
      out,
      "static uint64_t *ery_alloc(uint64_t n,unsigned start,unsigned end){\n"
      "uint64_t *p=ery_empty;\n"
      "if(n>UINT64_C(%d)-ery_live||ery_top==%d)ery_fail(405,start,end);\n"
      "if(n){\n"
      "p=n>SIZE_MAX/sizeof *p?0:ERY_ALLOC((size_t)n);\n"
      "if(!p)ery_fail(406,start,end);\n"
      "}\n"
      "ery_held[ery_top]=p;\n"
      "ery_size[ery_top]=n;\n"
      "++ery_top;\n"
      "ery_live+=n;\n"
      "return p;\n"
      "}\n",
      HEAP_CELLS, ALLOCS);
}
bool emit_c(const Program *program, FILE *out) {
  const IR *p = &program->ir;
  Unit u = {out, p};
  fputs("#include <inttypes.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
        "#include <string.h>\n",
        out);
  if (p->nr)
    runtime(out);
  for (unsigned k = 0; k < p->nf; k++)
    if (!function(&u, k))
      return false;
  fprintf(out,
          "int main(void){return printf(\"%%\" PRIu64 \"\\n\",f%u())<0?2:0;}\n",
          p->main_id);
  return !ferror(out);
}
