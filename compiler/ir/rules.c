/* What an instruction, a result and a terminator must look like, whatever path
   reaches them: operand counts, types, targets and the order of storage. */
#include "ir/validator.h"
/* Storage that can be written: an owner, or a parameter that is a loan. Loans
   made for a call are not named by anything but that call. */
static bool writable(const Inst *i) {
  return i->type == OWN || i->type == HEAP ||
         (i->type == LOAN && i->op == PARAM);
}
static bool local(const Function *f, unsigned r) {
  return r >= f->first && r < f->end;
}
/* A register of this function holding a value of this type. */
static bool reg(const IR *p, const Function *f, unsigned r, unsigned type) {
  return local(f, r) && p->ins[r].type == type;
}
/* The element type of the storage that an access names, or 0 if it names none.
   That is a register, or one buffer of an owning struct. Storage operands must
   also come earlier, so their origin and element type are known when a later
   instruction is classified. */
static OUTLINE unsigned elements_in(const IR *p, const Layout *l, unsigned type,
                                    unsigned index) {
  Place place;
  return index < buffers_in(p, l, type) &&
                 find_buffer(p, l, type, index, &place)
             ? place.type - BUFFER
             : 0;
}
static inline unsigned elements(const IR *p, const Layout *l, const Function *f,
                                const Inst *i, unsigned at, bool write) {
  unsigned r = i->arg[0];
  if (!local(f, r) || r >= at)
    return 0;
  const Inst *s = &p->ins[r];
  if (s->type >= TYPE_FIRST)
    return elements_in(p, l, s->type, i->target);
  return !i->target && (writable(s) || (!write && s->type == VIEW)) ? s->elem
                                                                    : 0;
}
/* An argument has its parameter's type and element type, except that a loan
   held by the caller may be shared for the call. */
static bool argument(const IR *p, const Function *f, unsigned r,
                     const Inst *param) {
  if (!local(f, r))
    return false;
  const Inst *i = &p->ins[r];
  return i->type == param->type ? !reference(i->type) || i->elem == param->elem
                                : param->type == VIEW && i->type == LOAN &&
                                      i->op == PARAM && i->elem == param->elem;
}
static bool owned(const IR *p, const Function *f, unsigned r, unsigned k) {
  return local(f, r) && r < k && p->ins[r].type == OWN;
}
/* An earlier register that can own something: a buffer, or an owning struct. */
static bool holder(const IR *p, const Layout *l, const Function *f, unsigned r,
                   unsigned k) {
  return local(f, r) && r < k && is_owner(p, l, p->ins[r].type);
}
/* A register that supplies a member of this type. One that is an owner gives up
   what it has, and comes earlier. */
static bool supplies(const IR *p, const Layout *l, const Function *f,
                     unsigned r, unsigned k, unsigned type) {
  if (type >= BUFFER)
    return local(f, r) && r < k && p->ins[r].type == HEAP &&
           p->ins[r].elem == type - BUFFER;
  return reg(p, f, r, type) && (r < k || !is_owner(p, l, type));
}
static bool slot(const Function *f, unsigned s) {
  return s >= f->slot && s < f->slot_end;
}
/* EXTRACT and REPLACE. */
static OUTLINE bool part(const IR *p, const Layout *l, const Function *f,
                         unsigned at, const Inst *i) {
  Place place;
  bool get = i->op == EXTRACT;
  unsigned base = i->arg[0], member = get ? i->type : i->elem;
  if (i->n != (get ? 1 : 2) || (get ? i->elem : i->type) ||
      !holder(p, l, f, base, at) || p->ins[base].type == HEAP ||
      !find_member(p, l, p->ins[base].type, i->target, member, &place))
    return false;
  /* Reading a member copies it, so it must own nothing. */
  return get ? is_value(p, member) && !is_owner(p, l, member)
             : supplies(p, l, f, i->arg[1], at, member);
}
/* A host operation reaches the bytes of one parameter and nothing else: no
   stream, address or length is an operand. Only a loan can be read into. */
static bool host(const IR *p, const Function *f, unsigned at, const Inst *i) {
  unsigned r = i->arg[0];
  return i->n == 1 && i->type == U64 && !i->elem && !i->target && local(f, r) &&
         r < at && p->ins[r].op == PARAM && p->ins[r].elem == U8 &&
         (p->ins[r].type == LOAN ||
          (i->op != READ_IN && p->ins[r].type == VIEW));
}
/* An earlier parameter that is a slice of bytes, or a loan of them. */
static bool bytes(const IR *p, const Function *f, unsigned at, unsigned r,
                  bool written) {
  return local(f, r) && r < at && p->ins[r].op == PARAM &&
         p->ins[r].elem == U8 &&
         (p->ins[r].type == LOAN || (!written && p->ins[r].type == VIEW));
}
/* An operation on arguments or files. What it writes is no name that it reads:
   two parameters are apart, as every call has shown, and one is not. */
static bool access(const IR *p, const Function *f, unsigned at, const Inst *i) {
  if (i->type != U64 || i->elem || i->target)
    return false;
  switch (i->op) {
  case ARG_COUNT:
    return !i->n;
  case ARG_GET:
    return i->n == 2 && reg(p, f, i->arg[0], U64) &&
           bytes(p, f, at, i->arg[1], true);
  case READ_FILE:
    return i->n == 2 && i->arg[0] != i->arg[1] &&
           bytes(p, f, at, i->arg[0], false) &&
           bytes(p, f, at, i->arg[1], true);
  default:
    return i->n == 2 && bytes(p, f, at, i->arg[0], false) &&
           bytes(p, f, at, i->arg[1], false);
  }
}
/* An operation on a socket or the clock. A cell that is given a socket or loses
   it is a loan, so that nothing else can reach it meanwhile. Two cells, or a
   cell and what is received, are different parameters, as for a file. */
static bool network(const IR *p, const Function *f, unsigned at,
                    const Inst *i) {
  if (i->type != U64 || i->elem || i->target)
    return false;
  switch (i->op) {
  case CLOCK:
    return !i->n;
  case NET_LISTEN:
  case NET_CONNECT:
  case NET_WAIT:
  case NET_READABLE:
  case NET_WRITABLE:
    return i->n == 2 && reg(p, f, i->arg[0], U64) &&
           bytes(p, f, at, i->arg[1],
                 i->op != NET_READABLE && i->op != NET_WRITABLE);
  case NET_ACCEPT:
  case NET_RECEIVE:
    return i->n == 2 && i->arg[0] != i->arg[1] &&
           bytes(p, f, at, i->arg[0], false) &&
           bytes(p, f, at, i->arg[1], true);
  case NET_SEND:
    return i->n == 2 && bytes(p, f, at, i->arg[0], false) &&
           bytes(p, f, at, i->arg[1], false);
  default:
    return i->op == NET_CLOSE && i->n == 1 && bytes(p, f, at, i->arg[0], true);
  }
}
/* Scalable network/DNS/TLS operations (EryIR 13). */
static bool netx_rule(const IR *p, const Function *f, unsigned at,
                      const Inst *i) {
  if (i->type != U64 || i->elem || i->target)
    return false;
  switch (i->op) {
  case NETX_BIND:
  case NETX_CONNECT:
    return i->n == 3 && bytes(p, f, at, i->arg[0], false) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case NETX_ACCEPT:
    return i->n == 2 && reg(p, f, i->arg[0], U64) && reg(p, f, i->arg[1], U64);
  case NETX_RECV:
  case NETX_WAIT:
    return i->n == 2 && reg(p, f, i->arg[0], U64) &&
           bytes(p, f, at, i->arg[1], true);
  case NETX_SEND:
    return i->n == 2 && reg(p, f, i->arg[0], U64) &&
           bytes(p, f, at, i->arg[1], false);
  case NETX_CTL:
    return i->n == 3 && reg(p, f, i->arg[0], U64) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case NETX_TLS_CONFIG:
    return i->n == 3 && reg(p, f, i->arg[0], U64) &&
           bytes(p, f, at, i->arg[1], false) &&
           bytes(p, f, at, i->arg[2], false);
  default:
    return i->op == NETX_RESOLVE && i->n == 2 && i->arg[0] != i->arg[1] &&
           bytes(p, f, at, i->arg[0], false) &&
           bytes(p, f, at, i->arg[1], true);
  }
}
/* The one operation that moves many bytes at once, and always all of them or
   none. No byte that it reads is one that it writes, since two parameters are
   apart. */
static bool moved(const IR *p, const Function *f, unsigned at, const Inst *i) {
  return i->n == 3 && i->type == BOOL && !i->elem && !i->target &&
         i->arg[0] != i->arg[2] && bytes(p, f, at, i->arg[0], true) &&
         reg(p, f, i->arg[1], U64) && bytes(p, f, at, i->arg[2], false);
}
/* Read-only bulk byte operations on byte parameters. Aliasing is permitted. */
static bool bulk_read(const IR *p, const Function *f, unsigned at,
                      const Inst *i) {
  if (i->elem || i->target)
    return false;
  if (i->op == FIND_BYTE || i->op == COUNT_BYTE)
    return i->n == 3 && i->type == U64 && bytes(p, f, at, i->arg[0], false) &&
           reg(p, f, i->arg[1], U8) && reg(p, f, i->arg[2], U64);
  return i->n == 2 && i->type == BOOL && bytes(p, f, at, i->arg[0], false) &&
         bytes(p, f, at, i->arg[1], false);
}
static bool memory(const IR *p, const Layout *l, const Function *f, unsigned at,
                   const Inst *i) {
  switch (i->op) {
  case REGION_ENTER:
  case REGION_EXIT:
    return !i->n && !i->type && !i->elem && region(p, i->target);
  case ALLOC:
    return i->n == 1 && i->type == OWN && is_primitive(i->elem) &&
           region(p, i->target) && reg(p, f, i->arg[0], U64);
  case ARRAY:
    return !i->n && i->type == OWN && is_primitive(i->elem) &&
           i->value <= ARRAY_CELLS;
  case COPY:
    return i->n == 1 && i->type == OWN && owned(p, f, i->arg[0], at) &&
           (p->ins[i->arg[0]].op == ARRAY || p->ins[i->arg[0]].op == COPY) &&
           p->ins[i->arg[0]].elem == i->elem;
  case LEN:
    return i->n == 1 && i->type == U64 && !i->elem &&
           elements(p, l, f, i, at, false);
  case INDEX:
    return i->n == 2 && !i->elem && i->type &&
           i->type == elements(p, l, f, i, at, false) &&
           reg(p, f, i->arg[1], U64);
  case SET:
    return i->n == 3 && !i->type && i->elem &&
           i->elem == elements(p, l, f, i, at, true) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], i->elem);
  case SLICE:
  case BORROW:
    return i->n == 3 && i->type == (i->op == SLICE ? VIEW : LOAN) && i->elem &&
           i->elem == elements(p, l, f, i, at, i->op == BORROW) &&
           reg(p, f, i->arg[1], U64) && reg(p, f, i->arg[2], U64);
  case NEW:
    return i->n == 1 && i->type == HEAP && is_primitive(i->elem) &&
           reg(p, f, i->arg[0], U64);
  case MOVE:
    return i->n == 1 && holder(p, l, f, i->arg[0], at) &&
           i->type == p->ins[i->arg[0]].type &&
           i->elem == p->ins[i->arg[0]].elem;
  case REFILL:
    return i->n == 2 && !i->type && holder(p, l, f, i->arg[0], at) &&
           holder(p, l, f, i->arg[1], at) &&
           p->ins[i->arg[0]].type == p->ins[i->arg[1]].type &&
           i->elem == p->ins[i->arg[0]].elem &&
           i->elem == p->ins[i->arg[1]].elem;
  case DROP:
    return i->n == 1 && !i->type && !i->elem && holder(p, l, f, i->arg[0], at);
  case EXTRACT:
  case REPLACE:
    return part(p, l, f, at, i);
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
    return host(p, f, at, i);
  case ARG_COUNT:
  case ARG_GET:
  case READ_FILE:
  case CREATE_FILE:
    return access(p, f, at, i);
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
    return network(p, f, at, i);
  case PUT_BYTES:
    return moved(p, f, at, i);
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
    return bulk_read(p, f, at, i);
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
    return netx_rule(p, f, at, i);
  default:
    return false;
  }
}
/* Whether a constant is a value of its type. */
static bool constant(const IR *p, unsigned type, uint64_t value) {
  if (is_primitive(type))
    return canonical(type, value);
  const Type *d = declared(p, type);
  if (!d || d->kind != ENUM)
    return false;
  for (unsigned j = 0; j < d->count; j++)
    if (p->variant_value[d->first + j] == value)
      return true;
  return false;
}
static bool conversion(const IR *p, unsigned from, unsigned to) {
  if (is_integer(from))
    return is_integer(to) ||
           (is_enum(p, to) && p->types[to - TYPE_FIRST].backing == from);
  return is_enum(p, from) && p->types[from - TYPE_FIRST].backing == to;
}
/* Struct construction, member reads and member replacement. `used` counts the
   operand pool, which MAKE instructions consume in order. */
static OUTLINE bool aggregate(const IR *p, const Layout *l, const Function *f,
                              unsigned at, const Inst *i, unsigned *used) {
  if (i->elem)
    return false;
  unsigned type = i->type;
  if (i->op != MAKE) {
    if (!i->n || !local(f, i->arg[0]))
      return false;
    if (i->op == FIELD)
      type = p->ins[i->arg[0]].type;
  }
  if (!is_struct(p, type))
    return false;
  /* A member of an owning struct is not read out or replaced in a copy. */
  if (i->op != MAKE && is_owner(p, l, type))
    return false;
  const Type *d = &p->types[type - TYPE_FIRST];
  if (i->op == MAKE) {
    if (i->n != d->count || i->arg[0] != *used || *used + i->n > p->noperands)
      return false;
    for (unsigned j = 0; j < i->n; j++)
      if (!supplies(p, l, f, p->operands[*used + j], at,
                    p->field_type[d->first + j]))
        return false;
    *used += i->n;
    return true;
  }
  if (i->target >= d->count)
    return false;
  unsigned field = p->field_type[d->first + i->target];
  if (i->op == FIELD)
    return i->n == 1 && i->type == field;
  return i->n == 2 && reg(p, f, i->arg[0], type) && reg(p, f, i->arg[1], field);
}
static inline bool instruction(const IR *p, const Layout *l, const Function *f,
                               unsigned k, unsigned at, const Inst *i,
                               unsigned *used) {
  unsigned in = i->type, out = i->type, count = 2;
  switch (i->op) {
  case PARAM:
    return !i->n && (i->type == VIEW || i->type == LOAN || i->type == HEAP
                         ? is_primitive(i->elem)
                         : !i->elem && is_value(p, i->type));
  case CONSTANT:
    return !i->n && !i->elem &&
           (i->type == U64 || constant(p, i->type, i->value));
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
    if (i->at.end - i->at.start != 1)
      return false;
    /* fallthrough */
  case WADD:
  case WSUB:
  case WMUL:
  case BAND:
  case BOR:
  case BXOR:
    if (i->elem || !is_integer(i->type))
      return false;
    break;
  case SHL:
  case SHR:
    return i->n == 2 && !i->elem && is_integer(i->type) &&
           i->at.end - i->at.start == 2 && reg(p, f, i->arg[0], i->type) &&
           reg(p, f, i->arg[1], U64);
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    if (!(is_integer(i->elem) ||
          ((i->op == EQ || i->op == NE) && is_enum(p, i->elem))))
      return false;
    in = i->elem;
    out = BOOL;
    break;
  case NOT:
    if (i->elem)
      return false;
    in = out = BOOL;
    count = 1;
    break;
  case BNOT:
  case NEG:
    if (i->elem || !(i->op == NEG ? is_signed(i->type) : is_integer(i->type)) ||
        (i->op == NEG && i->at.end - i->at.start != 1))
      return false;
    count = 1;
    break;
  case CAST:
    return i->n == 1 && conversion(p, i->elem, i->type) &&
           reg(p, f, i->arg[0], i->elem);
  case SIZE_OF:
  case ALIGN_OF:
    return !i->n && !i->elem && i->type == U64 && is_value(p, i->target);
  case MAKE:
  case FIELD:
  case INSERT:
    return aggregate(p, l, f, at, i, used);
  case LOAD:
    return !i->n && !i->elem && slot(f, i->target) &&
           i->type == p->slots[i->target];
  case STORE:
    return i->n == 1 && !i->type && slot(f, i->target) &&
           i->elem == p->slots[i->target] &&
           reg(p, f, i->arg[0], p->slots[i->target]);
  case CALL: {
    if (i->target >= k)
      return false;
    const Function *g = &p->f[i->target];
    /* Across modules only a public function of an imported one. */
    if (g->module != f->module &&
        (!g->shared || module_count(p) < 2 || g->module >= module_count(p) ||
         !imported(p, f->module, g->module)))
      return false;
    if (i->n != g->arity || i->type != g->returns || i->elem != g->elem)
      return false;
    for (unsigned j = 0; j < i->n; j++)
      if (!argument(p, f, i->arg[j], &p->ins[g->first + j]))
        return false;
    return true;
  }
  default:
    return memory(p, l, f, at, i);
  }
  if (i->n != count || i->type != out)
    return false;
  for (unsigned j = 0; j < count; j++)
    if (!reg(p, f, i->arg[j], in))
      return false;
  return true;
}
static bool target(const Function *f, unsigned b) {
  return b > f->block && b < f->block_end;
}
/* What a function returns: a value, a buffer that the caller then owns, or
   nothing. */
bool valid_result(const IR *p, const Function *f) {
  return f->returns == HEAP
             ? is_primitive(f->elem)
             : !f->elem && (f->returns == UNIT || is_value(p, f->returns));
}
static bool terminator(const IR *p, const Function *f, const Block *b) {
  switch (b->term) {
  case JUMP:
    return target(f, b->to);
  case BRANCH:
    return reg(p, f, b->value, BOOL) && target(f, b->to) && target(f, b->other);
  case RETURN:
    if (f->returns == UNIT)
      return !b->value;
    return reg(p, f, b->value, f->returns) &&
           (f->returns != HEAP || p->ins[b->value].elem == f->elem);
  default:
    return false;
  }
}
bool valid_block(const IR *p, const Layout *l, unsigned k, const Block *b,
                 unsigned *used) {
  const Function *f = &p->f[k];
  unsigned body = f->first + f->arity;
  for (unsigned at = b->first; at < b->end; at++) {
    const Inst *i = &p->ins[at];
    if ((i->n > ARGS && (i->op != MAKE || i->n > MEMBERS)) ||
        !inside(i->at, module_bytes(p, f->module)) || (i->op == PARAM) != (at < body) ||
        !instruction(p, l, f, k, at, i, used))
      return false;
  }
  return terminator(p, f, b);
}
