/* Operations on storage, structs and enums. An element is reached by one
   instruction with base, scaled index and distance, after the comparison that
   may trap. rax, rcx and rdx stand in for whatever is in the frame. */
#include "backend/native/x64/build.h"
static unsigned logarithm(unsigned type) {
  unsigned bytes = type_bytes(type), k = 0;
  while (bytes >> k > 1)
    k++;
  return k;
}
/* Traps if x > y. Neither side is an address. */
static void at_most(Selection *s, Operand x, Operand y, Span at) {
  if (x.kind == NUMBER && y.kind == NUMBER && x.value <= y.value)
    return;
  if (x.kind == NUMBER && !x.value)
    return;
  if (x.kind == NUMBER && y.kind != NUMBER && encodes(x.value)) {
    two(s, M_CMP, y, x);
    trap(s, CC_B, 404, at);
    return;
  }
  if (x.kind == STACK && y.kind == REGISTER) {
    two(s, M_CMP, y, x);
    trap(s, CC_B, 404, at);
    return;
  }
  if (x.kind == NUMBER || y.kind == STACK ||
      (y.kind == NUMBER && !encodes(y.value))) {
    if (x.kind != REGISTER) {
      two(s, M_MOV, reg(RAX), x);
      x = reg(RAX);
    }
    if (y.kind == NUMBER && !encodes(y.value)) {
      two(s, M_MOV, reg(RDX), y);
      y = reg(RDX);
    }
  }
  two(s, M_CMP, x, y);
  trap(s, CC_A, 404, at);
}
/* Traps unless the index is below the length, if that is not known. Returns the
   index as a register or a constant. */
static Operand checked(Selection *s, const Inst *i, unsigned at, Operand length,
                       uint64_t *more) {
  const uint32_t v = value_of(s->w, i->arg[1]);
  *more = 0;
  if (s->w->role[v] == ROLE_OFFSET) { /* and then no check asks for it */
    const Inst *sum = &s->p->ins[i->arg[1]];
    constant_value(s->w, sum->arg[1], more);
    *more = sum->op == ADD ? *more : 0 - *more;
    return at_place(s, located(s->w, s->w->same[v]));
  }
  Operand index = value(s, i->arg[1]);
  if (leaves(s->w, at, OMIT_FIRST))
    return index;
  bool constant = index.kind == NUMBER;
  if (constant && length.kind == NUMBER && index.value < length.value)
    return index;
  if (index.kind == STACK ||
      (constant && (length.kind == NUMBER || !encodes(index.value)))) {
    two(s, M_MOV, reg(RCX), index);
    index = reg(RCX);
  }
  if (index.kind == NUMBER) {
    two(s, M_CMP, length, index);
    trap(s, CC_BE, 403, i->at);
  } else {
    two(s, M_CMP, index, length);
    trap(s, CC_AE, 403, i->at);
  }
  return index;
}
/* The memory at base + (index + more) * bytes in storage of this length. A base
   in the frame goes to rdx and an index that no instruction can carry to rcx,
   and so does one past the end of an array in the frame: a check before this
   has failed, and nothing may name what lies there. */
static Operand element(Selection *s, Operand base, Operand length,
                       Operand index, uint64_t more, unsigned bytes) {
  Operand m = {MEMORY, {.memory = {.base = RSP}}};
  uint64_t distance = (base.kind == AREA ? base.offset : 0) + more * bytes;
  if (index.kind == NUMBER && index.value <= INT32_MAX / 16 &&
      (base.kind != AREA || index.value <= length.value))
    distance += index.value * bytes;
  else {
    if (index.kind != REGISTER) {
      two(s, M_MOV, reg(RCX), index);
      index = reg(RCX);
    }
    m.memory.index = (unsigned char)index.reg;
    m.memory.scale = (unsigned char)bytes;
  }
  if (base.kind == STACK) {
    two(s, M_MOV, reg(RDX), base);
    base = reg(RDX);
  } else if (base.kind == AREA && more &&
             (more > length.value || length.kind != NUMBER)) {
    /* A distance from rsp that lies outside the array would name another part
       of the frame, whatever the index adds. */
    two(s, M_LEA, reg(RDX), stack(base.offset));
    distance -= base.offset;
    base = reg(RDX);
  }
  if (base.kind == REGISTER)
    m.memory.base = (unsigned char)base.reg;
  else if (!m.memory.scale)
    return stack((uint32_t)distance);
  m.memory.distance = (int32_t)(int64_t)distance;
  return m;
}
static void load(Selection *s, const Inst *i, unsigned at) {
  unsigned a = i->arg[0], k = buffer_part(s->w, a, i->target);
  Operand to = result(s, at), r = to.kind == REGISTER ? to : reg(RAX);
  uint64_t more;
  Operand index = checked(s, i, at, part(s, a, k + 1), &more);
  if (leaves(s->w, at, OMIT_ACCESS)) {
    uint32_t v = value_of(s->w, at);
    if (s->w->role[v] == ROLE_PLACE)
      move(s, to, at_place(s, located(s->w, s->w->alias[v])));
    return;
  }
  Operand m = element(s, part(s, a, k), part(s, a, k + 1), index, more,
                      type_bytes(i->type));
  if (type_bytes(i->type) == 8)
    two(s, M_MOV, r, m);
  else
    extend(s, r, m, i->type);
  move(s, to, r);
}
static void store(Selection *s, const Inst *i, unsigned at) {
  unsigned a = i->arg[0], k = buffer_part(s->w, a, i->target),
           bytes = type_bytes(i->elem);
  uint64_t more;
  Operand index = checked(s, i, at, part(s, a, k + 1), &more);
  Operand m = element(s, part(s, a, k), part(s, a, k + 1), index, more, bytes);
  Operand v = value(s, i->arg[2]);
  if (v.kind == STACK ||
      (v.kind == NUMBER && bytes == 8 && !encodes(v.value))) {
    two(s, M_MOV, reg(RAX), v);
    v = reg(RAX);
  }
  put(s, (Machine){
             .op = M_STORE, .bytes = (unsigned char)bytes, .to = m, .from = v});
}
/* The address of an element, which may be the one past the last, put where the
   window has it. */
static void locate(Selection *s, Operand base, Operand length, Operand low,
                   unsigned bytes, uint32_t place) {
  if (!place)
    return;
  Operand to = at_place(s, place), r = to.kind == REGISTER ? to : reg(RDX);
  Operand m = element(s, base, length, low, 0, bytes);
  if (m.kind == MEMORY && !m.memory.scale && !m.memory.distance)
    move(s, r, reg(m.memory.base));
  else
    two(s, M_LEA, r, m);
  move(s, to, r);
}
/* SLICE and BORROW: low <= high <= length, then base + low and high - low. */
static void window(Selection *s, const Inst *i, unsigned at) {
  unsigned a = i->arg[0], k = buffer_part(s->w, a, i->target);
  Operand low = value(s, i->arg[1]), high = value(s, i->arg[2]),
          base = part(s, a, k);
  if (!leaves(s->w, at, OMIT_FIRST))
    at_most(s, low, high, i->at);
  if (!leaves(s->w, at, OMIT_SECOND))
    at_most(s, high, part(s, a, k + 1), i->at);
  uint32_t v = value_of(s->w, at), length = located(s->w, v + 1);
  Operand to = length ? at_place(s, length) : reg(RAX), r = to;
  if (length) {
    /* The address still needs its operands, so the length waits in rax if it
       would replace one of them. */
    if (r.kind != REGISTER || same_operand(r, low) || same_operand(r, base))
      r = reg(RAX);
    if (low.kind == NUMBER && high.kind == NUMBER)
      move(s, r, number(high.value - low.value));
    else {
      move(s, r, high);
      if (low.kind == NUMBER && !encodes(low.value)) {
        two(s, M_MOV, reg(RCX), low);
        two(s, M_SUB, r, reg(RCX));
      } else if (low.kind != NUMBER || low.value)
        two(s, M_SUB, r, low);
    }
  }
  locate(s, base, part(s, a, k + 1), low, type_bytes(i->elem),
         located(s->w, v));
  move(s, to, r);
}
/* ARRAY and COPY: every word of the array, the end of the last one too. */
static void fill(Selection *s, const Inst *i, unsigned at) {
  unsigned words = array_words(s->w, at);
  Operand to = part(s, at, 0),
          from = i->op == COPY ? part(s, i->arg[0], 0) : number(0);
  if (words > INLINE_WORDS) {
    if (i->op == COPY)
      two(s, M_LEA, reg(RSI), stack(from.offset));
    else
      two(s, M_MOV, reg(RAX), from);
    two(s, M_LEA, reg(RDI), stack(to.offset));
    two(s, M_MOV, reg(RCX), number(words));
    one(s, i->op == COPY ? M_COPY : M_FILL, reg(RDI));
    return;
  }
  if (words && i->op == ARRAY)
    two(s, M_MOV, reg(RAX), from);
  for (uint32_t k = 0; k < words; k++) {
    if (i->op == COPY)
      two(s, M_MOV, reg(RAX), stack(from.offset + 8 * k));
    two(s, M_MOV, stack(to.offset + 8 * k), reg(RAX));
  }
}
static void allocation(Selection *s, const Inst *i, unsigned at) {
  struct TrapSite site = trap_site(s, i->at);
  move(s, reg(RDI), value(s, i->arg[0]));
  two(s, M_MOV, reg(RSI), number(logarithm(i->elem)));
  two(s, M_MOV, reg(RDX), number(site.what[0]));
  two(s, M_MOV, reg(RCX), number(site.what[1]));
  x64_routine(s, i->op == NEW ? ROUTINE_NEW : ROUTINE_ALLOC);
  uint32_t v = value_of(s->w, at);
  if (located(s->w, v))
    move(s, target(s, v), reg(RAX));
  if (located(s->w, v + 1))
    move(s, target(s, v + 1), value(s, i->arg[0]));
}
/* The bytes of a slice go to the runtime, which asks the system. */
static void host(Selection *s, const Inst *i, unsigned at) {
  Moves m = {.s = s};
  x64_together(&m, reg(RDI), part(s, i->arg[0], 0));
  x64_together(&m, reg(RSI), part(s, i->arg[0], 1));
  x64_finish(&m);
  x64_routine(s, i->op == READ_IN     ? ROUTINE_READ
                 : i->op == WRITE_OUT ? ROUTINE_WRITE
                                      : ROUTINE_ERROR);
  if (located(s->w, value_of(s->w, at)))
    move(s, target(s, value_of(s->w, at)), reg(RAX));
}
/* Every value of the operands in the registers of a call. */
static void hand_over(Selection *s, const Inst *i) {
  static const unsigned char to[] = {RDI, RSI, RDX, RCX, R8};
  Moves m = {.s = s};
  unsigned word = 0;
  for (unsigned n = 0; n < i->n; n++)
    for (unsigned k = 0; k < parts_of(s->w, s->p->ins[i->arg[n]].type); k++)
      x64_together(&m, reg(to[word++]), part(s, i->arg[n], k));
  x64_finish(&m);
}
/* The same for arguments, files and sockets. */
static void access(Selection *s, const Inst *i, unsigned at) {
  static const unsigned char routine[] = {
      [ARG_COUNT - ARG_COUNT] = ROUTINE_COUNT,
      [ARG_GET - ARG_COUNT] = ROUTINE_ARGUMENT,
      [READ_FILE - ARG_COUNT] = ROUTINE_READ_FILE,
      [CREATE_FILE - ARG_COUNT] = ROUTINE_CREATE_FILE,
      [CLOCK - ARG_COUNT] = ROUTINE_CLOCK,
      [NET_LISTEN - ARG_COUNT] = ROUTINE_LISTEN,
      [NET_CONNECT - ARG_COUNT] = ROUTINE_CONNECT,
      [NET_WAIT - ARG_COUNT] = ROUTINE_WAIT,
      [NET_READABLE - ARG_COUNT] = ROUTINE_READABLE,
      [NET_WRITABLE - ARG_COUNT] = ROUTINE_WRITABLE,
      [NET_ACCEPT - ARG_COUNT] = ROUTINE_ACCEPT,
      [NET_RECEIVE - ARG_COUNT] = ROUTINE_RECEIVE,
      [NET_SEND - ARG_COUNT] = ROUTINE_SEND,
      [NET_CLOSE - ARG_COUNT] = ROUTINE_CLOSE};
  const Work *w = s->w;
  hand_over(s, i);
  x64_routine(s, routine[i->op - ARG_COUNT]);
  if (located(w, value_of(w, at)))
    move(s, target(s, value_of(w, at)), reg(RAX));
}
/* EryIR 13 scalable networking: calls the precompiled runtime entry points
   directly through System V AMD64 registers (at most 5 words: rdi..r8). */
static void netx_op(Selection *s, const Inst *i, unsigned at) {
  static const unsigned char ext[] = {
      [NETX_BIND - NETX_BIND] = EXTERNAL_NETX_BIND,
      [NETX_CONNECT - NETX_BIND] = EXTERNAL_NETX_CONNECT,
      [NETX_ACCEPT - NETX_BIND] = EXTERNAL_NETX_ACCEPT,
      [NETX_RECV - NETX_BIND] = EXTERNAL_NETX_RECV,
      [NETX_SEND - NETX_BIND] = EXTERNAL_NETX_SEND,
      [NETX_WAIT - NETX_BIND] = EXTERNAL_NETX_WAIT,
      [NETX_CTL - NETX_BIND] = EXTERNAL_NETX_CTL,
      [NETX_TLS_CONFIG - NETX_BIND] = EXTERNAL_NETX_TLS_CONFIG,
      [NETX_RESOLVE - NETX_BIND] = EXTERNAL_NETX_RESOLVE};
  const Work *w = s->w;
  hand_over(s, i);
  put(s, (Machine){.op = M_CALL,
                   .label = LINK_EXTERNAL(ext[i->op - NETX_BIND])});
  if (located(w, value_of(w, at)))
    move(s, target(s, value_of(w, at)), reg(RAX));
}
/* A copy of bytes, which is one fixed piece of code: see bulk.c. */
static void copy_bytes(Selection *s, const Inst *i, unsigned at) {
  hand_over(s, i);
  one(s, M_PUT, reg(RAX));
  if (located(s->w, value_of(s->w, at)))
    move(s, target(s, value_of(s->w, at)), reg(RAX));
}
static void bulk_read_op(Selection *s, const Inst *i, unsigned at) {
  MachineOp op = i->op == FIND_BYTE    ? M_FIND
                 : i->op == COUNT_BYTE ? M_COUNT
                 : i->op == EQUAL_BYTES ? M_EQ
                                        : M_PREFIX;
  hand_over(s, i);
  one(s, op, reg(RAX));
  if (located(s->w, value_of(s->w, at)))
    move(s, target(s, value_of(s->w, at)), reg(RAX));
}
/* Buffers go in the reverse of the order in which they are declared. */
static void drop(Selection *s, unsigned r, unsigned first, unsigned count) {
  for (unsigned k = first + count; k-- > first;) {
    move(s, reg(RDI), part(s, r, buffer_part(s->w, r, k)));
    x64_routine(s, ROUTINE_DROP);
  }
}
/* What only copies values. No two of the registers that a struct lies in are
   written before all are read. */
static void transfer(Selection *s, unsigned at) {
  const Work *w = s->w;
  Copy c[COPIES];
  unsigned n = copies(w, at, c);
  if (n == 1 && c[0].n == 1) {
    uint32_t to = located(w, c[0].to);
    if (to)
      move(s, at_place(s, to),
           c[0].reg == NOWHERE ? at_place(s, located(w, c[0].from))
                               : value(s, c[0].reg));
    return;
  }
  Moves m = {.s = s};
  for (unsigned j = 0; j < n; j++)
    for (unsigned k = 0; k < c[j].n; k++) {
      uint32_t to = located(w, c[j].to + k);
      if (to)
        x64_together(&m, at_place(s, to),
                     c[j].reg == NOWHERE
                         ? at_place(s, located(w, c[j].from + k))
                         : part(s, c[j].reg, k));
    }
  x64_finish(&m);
}
bool x64_storage(Selection *s, const Inst *i, unsigned at) {
  unsigned first = 0, count;
  switch (i->op) {
  case REGION_ENTER:
  case REGION_EXIT:
    x64_routine(s, i->op == REGION_ENTER ? ROUTINE_ENTER : ROUTINE_LEAVE);
    return true;
  case ALLOC:
  case NEW:
    allocation(s, i, at);
    return true;
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
    host(s, i, at);
    return true;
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
    access(s, i, at);
    return true;
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
    netx_op(s, i, at);
    return true;
  case PUT_BYTES:
    copy_bytes(s, i, at);
    return true;
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
    bulk_read_op(s, i, at);
    return true;
  case ARRAY:
  case COPY:
    fill(s, i, at);
    return true;
  case LEN: {
    uint64_t v;
    if (located(s->w, value_of(s->w, at)) && !constant_value(s->w, at, &v))
      move(s, result(s, at),
           part(s, i->arg[0], buffer_part(s->w, i->arg[0], i->target) + 1));
    return true;
  }
  case INDEX:
    load(s, i, at);
    return true;
  case SET:
    store(s, i, at);
    return true;
  case SLICE:
  case BORROW:
    window(s, i, at);
    return true;
  case DROP:
    drop(s, i->arg[0], 0, dropped_buffers(s->w, i));
    return true;
  case REPLACE:
    count = replaced_buffers(s->w, i, &first);
    drop(s, i->arg[0], first, count);
    transfer(s, at);
    return true;
  case LOAD: /* of a struct, and so are the rest */
  case STORE:
  case MAKE:
  case FIELD:
  case INSERT:
  case EXTRACT:
  case MOVE:
  case REFILL:
    transfer(s, at);
    return true;
  default:
    return false;
  }
}
/* The discriminants of every enum in order, those next to each other as one. */
void x64_runs(Selection *s) {
  const IR *p = s->p;
  for (unsigned t = 0; t < p->nt; t++) {
    const Type *d = &p->types[t];
    if (d->kind != ENUM)
      continue;
    Stretch *r = &s->run[d->first];
    unsigned n = 0;
    for (unsigned k = 0; k < d->count; k++) {
      uint64_t v = p->variant_value[d->first + k];
      unsigned j = n++;
      for (; j > 0 && r[j - 1].low > v; j--)
        r[j] = r[j - 1];
      r[j] = (Stretch){v, 0};
    }
    unsigned kept = 0;
    for (unsigned k = 1; k < n; k++)
      if (r[k].low - r[kept].low == r[kept].span + 1)
        r[kept].span++;
      else
        r[++kept] = r[k];
    s->first_run[t] = d->first;
    s->runs[t] = (uint16_t)(kept + 1);
  }
}
/* A number becomes an enum if it lies in one of the runs. With several, rax
   gathers whether it does. */
void x64_to_enum(Selection *s, const Inst *i, unsigned at) {
  unsigned t = i->type - TYPE_FIRST, n = s->runs[t];
  for (unsigned k = 0; k < n; k++) {
    Stretch r = s->run[s->first_run[t] + k];
    Operand x = value(s, i->arg[0]), span = number(r.span);
    if (r.low || x.kind == NUMBER) {
      two(s, M_MOV, reg(RCX), x);
      x = reg(RCX);
    }
    if (r.low && encodes(r.low))
      two(s, M_SUB, x, number(r.low));
    else if (r.low) {
      two(s, M_MOV, reg(RDX), number(r.low));
      two(s, M_SUB, x, reg(RDX));
    }
    two(s, M_CMP, x, span);
    if (n == 1) {
      trap(s, CC_A, 409, i->at);
      break;
    }
    Operand is = reg(k ? RCX : RAX);
    put(s, (Machine){.op = M_SET, .cc = CC_BE, .to = is});
    extend(s, is, is, BOOL);
    if (k)
      two(s, M_OR, reg(RAX), is);
  }
  if (n > 1)
    trap(s, CC_E, 409, i->at);
  move(s, result(s, at), value(s, i->arg[0]));
}
uint32_t x64_most(const Selection *s, const Inst *i) {
  enum { EACH = 24, EACH_VALUE = 3, EACH_RUN = 7, RING = 16 };
  const Work *w = s->w;
  unsigned n = 0;
  switch (i->op) {
  case CALL: {
    Words words = words_of(w, &s->p->f[i->target]);
    n = words.arguments + words.results;
    break;
  }
  case CAST:
    if (i->type >= TYPE_FIRST)
      return EACH + (uint32_t)EACH_RUN * s->runs[i->type - TYPE_FIRST];
    return EACH;
  case LOAD:
  case STORE:
    n = parts_of(w, i->op == LOAD ? i->type : i->elem);
    break;
  case DROP:
  case MOVE:
  case REFILL:
    n = parts_of(w, s->p->ins[i->arg[0]].type);
    break;
  case FIELD:
  case INSERT:
  case EXTRACT:
  case MAKE:
    n = parts_of(w, i->type);
    break;
  case REPLACE:
    n = 2 * parts_of(w, s->p->ins[i->arg[0]].type);
    break;
  case PUT_BYTES: /* counted as if its bytes were short instructions */
    return EACH + BULK_BYTES / 8;
  case FIND_BYTE:
    return EACH + BULK_FIND_BYTES / 8;
  case COUNT_BYTE:
    return EACH + BULK_COUNT_BYTES / 8;
  case EQUAL_BYTES:
    return EACH + BULK_EQ_BYTES / 8;
  case PREFIX_BYTES:
    return EACH + BULK_PREFIX_BYTES / 8;
  default:
    return EACH;
  }
  return n > 1 ? EACH + RING + EACH_VALUE * n : EACH;
}
