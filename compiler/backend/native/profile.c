/* What the backend takes: every operation of EryIR on every type that
   validation lets it have. The list is written out, so an operation that is
   added to EryIR is refused here, before any code exists, until somebody
   teaches it to every stage and to the witness. */
#include "backend/native/native.h"
static bool operation(const Inst *i, bool arm64, bool with_netx) {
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
  case REGION_ENTER:
  case REGION_EXIT:
  case ALLOC:
  case ARRAY:
  case COPY:
  case LEN:
  case INDEX:
  case SET:
  case SLICE:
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
  case MAKE:
  case FIELD:
  case INSERT:
  case BORROW:
  case NEW:
  case MOVE:
  case REFILL:
  case DROP:
  case EXTRACT:
  case REPLACE:
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
  case PUT_BYTES:
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
    return true;
  /* What the runtime for ARM64 has no routine for. */
  case ARG_COUNT:
  case ARG_GET:
  case READ_FILE:
  case CREATE_FILE:
  case CLOCK:
  case NET_LISTEN:
  case NET_CONNECT:
  case NET_WAIT:
  case NET_READABLE:
  case NET_WRITABLE:
  case NET_ACCEPT:
  case NET_RECEIVE:
  case NET_SEND:
  case NET_CLOSE:
    return !arm64;
  /* EryIR 13 scalable networking: supported natively where the verified
     precompiled netx runtime and Mach-O witness validation are wired. */
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
    return with_netx;
  default:
    return false;
  }
}
static bool outside(const Program *p, const Function *f, Span at,
                    const char *what, Error *e) {
  *e = (Error){504, at, what, module_source(p, f->module)};
  return false;
}
/* A type that some value can have. */
static bool known(const IR *p, unsigned t) {
  return !t || t == UNIT || reference(t) || is_value(p, t);
}
bool in_profile(const Program *program, bool arm64, bool with_netx, Error *e) {
  const IR *p = &program->ir;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (!known(p, f->returns))
      return outside(program, f, f->name,
                     "function result is outside the native profile", e);
    for (unsigned j = f->first; j < f->end; j++) {
      const Inst *i = &p->ins[j];
      if (!operation(i, arm64, with_netx))
        return outside(program, f, i->at,
                       "operation is outside the native profile", e);
      if (!known(p, i->type) || (i->elem < BUFFER && !known(p, i->elem)))
        return outside(program, f, i->at, "value is outside the native profile",
                       e);
    }
  }
  return true;
}
bool allocates(const IR *p) {
  for (unsigned j = 0; j < p->count; j++)
    switch (p->ins[j].op) {
    case REGION_ENTER:
    case REGION_EXIT:
    case ALLOC:
    case NEW:
    case DROP:
    case REPLACE:
    case ARG_COUNT: /* these find what they need through the same state */
    case ARG_GET:
    case READ_FILE:
    case CREATE_FILE:
    case CLOCK:
    case NET_LISTEN:
    case NET_CONNECT:
    case NET_WAIT:
    case NET_READABLE:
    case NET_WRITABLE:
    case NET_ACCEPT:
    case NET_RECEIVE:
    case NET_SEND:
    case NET_CLOSE:
    case NETX_BIND:
    case NETX_CONNECT:
    case NETX_ACCEPT:
    case NETX_RECV:
    case NETX_SEND:
    case NETX_WAIT:
    case NETX_CTL:
    case NETX_TLS_CONFIG:
    case NETX_RESOLVE:
      return true;
    default:
      break;
    }
  return false;
}
