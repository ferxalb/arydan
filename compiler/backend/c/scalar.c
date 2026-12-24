/* Integer operations other than those of u64, and conversions. Every check
   comes before the operation it guards. */
#include "backend/c/emitter.h"
const char *infix(unsigned op) {
  static const char *const text[] = {
      [ADD] = "+",  [SUB] = "-",  [MUL] = "*", [DIV] = "/",  [REM] = "%",
      [EQ] = "==",  [NE] = "!=",  [LT] = "<",  [LE] = "<=",  [GT] = ">",
      [GE] = ">=",  [BAND] = "&", [BOR] = "|", [BXOR] = "^", [WADD] = "+",
      [WSUB] = "-", [WMUL] = "*"};
  return text[op];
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
void conversion(const Unit *u, const Inst *i, unsigned j) {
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
void integer(const Unit *u, const Inst *i, unsigned j) {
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
