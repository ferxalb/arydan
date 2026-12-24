/* The scalar profile: integers and booleans in registers, slots, parameters and
   results, and functions that return one of them or nothing. Anything else is
   refused here, before any code exists. A type that a program declares is fine
   as long as no value has it. */
#include "backend/native/native.h"
static bool operation(const Inst *i) {
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
  case NOT:
  case LOAD:
  case STORE:
  case CALL:
  case BAND:
  case BOR:
  case BXOR:
  case SHL:
  case SHR:
  case BNOT:
  case NEG:
  case WADD:
  case WSUB:
  case WMUL:
  case CAST:
  case SIZE_OF:
  case ALIGN_OF:
    return true;
  default:
    return false;
  }
}
static bool outside(const Program *p, const Function *f, Span at,
                    const char *what, Error *e) {
  *e = (Error){504, at, what, module_source(p, f->module)};
  return false;
}
bool in_profile(const Program *program, Error *e) {
  const IR *p = &program->ir;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (f->returns != UNIT && !is_primitive(f->returns))
      return outside(program, f, f->name,
                     "function result is outside the native scalar profile", e);
    for (unsigned j = f->first; j < f->end; j++) {
      const Inst *i = &p->ins[j];
      if (!operation(i))
        return outside(program, f, i->at,
                       "operation is outside the native scalar profile", e);
      if ((i->type && i->type != UNIT && !is_primitive(i->type)) ||
          (i->elem && !is_primitive(i->elem)))
        return outside(program, f, i->at,
                       i->op == PARAM
                           ? "parameter is outside the native scalar profile"
                           : "value is outside the native scalar profile",
                       e);
    }
    for (unsigned s = f->slot; s < f->slot_end; s++)
      if (!is_primitive(p->slots[s]))
        return outside(program, f, f->name,
                       "variable is outside the native scalar profile", e);
  }
  return true;
}
