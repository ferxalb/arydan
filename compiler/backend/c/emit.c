#include "ir/internal.h"
#include <inttypes.h>
/* Every scalar is a uint64_t in canonical form: zero-extended when unsigned or
   bool, sign-extended when signed. Storage is a pointer p and an element count
   n, with elements of their own width and always of an unsigned C type, so no
   signed C arithmetic or conversion happens anywhere. Structs are C structs
   whose layout is asserted to be Erydan's. Control flow uses goto only: C may
   assume some iteration statements terminate, and Erydan loops need not. */
typedef struct {
  FILE *out;
  const IR *p;
  const Layout *layout;
  unsigned owners;      /* registers that can own a buffer */
  const uint16_t *root; /* the root of each, from 1 */
  const char *unwind;   /* what a trap releases first */
} Unit;
/* The root of a buffer on its way from a RETURN to the caller. */
enum { TRANSIT = 0 };
static bool reference(unsigned t) {
  return t == OWN || t == VIEW || t == LOAN || t == HEAP;
}
static void trap(const Unit *u, unsigned code, Span at) {
  fprintf(u->out, "{%sputs(\"E%u %u %u\");exit(1);}\n", u->unwind, code,
          at.start, at.end);
}
static const char *infix(unsigned op) {
  static const char *const text[] = {
      [ADD] = "+",  [SUB] = "-",  [MUL] = "*", [DIV] = "/",  [REM] = "%",
      [EQ] = "==",  [NE] = "!=",  [LT] = "<",  [LE] = "<=",  [GT] = ">",
      [GE] = ">=",  [BAND] = "&", [BOR] = "|", [BXOR] = "^", [WADD] = "+",
      [WSUB] = "-", [WMUL] = "*"};
  return text[op];
}
/* The C type that stores a primitive or enum. */
static const char *narrow(const Unit *u, unsigned t) {
  const Type *d = declared(u->p, t);
  switch (type_bytes(d ? d->backing : t)) {
  case 1:
    return "uint8_t";
  case 2:
    return "uint16_t";
  case 4:
    return "uint32_t";
  default:
    return "uint64_t";
  }
}
/* v = the canonical form of a stored scalar, which follows. */
static void load(const Unit *u, unsigned j, unsigned type) {
  uint64_t sign = type_sign(type);
  if (sign && type != I64)
    fprintf(u->out, "v%u=((uint64_t)", j);
  else
    fprintf(u->out, "v%u=", j);
}
static void loaded(const Unit *u, unsigned type) {
  uint64_t sign = type_sign(type);
  if (sign && type != I64)
    fprintf(u->out, "^UINT64_C(%" PRIu64 "))-UINT64_C(%" PRIu64 ");\n", sign,
            sign);
  else
    fputs(";\n", u->out);
}
/* The conversion that narrows a canonical scalar for storage. */
static void stored(const Unit *u, unsigned type, unsigned from) {
  const Type *d = declared(u->p, type);
  if (type_bytes(d ? d->backing : type) == 8)
    fprintf(u->out, "v%u;\n", from);
  else
    fprintf(u->out, "(%s)v%u;\n", narrow(u, type), from);
}
/* Hands the root of one register's buffer to another. */
static void hand(const Unit *u, unsigned to, unsigned from) {
  fprintf(u->out, "ery_root[%u]=ery_root[%u];ery_root[%u]=0;\n", to, from,
          from);
}
/* A register that gave its buffer away has no elements left to reach. */
static void forget(const Unit *u, unsigned r) {
  fprintf(u->out, "n%u=0;\n", r);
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
    if (i->elem == U64)
      fprintf(out, "p%u=ery_alloc(v%u,%u,%u);n%u=v%u;\n", j, a, i->at.start,
              i->at.end, j, a);
    else
      fprintf(out, "p%u=ery_typed(v%u,%u,%u,%u);n%u=v%u;\n", j, a,
              type_bytes(i->elem), i->at.start, i->at.end, j, a);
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
    if (i->type == U64)
      fprintf(out, "v%u=p%u[v%u];\n", j, a, b);
    else {
      load(u, j, i->type);
      fprintf(out, "p%u[v%u]", a, b);
      loaded(u, i->type);
    }
    return true;
  case SET:
    fprintf(out, "if(v%u>=n%u)", b, a);
    trap(u, 403, i->at);
    if (i->elem == U64)
      fprintf(out, "p%u[v%u]=v%u;\n", a, b, c);
    else {
      fprintf(out, "p%u[v%u]=", a, b);
      stored(u, i->elem, c);
    }
    return true;
  case SLICE:
  case BORROW:
    fprintf(out, "if(v%u>v%u||v%u>n%u)", b, c, c, a);
    trap(u, 404, i->at);
    fprintf(out, "p%u=p%u+v%u;n%u=v%u-v%u;\n", j, a, b, j, c, b);
    return true;
  case NEW:
    fprintf(out, "p%u=ery_new(v%u,%u,%u,%u,%u);n%u=v%u;\n", j, a,
            type_bytes(i->elem), (unsigned)u->root[j], i->at.start, i->at.end,
            j, a);
    return true;
  case MOVE:
  case REFILL: {
    unsigned to = i->op == MOVE ? j : a, from = i->op == MOVE ? a : b;
    fprintf(out, "p%u=p%u;n%u=n%u;\n", to, from, to, from);
    hand(u, u->root[to], u->root[from]);
    forget(u, from);
    return true;
  }
  case DROP:
    fprintf(out, "ery_drop(%u,n%u);\n", (unsigned)u->root[a], a);
    forget(u, a);
    return true;
  default:
    return false;
  }
}
/* Checks of every integer type other than u64, ahead of the operation. */
static void checked(const Unit *u, const Inst *i, unsigned a, unsigned b) {
  FILE *out = u->out;
  unsigned t = i->type;
  uint64_t mask = type_mask(t), sign = type_sign(t);
  switch (i->op) {
  case ADD:
  case SUB:
  case MUL:
    /* Narrower than 64 bits, the exact result is offset into one range. */
    if (t != I64) {
      fprintf(out, "if(v%u%sv%u", a, infix(i->op), b);
      if (sign)
        fprintf(out, "+UINT64_C(%" PRIu64 ")", sign);
      fprintf(out, ">UINT64_C(%" PRIu64 "))", mask);
    } else if (i->op == ADD)
      fprintf(out, "if((((v%u^(v%u+v%u))&(v%u^(v%u+v%u)))>>63)!=0)", a, a, b, b,
              a, b);
    else if (i->op == SUB)
      fprintf(out, "if((((v%u^v%u)&(v%u^(v%u-v%u)))>>63)!=0)", a, b, a, a, b);
    else
      fprintf(out, "if(ery_mul_overflows(v%u,v%u))", a, b);
    trap(u, 401, i->at);
    break;
  case DIV:
  case REM:
    fprintf(out, "if(v%u==0)", b);
    trap(u, 402, i->at);
    if (sign) {
      fprintf(out, "if(v%u==UINT64_MAX&&v%u==UINT64_C(%" PRIu64 "))", b, a,
              0 - sign);
      trap(u, 401, i->at);
    }
    break;
  default:
    break;
  }
}
/* A conversion checks only when some source value does not fit. */
static void conversion(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned from = i->elem, to = i->type, a = i->arg[0];
  if (declared(u->p, to)) {
    fprintf(out, "if(!ery_is_t%u(v%u))", to, a);
    trap(u, 409, i->at);
  } else if (!declared(u->p, from)) {
    uint64_t sign = type_sign(to), top = sign ? sign - 1 : type_mask(to);
    if (is_signed(from) && !sign) {
      if (to == U64)
        fprintf(out, "if((v%u>>63)!=0)", a);
      else
        fprintf(out, "if((v%u>>63)!=0||v%u>UINT64_C(%" PRIu64 "))", a, a, top);
      trap(u, 407, i->at);
    } else if (is_signed(from)) {
      if (type_bytes(to) < type_bytes(from)) {
        fprintf(out, "if(v%u+UINT64_C(%" PRIu64 ")>UINT64_C(%" PRIu64 "))", a,
                sign, type_mask(to));
        trap(u, 407, i->at);
      }
    } else if (type_mask(from) > top) {
      fprintf(out, "if(v%u>UINT64_C(%" PRIu64 "))", a, top);
      trap(u, 407, i->at);
    }
  }
  fprintf(out, "v%u=v%u;\n", j, a);
}
static void integer(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  unsigned t = i->type, a = i->arg[0], b = i->n > 1 ? i->arg[1] : 0,
           bits = 8 * type_bytes(t);
  uint64_t mask = type_mask(t), sign = type_sign(t);
  switch (i->op) {
  case BNOT:
    if (sign || bits == 64)
      fprintf(out, "v%u=~v%u;\n", j, a);
    else
      fprintf(out, "v%u=~v%u&UINT64_C(%" PRIu64 ");\n", j, a, mask);
    break;
  case NEG:
    fprintf(out, "if(v%u==UINT64_C(%" PRIu64 "))", a, 0 - sign);
    trap(u, 401, i->at);
    fprintf(out, "v%u=0u-v%u;\n", j, a);
    break;
  case SHL:
  case SHR:
    fprintf(out, "if(v%u>=%uu)", b, bits);
    trap(u, 408, i->at);
    if (i->op == SHL) {
      if (sign)
        fprintf(out, "if(((v%u>>63)!=0?~v%u:v%u)>(UINT64_C(%" PRIu64 ")>>v%u))",
                a, a, a, sign - 1, b);
      else
        fprintf(out, "if(v%u>(UINT64_C(%" PRIu64 ")>>v%u))", a, mask, b);
      trap(u, 401, i->at);
      fprintf(out, "v%u=v%u<<v%u;\n", j, a, b);
    } else if (sign)
      fprintf(out, "v%u=(v%u>>63)!=0?~(~v%u>>v%u):v%u>>v%u;\n", j, a, a, b, a,
              b);
    else
      fprintf(out, "v%u=v%u>>v%u;\n", j, a, b);
    break;
  case WADD:
  case WSUB:
  case WMUL:
    if (bits == 64)
      fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
    else if (sign)
      fprintf(out,
              "v%u=(((v%u%sv%u)&UINT64_C(%" PRIu64 "))^UINT64_C(%" PRIu64
              "))-UINT64_C(%" PRIu64 ");\n",
              j, a, infix(i->op), b, mask, sign, sign);
    else
      fprintf(out, "v%u=(v%u%sv%u)&UINT64_C(%" PRIu64 ");\n", j, a,
              infix(i->op), b, mask);
    break;
  default:
    checked(u, i, a, b);
    if (sign && (i->op == DIV || i->op == REM))
      fprintf(out, "v%u=ery_%s(v%u,v%u);\n", j, i->op == DIV ? "div" : "rem", a,
              b);
    else
      fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
  }
}
/* Struct construction, member reads, member replacement. */
static void aggregate(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  const IR *p = u->p;
  if (i->op == FIELD) {
    unsigned base = i->arg[0];
    if (is_struct(p, i->type))
      fprintf(out, "v%u=v%u.f%u;\n", j, base, (unsigned)i->target);
    else {
      load(u, j, i->type);
      fprintf(out, "v%u.f%u", base, (unsigned)i->target);
      loaded(u, i->type);
    }
    return;
  }
  const Type *d = &p->types[i->type - TYPE_FIRST];
  unsigned first = 0, count = d->count;
  if (i->op == INSERT) {
    fprintf(out, "v%u=v%u;\n", j, (unsigned)i->arg[0]);
    first = i->target;
    count = first + 1;
  }
  for (unsigned k = first; k < count; k++) {
    unsigned from = i->op == INSERT ? i->arg[1] : p->operands[i->arg[0] + k],
             type = p->field_type[d->first + k];
    fprintf(out, "v%u.f%u=", j, k);
    if (is_struct(p, type))
      fprintf(out, "v%u;\n", from);
    else
      stored(u, type, from);
  }
}
static void call(const Unit *u, const Inst *i, unsigned j) {
  FILE *out = u->out;
  const Function *g = &u->p->f[i->target];
  const Inst *parameter = &u->p->ins[g->first];
  for (unsigned x = 0; x < i->n; x++)
    if (parameter[x].type == HEAP)
      hand(u, u->root[g->first + x], u->root[i->arg[x]]);
  if (i->type == HEAP)
    fputs("{const ery_own o=", out);
  else if (i->type != UNIT)
    fprintf(out, "v%u=", j);
  fprintf(out, "f%u(", (unsigned)i->target);
  for (unsigned x = 0; x < i->n; x++) {
    unsigned r = i->arg[x];
    if (reference(parameter[x].type))
      fprintf(out, "%sp%u,n%u", x ? "," : "", r, r);
    else
      fprintf(out, "%sv%u", x ? "," : "", r);
  }
  fputs(");\n", out);
  if (i->type == HEAP) {
    fprintf(out, "p%u=o.p;n%u=o.n;}\n", j, j);
    hand(u, u->root[j], TRANSIT);
  }
  for (unsigned x = 0; x < i->n; x++)
    if (parameter[x].type == HEAP)
      forget(u, i->arg[x]);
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
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(UINT64_MAX-v%u<v%u)", a, b);
    trap(u, 401, i->at);
    break;
  case SUB:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u<v%u)", a, b);
    trap(u, 401, i->at);
    break;
  case MUL:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u!=0&&v%u>UINT64_MAX/v%u)", b, a, b);
    trap(u, 401, i->at);
    break;
  case DIV:
  case REM:
    if (i->type != U64) {
      integer(u, i, j);
      return true;
    }
    fprintf(out, "if(v%u==0)", b);
    trap(u, 402, i->at);
    break;
  case EQ:
  case NE:
    break;
  case LT:
  case LE:
  case GT:
  case GE:
    if (is_signed(i->elem)) {
      const char *flip = "UINT64_C(9223372036854775808)";
      fprintf(out, "v%u=(v%u^%s)%s(v%u^%s);\n", j, a, flip, infix(i->op), b,
              flip);
      return true;
    }
    break;
  case BAND:
  case BOR:
  case BXOR:
    fprintf(out, "v%u=v%u%sv%u;\n", j, (unsigned)i->arg[0], infix(i->op),
            (unsigned)i->arg[1]);
    return true;
  case SHL:
  case SHR:
  case BNOT:
  case NEG:
  case WADD:
  case WSUB:
  case WMUL:
    integer(u, i, j);
    return true;
  case CAST:
    conversion(u, i, j);
    return true;
  case SIZE_OF:
  case ALIGN_OF: {
    Shape s = shape_of(u->p, u->layout, i->target);
    fprintf(out, "v%u=UINT64_C(%u);\n", j,
            (unsigned)(i->op == SIZE_OF ? s.size : s.align));
    return true;
  }
  case MAKE:
  case FIELD:
  case INSERT:
    aggregate(u, i, j);
    return true;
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
    call(u, i, j);
    return true;
  default:
    return memory(u, i, j);
  }
  fprintf(out, "v%u=v%u%sv%u;\n", j, a, infix(i->op), b);
  return true;
}
/* The C type of a register, slot, parameter or result. */
static void value_type(const Unit *u, unsigned t) {
  if (is_struct(u->p, t))
    fprintf(u->out, "t%u", t);
  else if (t == HEAP)
    fputs("ery_own", u->out);
  else if (t == UNIT)
    fputs("void", u->out);
  else
    fputs("uint64_t", u->out);
}
/* A register, prefix v, or a slot, prefix s. */
static void variable(const Unit *u, unsigned t, char prefix, unsigned n) {
  if (is_struct(u->p, t))
    fprintf(u->out, "t%u %c%u={0};\n", t, prefix, n);
  else
    fprintf(u->out, prefix == 'v' ? "uint64_t v%u=0;\n" : "uint64_t s%u=0;\n",
            n);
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
      fprintf(u->out, "%s a%u[%" PRIu64 "];\n", narrow(u, i->elem), j,
              s->value ? s->value : 1);
    }
    if (i->op == REGION_ENTER)
      fprintf(u->out, "size_t m%u=0;\n", (unsigned)i->target);
    if (i->op == PARAM)
      continue;
    if (reference(i->type))
      fprintf(u->out, "%s%s *p%u=0;uint64_t n%u=0;\n",
              i->type == VIEW ? "const " : "", narrow(u, i->elem), j, j);
    else if (i->type && i->type != UNIT)
      variable(u, i->type, 'v', j);
  }
  for (unsigned s = f->slot; s < f->slot_end; s++)
    variable(u, p->slots[s], 's', s);
}
static bool function(const Unit *u, unsigned k) {
  FILE *out = u->out;
  const IR *p = u->p;
  const Function *f = &p->f[k];
  fputs("static ", out);
  value_type(u, f->returns);
  fprintf(out, " f%u(", k);
  if (!f->arity)
    fputs("void", out);
  for (unsigned x = 0; x < f->arity; x++) {
    unsigned r = f->first + x;
    fputs(x ? "," : "", out);
    if (reference(p->ins[r].type))
      fprintf(out, "%s%s *p%u,uint64_t n%u",
              p->ins[r].type == VIEW ? "const " : "", narrow(u, p->ins[r].elem),
              r, r);
    else {
      value_type(u, p->ins[r].type);
      fprintf(out, " v%u", r);
    }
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
      if (f->returns == HEAP) {
        hand(u, TRANSIT, u->root[b->value]);
        fprintf(out, "return (ery_own){p%u,n%u};\n", (unsigned)b->value,
                (unsigned)b->value);
      } else if (f->returns == UNIT)
        fputs("return;\n", out);
      else
        fprintf(out, "return v%u;\n", (unsigned)b->value);
      break;
    default:
      return false;
    }
  }
  fputs("}\n", out);
  return true;
}
/* The buffer runtime. Regions have a bounded stack of live allocations. An
   owned buffer is known by the root of the register that owns it, so a trap can
   release it. ERY_ALLOC and ERY_FREE exist so that tests can inject failure and
   count releases. */
static void runtime(const Unit *u) {
  FILE *out = u->out;
  fputs("#ifndef ERY_ALLOC\n"
        "#define ERY_ALLOC(n) calloc((n),sizeof(uint64_t))\n"
        "#define ERY_FREE(p) free(p)\n"
        "#endif\n"
        "static uint64_t ery_empty[1];\n",
        out);
  if (u->p->nr)
    fprintf(out,
            "static uint64_t *ery_held[%d];\n"
            "static uint64_t ery_size[%d];\n"
            "static size_t ery_top;\n",
            ALLOCS, ALLOCS);
  fputs("static uint64_t ery_live;\n", out);
  if (u->owners)
    fprintf(out,
            "typedef struct{void *p;uint64_t n;}ery_own;\n"
            "static size_t ery_owned;\n"
            "static void *ery_root[%u];\n",
            u->owners + 1);
  if (u->p->nr)
    fputs("static void ery_release(size_t mark){\n"
          "next:;\n"
          "if(ery_top>mark){\n"
          "--ery_top;\n"
          "ery_live-=ery_size[ery_top];\n"
          "if(ery_size[ery_top])ERY_FREE(ery_held[ery_top]);\n"
          "goto next;\n"
          "}\n"
          "}\n",
          out);
  if (u->owners)
    fprintf(out,
            "static void ery_unwind(void){\n"
            "size_t k=0;\n"
            "%s"
            "next:;\n"
            "if(ery_root[k])ERY_FREE(ery_root[k]);\n"
            "ery_root[k]=0;\n"
            "if(++k<%u)goto next;\n"
            "}\n",
            u->p->nr ? "ery_release(0);\n" : "", u->owners + 1);
  fprintf(out,
          "static void ery_fail(unsigned code,unsigned start,unsigned end){\n"
          "%s\n"
          "printf(\"E%%u %%u %%u\\n\",code,start,end);\n"
          "exit(1);\n"
          "}\n",
          u->unwind);
}
/* Making and releasing owned buffers. The budget is the one regions use. The C
   compiler cannot see that ery_fail never returns, so the size is bounded again
   where it is used. */
static void owned(const Unit *u) {
  fprintf(u->out,
          "static void *ery_new(uint64_t n,unsigned width,size_t root,"
          "unsigned start,unsigned end){\n"
          "uint64_t *p=ery_empty;\n"
          "if(n>UINT64_C(%d)-ery_live||%sery_owned==%d)"
          "ery_fail(405,start,end);\n"
          "if(n){\n"
          "p=n>UINT64_C(%d)?0:ERY_ALLOC((size_t)((n*width+7)/8));\n"
          "if(!p)ery_fail(406,start,end);\n"
          "ery_root[root]=p;\n"
          "}\n"
          "++ery_owned;\n"
          "ery_live+=n;\n"
          "return p;\n"
          "}\n"
          "static void ery_drop(size_t root,uint64_t n){\n"
          "--ery_owned;\n"
          "ery_live-=n;\n"
          "if(n)ERY_FREE(ery_root[root]);\n"
          "ery_root[root]=0;\n"
          "}\n",
          HEAP_CELLS, u->p->nr ? "ery_top+" : "", ALLOCS, HEAP_CELLS);
}
/* The budget counts elements. Storage is whole 64-bit words, so narrow
   elements pack and ERY_ALLOC keeps one unit. */
static void allocators(const Unit *u, bool words, bool typed) {
  FILE *out = u->out;
  const char *records = u->owners ? "ery_top+ery_owned" : "ery_top";
  if (words)
    fprintf(
        out,
        "static uint64_t *ery_alloc(uint64_t n,unsigned start,unsigned end){\n"
        "uint64_t *p=ery_empty;\n"
        "if(n>UINT64_C(%d)-ery_live||%s==%d)ery_fail(405,start,end);\n"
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
        HEAP_CELLS, records, ALLOCS);
  if (typed)
    fprintf(out,
            "static void *ery_typed(uint64_t n,unsigned width,unsigned start,"
            "unsigned end){\n"
            "uint64_t *p=ery_empty;\n"
            "if(n>UINT64_C(%d)-ery_live||%s==%d)ery_fail(405,start,end);\n"
            "if(n){\n"
            "p=ERY_ALLOC((size_t)((n*width+7)/8));\n"
            "if(!p)ery_fail(406,start,end);\n"
            "}\n"
            "ery_held[ery_top]=p;\n"
            "ery_size[ery_top]=n;\n"
            "++ery_top;\n"
            "ery_live+=n;\n"
            "return p;\n"
            "}\n",
            HEAP_CELLS, records, ALLOCS);
}
/* Structs in declaration order, each checked against the computed layout, and
   one membership test per enum. */
static void declared_types(const Unit *u) {
  const IR *p = u->p;
  FILE *out = u->out;
  for (unsigned k = 0; k < p->nt; k++) {
    const Type *d = &p->types[k];
    unsigned id = TYPE_FIRST + k;
    if (d->kind == ENUM) {
      fprintf(out, "static inline int ery_is_t%u(uint64_t x){\nswitch(x){\n",
              id);
      for (unsigned j = 0; j < d->count; j++)
        fprintf(out, "case UINT64_C(%" PRIu64 "):\n",
                p->variant_value[d->first + j]);
      fputs("return 1;\ndefault:\nreturn 0;\n}\n}\n", out);
      continue;
    }
    fputs("typedef struct{\n", out);
    for (unsigned j = 0; j < d->count; j++) {
      unsigned t = p->field_type[d->first + j];
      if (is_struct(p, t))
        fprintf(out, "t%u f%u;\n", t, j);
      else
        fprintf(out, "%s%s f%u;\n",
                shape_of(p, u->layout, t).align == 8 ? "_Alignas(8) " : "",
                narrow(u, t), j);
    }
    const Shape *s = &u->layout->type[k];
    fprintf(out, "}t%u;\n_Static_assert(sizeof(t%u)==%u&&_Alignof(t%u)==%u", id,
            id, (unsigned)s->size, id, (unsigned)s->align);
    for (unsigned j = 0; j < d->count; j++)
      fprintf(out, "&&offsetof(t%u,f%u)==%u", id, j,
              (unsigned)u->layout->offset[d->first + j]);
    fputs(",\"layout\");\n", out);
  }
}
/* Signed operations that need more than one expression, by magnitude, so that
   no signed C arithmetic is involved. */
static void helpers(FILE *out) {
  fputs("static inline uint64_t ery_magnitude(uint64_t x){"
        "return (x>>63)!=0?0u-x:x;}\n"
        "static inline uint64_t ery_div(uint64_t a,uint64_t b){\n"
        "uint64_t q=ery_magnitude(a)/ery_magnitude(b);\n"
        "return ((a^b)>>63)!=0?0u-q:q;\n"
        "}\n"
        "static inline uint64_t ery_rem(uint64_t a,uint64_t b){\n"
        "uint64_t r=ery_magnitude(a)%ery_magnitude(b);\n"
        "return (a>>63)!=0?0u-r:r;\n"
        "}\n"
        "static inline int ery_mul_overflows(uint64_t a,uint64_t b){\n"
        "uint64_t x=ery_magnitude(a),y=ery_magnitude(b);\n"
        "uint64_t limit=((a^b)>>63)!=0?UINT64_C(9223372036854775808):"
        "UINT64_C(9223372036854775807);\n"
        "return y!=0&&x>limit/y;\n"
        "}\n",
        out);
}
bool emit_c(const Program *program, FILE *out) {
  const IR *p = &program->ir;
  Layout layout;
  if (p->nt)
    layout_all(p, &layout);
  /* Written only if a register can own a buffer, and then for each. */
  uint16_t root[OPS];
  unsigned owners = 0;
  bool structs = false, words = false, typed = false, signs = false;
  for (unsigned k = 0; k < p->nt; k++)
    structs |= p->types[k].kind == STRUCT;
  for (unsigned j = 0; j < p->count; j++) {
    const Inst *i = &p->ins[j];
    if (i->type == HEAP)
      root[j] = (uint16_t)++owners;
    words |= i->op == ALLOC && i->elem == U64;
    typed |= i->op == ALLOC && i->elem != U64;
    signs |=
        is_signed(i->type) && (i->op == MUL || i->op == DIV || i->op == REM);
  }
  Unit u = {out,     p,
            &layout, owners,
            root,    owners ? "ery_unwind();" : p->nr ? "ery_release(0);" : ""};
  fputs("#include <inttypes.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
        "#include <string.h>\n",
        out);
  if (structs)
    fputs("#include <stddef.h>\n", out);
  if (p->nr || owners)
    runtime(&u);
  if (p->nr)
    allocators(&u, words || !typed, typed);
  if (owners)
    owned(&u);
  if (signs)
    helpers(out);
  declared_types(&u);
  for (unsigned k = 0; k < p->nf; k++)
    if (!function(&u, k))
      return false;
  fprintf(out,
          "int main(void){return printf(\"%%\" PRIu64 \"\\n\",f%u())<0?2:0;}\n",
          p->main_id);
  return !ferror(out);
}
