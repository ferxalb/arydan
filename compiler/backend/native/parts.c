/* The values of a function and what each instruction does to them. A register
   or slot is one value if it is a scalar or nothing, two if it is storage, an
   address and then a length, and for a struct one for each scalar in it and two
   for each buffer, in order of declaration with nested structs expanded. So a
   struct never exists as bytes: it has no address and no padding. */
#include "backend/native/native.h"
unsigned wide_parts(const Work *w, unsigned type) {
  if (reference(type))
    return 2;
  if (!is_struct(w->p, type))
    return 1;
  Shape s = w->layout->type[type - TYPE_FIRST];
  return s.leaves + (unsigned)s.buffers;
}
static unsigned member_parts(const Work *w, unsigned type) {
  return type >= BUFFER ? 2 : parts_of(w, type);
}
/* The first part of a field in its struct. */
static unsigned field_part(const Layout *l, unsigned field) {
  return l->leaf[field] + (unsigned)l->buffer[field];
}
unsigned number_values(Work *w) {
  const Function *f = w->f;
  unsigned n = 0;
  for (unsigned r = f->first; r < f->end; r++) {
    const Inst *i = &w->p->ins[r];
    w->base[r - f->first] = n;
    n += parts_of(w, i->type);
    if (frame_array(i))
      w->extent[r - f->first] =
          i->op == ARRAY ? (uint32_t)i->value : w->extent[i->arg[0] - f->first];
  }
  w->registers = n;
  for (unsigned s = f->slot; s < f->slot_end; s++) {
    w->slot_base[s - f->slot] = n;
    n += parts_of(w, w->p->slots[s]);
  }
  return n;
}
unsigned buffer_part(const Work *w, unsigned reg, unsigned buffer) {
  unsigned type = w->p->ins[reg].type, part = 0;
  Place at;
  if (type < TYPE_FIRST || !find_buffer(w->p, w->layout, type, buffer, &at))
    return 0;
  for (unsigned k = 0; k < at.n; k++) {
    unsigned field = w->p->types[type - TYPE_FIRST].first + at.member[k];
    part += field_part(w->layout, field);
    type = w->p->field_type[field];
  }
  return part;
}
/* A member of an owning struct: its first part and its first buffer. */
static unsigned leaf_part(const Work *w, const Inst *i, unsigned type,
                          unsigned *buffer) {
  Place at = {0};
  find_member(w->p, w->layout, w->p->ins[i->arg[0]].type, i->target, type, &at);
  *buffer = at.buffer;
  return i->target + at.buffer;
}
unsigned replaced_buffers(const Work *w, const Inst *i, unsigned *first) {
  if (i->op != REPLACE)
    return 0;
  leaf_part(w, i, i->elem, first);
  return shape_of(w->p, w->layout, i->elem).buffers;
}
static Copy of_register(const Work *w, uint32_t to, unsigned reg) {
  return (Copy){to, value_of(w, reg), parts_of(w, w->p->ins[reg].type), reg};
}
unsigned copies(const Work *w, unsigned at, Copy out[COPIES]) {
  const Inst *i = &w->p->ins[at];
  const Layout *l = w->layout;
  uint32_t to = value_of(w, at), from;
  unsigned n = 0, field, buffer;
  switch (i->op) {
  case LOAD:
    out[0] = (Copy){to, w->slot_base[i->target - w->f->slot],
                    parts_of(w, i->type), NOWHERE};
    return 1;
  case STORE:
    out[0] = of_register(w, w->slot_base[i->target - w->f->slot], i->arg[0]);
    return 1;
  case MOVE:
    out[0] = of_register(w, to, i->arg[0]);
    return 1;
  case REFILL:
    out[0] = of_register(w, value_of(w, i->arg[0]), i->arg[1]);
    return 1;
  case MAKE:
    field = w->p->types[i->type - TYPE_FIRST].first;
    for (; n < i->n; n++)
      out[n] = of_register(w, to + field_part(l, field + n),
                           w->p->operands[i->arg[0] + n]);
    return n;
  case FIELD:
    field = w->p->types[w->p->ins[i->arg[0]].type - TYPE_FIRST].first +
            (unsigned)i->target;
    from = value_of(w, i->arg[0]) + field_part(l, field);
    out[0] = (Copy){to, from, parts_of(w, i->type), NOWHERE};
    return 1;
  case INSERT: {
    field = w->p->types[i->type - TYPE_FIRST].first + (unsigned)i->target;
    unsigned first = field_part(l, field),
             past = first + member_parts(w, w->p->field_type[field]);
    from = value_of(w, i->arg[0]);
    if (first)
      out[n++] = (Copy){to, from, first, NOWHERE};
    out[n++] = of_register(w, to + first, i->arg[1]);
    if (past < parts_of(w, i->type))
      out[n++] =
          (Copy){to + past, from + past, parts_of(w, i->type) - past, NOWHERE};
    return n;
  }
  case EXTRACT:
    from = value_of(w, i->arg[0]) + leaf_part(w, i, i->type, &buffer);
    out[0] = (Copy){to, from, parts_of(w, i->type), NOWHERE};
    return 1;
  case REPLACE:
    to = value_of(w, i->arg[0]) + leaf_part(w, i, i->elem, &buffer);
    out[0] = of_register(w, to, i->arg[1]);
    return 1;
  default:
    return 0;
  }
}
static Range whole(const Work *w, unsigned reg) {
  return (Range){value_of(w, reg), parts_of(w, w->p->ins[reg].type)};
}
/* The addresses of some buffers of an owner, as a release wants them. */
static unsigned addresses(const Work *w, unsigned reg, unsigned first,
                          unsigned count, Range *out) {
  for (unsigned k = 0; k < count; k++)
    out[k] = (Range){value_of(w, reg) + buffer_part(w, reg, first + k), 1};
  return count;
}
unsigned dropped_buffers(const Work *w, const Inst *i) {
  unsigned type = w->p->ins[i->arg[0]].type;
  return type == HEAP ? 1 : buffers_in(w->p, w->layout, type);
}
unsigned reads_of(const Work *w, unsigned at, Range out[READS]) {
  const Inst *i = &w->p->ins[at];
  unsigned n = 0, first = 0;
  if (plain(i->op)) {
    for (; n < i->n; n++)
      out[n] = (Range){value_of(w, i->arg[n]), 1};
    return n;
  }
  switch (i->op) {
  case ARRAY:
  case COPY: /* its source is always in the same part of the frame */
  case REGION_ENTER:
  case REGION_EXIT:
    return 0;
  case LEN:
  case INDEX:
  case SET:
  case SLICE:
  case BORROW: {
    uint32_t v = value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], i->target);
    /* The length is read by the check against it alone, and the address not at
       all when another value has the element. */
    bool length = !leaves(w, at,
                          i->op == SLICE || i->op == BORROW ? OMIT_SECOND
                                                            : OMIT_FIRST),
         address = !leaves(w, at, OMIT_ACCESS);
    if (i->op == LEN)
      out[n++] = (Range){v + 1, 1};
    else if (address)
      out[n++] = (Range){v, 1u + length};
    else {
      if (length)
        out[n++] = (Range){v + 1, 1};
      if (w->role[value_of(w, at)] != ROLE_ALIAS)
        out[n++] = (Range){w->alias[value_of(w, at)], 1};
      if (!length)
        return n;
    }
    for (unsigned k = 1; k < i->n; k++)
      out[n++] = (Range){value_of(w, i->arg[k]), 1};
    return n;
  }
  case ALLOC:
  case NEW:
    out[0] = (Range){value_of(w, i->arg[0]), 1};
    return 1;
  case DROP:
    return addresses(w, i->arg[0], 0, dropped_buffers(w, i), out);
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
    out[0] = whole(w, i->arg[0]);
    return 1;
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
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
  case PUT_BYTES:
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
  case CALL:
    for (; n < i->n; n++)
      out[n] = whole(w, i->arg[n]);
    return n;
  default: {
    Copy c[COPIES];
    unsigned count = copies(w, at, c);
    for (; n < count; n++)
      out[n] = (Range){c[n].from, c[n].n};
    count = replaced_buffers(w, i, &first);
    return n + addresses(w, i->arg[0], first, count, out + n);
  }
  }
}
Range writes_of(const Work *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  Copy c[COPIES];
  if (i->op == STORE || i->op == REFILL || i->op == REPLACE) {
    copies(w, at, c);
    return (Range){c[0].to, c[0].n};
  }
  if (!i->type || i->type == UNIT)
    return (Range){0, 0};
  return (Range){value_of(w, at), parts_of(w, i->type)};
}
/* Whether the code of an instruction may change the registers that a call may:
   it calls something, or fills an array with one instruction. */
bool disturbs(const Work *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  unsigned first;
  switch (i->op) {
  case CALL:
    return !constant_call(w, i);
  case REGION_ENTER:
  case REGION_EXIT:
  case ALLOC:
  case NEW:
  case DROP:
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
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
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
  case PUT_BYTES: /* it has its registers to itself */
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
    return true;
  case ARRAY:
  case COPY:
    return array_words(w, at) > INLINE_WORDS;
  case REPLACE:
    return replaced_buffers(w, i, &first);
  default:
    return false;
  }
}
/* Whether it still reads its operands after that. */
bool reads_late(const Work *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  return i->op == ALLOC || i->op == NEW || i->op == REPLACE ||
         (i->op == DROP && dropped_buffers(w, i) > 1);
}
unsigned array_words(const Work *w, unsigned at) {
  uint64_t bytes =
      (uint64_t)w->extent[at - w->f->first] * type_bytes(w->p->ins[at].elem);
  return (unsigned)((bytes + 7) / 8);
}
/* The words that hand over the arguments and the result of a function. */
Words words_of(const Work *w, const Function *g) {
  Words n = {0, 0};
  for (unsigned k = 0; k < g->arity; k++)
    n.arguments += parts_of(w, w->p->ins[g->first + k].type);
  if (g->returns != UNIT)
    n.results = parts_of(w, g->returns);
  return n;
}
