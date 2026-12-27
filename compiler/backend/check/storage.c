/* What EryIR says of storage, structs and enums, next to what the code does.
   Reads and writes of elements, fills, copies and calls of the runtime have to
   come in the order of EryIR, each with the address that it says. Nothing else
   is known of memory: an element is what the code read at that moment, and no
   two addresses are taken to be apart. */
#include "backend/check/witness.h"
static unsigned logarithm(unsigned bytes) {
  return bytes == 8 ? 3 : bytes == 4 ? 2 : bytes == 2 ? 1 : 0;
}
/* A check that EryIR asks for, which code may leave out if it cannot fail. */
static bool bounds(Witness *w, const Inst *i, unsigned which, Term bad,
                   unsigned code) {
  return t_never(&w->terms, bad) || passes(w, i, which, bad, code);
}
/* The storage that an operation works on: its address and its length. */
static bool storage(Witness *w, const Inst *i, Term *address, Term *length) {
  uint32_t v, reg = i->arg[0];
  if (!buffer_at(w, reg, w->p->ins[reg].type >= TYPE_FIRST ? i->target : 0, &v))
    return refuse(w, "an operation names no storage");
  v -= value_at(w, reg);
  *address = known_part(w, reg, v);
  *length = known_part(w, reg, v + 1);
  return *address && *length;
}
static Term indexed(Witness *w, const Inst *i, unsigned elem) {
  Terms *t = &w->terms;
  Term address, length, index = known(w, i->arg[1]);
  if (!index || !storage(w, i, &address, &length) ||
      !bounds(w, i, OMIT_FIRST, t_not(t, t_is(t, IS_BELOW, index, length)),
              403))
    return 0;
  return t_at(t, address, index, type_bytes(elem), 0);
}
static bool loaded(Witness *w, const Inst *i, unsigned at) {
  Term where = indexed(w, i, i->type);
  if (!where)
    return false;
  if (omits(w, i, OMIT_ACCESS)) {
    Term known = known_element(w, where, i->type);
    set_value(w, value_at(w, at), known);
    return known || refuse(w, "a read is left out of what is not known");
  }
  Event e = next_event(w);
  if (e.kind != E_READ || e.where != where || e.bytes != type_bytes(i->type) ||
      (e.bytes < 8 && e.sign != is_signed(i->type)))
    return refuse(w, "an element is not read as it must be");
  /* What is known of it is what the code reads again, perhaps by another name
     of the same storage. */
  Term x = known_element(w, where, i->type);
  if (!x)
    x = t_name(&w->terms, NAME_RESULT, value_at(w, at));
  w->reg[e.into] = x;
  set_value(w, value_at(w, at), x);
  remember_element(w, where, i->type, x, false);
  return true;
}
/* Whether the low bytes that are written are those of a value. */
static bool stores(const Witness *w, const Event *e, Term x, unsigned bytes) {
  const Terms *t = &w->terms;
  if (e->bytes != bytes)
    return false;
  if (is_constant(t, x) && is_constant(t, e->value))
    return !((t->node[x].value ^ t->node[e->value].value) &
             UINT64_MAX >> (64 - 8 * bytes));
  return x == e->value;
}
static bool stored(Witness *w, const Inst *i) {
  if (w->p->ins[i->arg[0]].type == VIEW)
    return refuse(w, "a view is written through");
  Term where = indexed(w, i, i->elem), x = where ? known(w, i->arg[2]) : 0;
  if (!x)
    return false;
  Event e = next_event(w);
  if (e.kind != E_WRITE || e.where != where ||
      !stores(w, &e, x, type_bytes(i->elem)))
    return refuse(w, "an element is not written as it must be");
  changed(w, i->arg[0], i->target);
  remember_element(w, where, i->elem, x, true);
  return true;
}
/* SLICE and BORROW. */
static bool windowed(Witness *w, const Inst *i, unsigned at) {
  Terms *t = &w->terms;
  Term address, length, low = known(w, i->arg[1]), high = known(w, i->arg[2]);
  if (!low || !high || !storage(w, i, &address, &length) ||
      !bounds(w, i, OMIT_FIRST, t_is(t, IS_BELOW, high, low), 404) ||
      !bounds(w, i, OMIT_SECOND, t_is(t, IS_BELOW, length, high), 404))
    return false;
  if (i->op == BORROW && w->p->ins[i->arg[0]].type == VIEW)
    return refuse(w, "a view is lent for writing");
  uint32_t v = value_at(w, at);
  set_value(w, v, t_at(t, address, low, type_bytes(i->elem), 0));
  Term size = t_make(t, T_SUB, high, low);
  set_value(w, v + 1, size);
  learn(w, SUB, size, high, low);
  return true;
}
/* ARRAY and COPY, by one instruction or word by word, always whole words. The
   source of a copy was filled the same way, so all of them hold something. */
enum { BY_WORD = 8 };
static bool filled(Witness *w, const Inst *i, unsigned at) {
  Terms *t = &w->terms;
  uint32_t k = at - w->f->first;
  uint64_t words = ((uint64_t)w->extent[k] * type_bytes(i->elem) + 7) / 8;
  Term to = area_name(w, at),
       from = i->op == COPY ? known_part(w, i->arg[0], 0) : 0;
  if (i->op == COPY && !from)
    return false;
  uint64_t done = 0;
  while (done < words) {
    Event e = next_event(w);
    if (!done && e.kind == (i->op == COPY ? E_COPY : E_FILL) && e.where == to &&
        e.value == from && e.count == words)
      break;
    if (words > BY_WORD)
      return refuse(w, "an array is not filled at once");
    Term x = t_constant(t, 0);
    if (i->op == COPY) {
      if (e.kind != E_READ || e.bytes != 8 ||
          e.where != t_at(t, from, 0, 1, 8 * done))
        return refuse(w, "an array is not copied as it must be");
      w->reg[e.into] = x =
          t_name(t, NAME_WORD, value_at(w, at) * BY_WORD + (uint32_t)done);
      e = next_event(w);
    }
    if (e.kind != E_WRITE || e.where != t_at(t, to, 0, 1, 8 * done) ||
        !stores(w, &e, x, 8))
      return refuse(w, "an array does not begin as it must");
    done++;
  }
  forget_windows(w, at, ALL_BUFFERS);
  forget_elements(w);
  w->now[w->rank[k] / 64] |= UINT64_C(1) << w->rank[k] % 64;
  return true;
}
/* A call of the runtime with nothing on the stack. */
static bool runtime(Witness *w, unsigned routine) {
  Event e = next_event(w);
  if (e.kind != E_CALL || e.to != LINK_ROUTINE(routine))
    return refuse(w, "a routine of the runtime is not called as it must be");
  return true;
}
static bool allocated(Witness *w, const Inst *i, unsigned at) {
  Terms *t = &w->terms;
  Term n = known(w, i->arg[0]);
  uint64_t half[2];
  if (!n || !runtime(w, i->op == NEW ? ROUTINE_NEW : ROUTINE_ALLOC))
    return false;
  reported(w, i->at, half);
  if (w->reg[R_DI] != n ||
      w->reg[R_SI] != t_constant(t, logarithm(type_bytes(i->elem))) ||
      w->reg[R_DX] != t_constant(t, half[0]) ||
      w->reg[R_CX] != t_constant(t, half[1]))
    return refuse(w, "an allocation is asked for something else");
  if (i->op == NEW && holds_owner(w, at))
    return refuse(w, "a buffer is lost to a new one");
  returned(w, 0);
  forget_windows(w, at, ALL_BUFFERS);
  uint32_t v = value_at(w, at);
  set_value(w, v, w->reg[R_AX] = t_name(t, NAME_MADE, v));
  set_value(w, v + 1, n);
  return true;
}
/* A transfer between a standard stream and the bytes of a parameter: the
   routine of this operation and no other, once and in its turn, with the
   address and the length that the parameter came with. That the parameter is a
   slice of u8, and exclusive where its bytes change, is asked again here and
   not taken from the validator. What was known of any element is gone, and
   after a read every window of the same storage as well. */
static bool transferred(Witness *w, const Inst *i, unsigned at) {
  const unsigned reg = i->arg[0], routine = i->op == READ_IN ? ROUTINE_READ
                                            : i->op == WRITE_OUT
                                                ? ROUTINE_WRITE
                                                : ROUTINE_ERROR;
  if (i->n != 1 || reg < w->f->first || reg >= at || i->type != U64)
    return refuse(w, "a transfer has no parameter");
  const Inst *bytes = &w->p->ins[reg];
  if (bytes->op != PARAM || bytes->elem != U8 ||
      (bytes->type != LOAN && (i->op == READ_IN || bytes->type != VIEW)))
    return refuse(w, "a transfer reaches what it may not");
  const Term where = known_part(w, reg, 0), length = known_part(w, reg, 1);
  if (!where || !length || !runtime(w, routine))
    return false;
  if (w->reg[R_DI] != where || w->reg[R_SI] != length)
    return refuse(w, "a transfer is asked for other bytes");
  returned(w, 0);
  if (i->op == READ_IN)
    changed(w, reg, 0);
  const uint32_t v = value_at(w, at);
  set_value(w, v, w->reg[R_AX] = t_name(&w->terms, NAME_RESULT, v));
  return true;
}
bool offered(Witness *w, unsigned reg, unsigned at, bool written,
             Term part[2]) {
  if (reg < w->f->first || reg >= at)
    return refuse(w, "an access has no parameter");
  const Inst *bytes = &w->p->ins[reg];
  if (bytes->elem != U8 || bytes->op != PARAM ||
      (bytes->type != LOAN && (written || bytes->type != VIEW)))
    return refuse(w, "an access reaches what it may not");
  part[0] = known_part(w, reg, 0);
  part[1] = known_part(w, reg, 1);
  return part[0] && part[1];
}
/* An argument or a file: again the one routine of this operation, in its turn,
   with a name or an index and with bytes that the function was given. The name
   is no part of what is written, for the two are different parameters and each
   call has shown those to be apart. */
static bool accessed(Witness *w, const Inst *i, unsigned at) {
  static const unsigned char into[] = {R_DI, R_SI, R_DX, R_CX};
  Term asked[4] = {0};
  unsigned n = 0, routine = ROUTINE_COUNT;
  const bool writes = i->op == ARG_GET || i->op == READ_FILE;
  if (i->type != U64 || i->n != (i->op == ARG_COUNT ? 0 : 2))
    return refuse(w, "an access has other operands");
  if (i->op == ARG_GET) {
    routine = ROUTINE_ARGUMENT;
    if (i->arg[0] < w->f->first || i->arg[0] >= at ||
        w->p->ins[i->arg[0]].type != U64)
      return refuse(w, "an argument has no index");
    if (!(asked[n++] = known(w, i->arg[0])))
      return false;
  } else if (i->op != ARG_COUNT) {
    routine = i->op == READ_FILE ? ROUTINE_READ_FILE : ROUTINE_CREATE_FILE;
    if (writes && i->arg[0] == i->arg[1])
      return refuse(w, "a file is read over its name");
    if (!offered(w, i->arg[0], at, false, asked))
      return false;
    n = 2;
  }
  if (i->n) {
    if (!offered(w, i->arg[1], at, writes, asked + n))
      return false;
    n += 2;
  }
  if (!runtime(w, routine))
    return false;
  for (unsigned k = 0; k < n; k++)
    if (w->reg[into[k]] != asked[k])
      return refuse(w, "an access is asked for something else");
  returned(w, 0);
  if (writes)
    changed(w, i->arg[1], 0);
  const uint32_t v = value_at(w, at);
  set_value(w, v, w->reg[R_AX] = t_name(&w->terms, NAME_RESULT, v));
  return true;
}
/* A socket or the clock: the same for a cell, which is a slice of bytes, before
   or after a number or other bytes. What is lent to an operation counts as
   written, whether its bytes change or the system's idea of it. */
static bool networked(Witness *w, const Inst *i, unsigned at) {
  static const unsigned char into[] = {R_DI, R_SI, R_DX, R_CX};
  static const struct {
    unsigned char op, routine, operands;
    bool number;      /* the first operand is one */
    signed char lent; /* the operand that has to be a loan, or -1 */
  } known_as[] = {{CLOCK, ROUTINE_CLOCK, 0, false, -1},
                  {NET_LISTEN, ROUTINE_LISTEN, 2, true, 1},
                  {NET_CONNECT, ROUTINE_CONNECT, 2, true, 1},
                  {NET_WAIT, ROUTINE_WAIT, 2, true, 1},
                  {NET_READABLE, ROUTINE_READABLE, 2, true, -1},
                  {NET_WRITABLE, ROUTINE_WRITABLE, 2, true, -1},
                  {NET_ACCEPT, ROUTINE_ACCEPT, 2, false, 1},
                  {NET_RECEIVE, ROUTINE_RECEIVE, 2, false, 1},
                  {NET_SEND, ROUTINE_SEND, 2, false, -1},
                  {NET_CLOSE, ROUTINE_CLOSE, 1, false, 0}};
  unsigned k = 0, n = 0;
  while (known_as[k].op != i->op)
    if (++k == sizeof known_as / sizeof *known_as)
      return refuse(w, "an operation is outside what the witness knows");
  const int lent = known_as[k].lent;
  if (i->type != U64 || i->n != known_as[k].operands)
    return refuse(w, "a socket has other operands");
  if (i->n == 2 && lent >= 0 && i->arg[0] == i->arg[1])
    return refuse(w, "a socket is lent to itself");
  Term asked[4] = {0};
  for (unsigned j = 0; j < i->n; j++) {
    const unsigned reg = i->arg[j];
    if (j || !known_as[k].number) {
      if (!offered(w, reg, at, lent == (int)j, asked + n))
        return false;
      n += 2;
      continue;
    }
    if (reg < w->f->first || reg >= at || w->p->ins[reg].type != U64)
      return refuse(w, "a socket has no number");
    if (!(asked[n++] = known(w, reg)))
      return false;
  }
  if (!runtime(w, known_as[k].routine))
    return false;
  for (unsigned j = 0; j < n; j++)
    if (w->reg[into[j]] != asked[j])
      return refuse(w, "a socket is asked for something else");
  returned(w, 0);
  if (lent >= 0)
    changed(w, i->arg[lent], 0);
  const uint32_t v = value_at(w, at);
  set_value(w, v, w->reg[R_AX] = t_name(&w->terms, NAME_RESULT, v));
  return true;
}
/* Scalable networking, DNS, readiness and TLS (EryIR 13): independently
   verifies operand count, parameter/loan/view/u64 kinds, external runtime
   target, exact register assignment (rdi..r8), and memory invalidation. */
static bool netx_checked(Witness *w, const Inst *i, unsigned at) {
  static const unsigned char into[] = {R_DI, R_SI, R_DX, R_CX, R_8};
  static const struct {
    unsigned char op, ext, operands;
    signed char kind[3]; /* 0 = u64, 1 = VIEW u8[], 2 = LOAN mut u8[] */
    signed char lent;
  } spec[] = {
      {NETX_BIND, EXTERNAL_NETX_BIND, 3, {1, 0, 0}, -1},
      {NETX_CONNECT, EXTERNAL_NETX_CONNECT, 3, {1, 0, 0}, -1},
      {NETX_ACCEPT, EXTERNAL_NETX_ACCEPT, 2, {0, 0, -1}, -1},
      {NETX_RECV, EXTERNAL_NETX_RECV, 2, {0, 2, -1}, 1},
      {NETX_SEND, EXTERNAL_NETX_SEND, 2, {0, 1, -1}, -1},
      {NETX_WAIT, EXTERNAL_NETX_WAIT, 2, {0, 2, -1}, 1},
      {NETX_CTL, EXTERNAL_NETX_CTL, 3, {0, 0, 0}, -1},
      {NETX_TLS_CONFIG, EXTERNAL_NETX_TLS_CONFIG, 3, {0, 1, 1}, -1},
      {NETX_RESOLVE, EXTERNAL_NETX_RESOLVE, 2, {1, 2, -1}, 1}};
  unsigned k = 0, n = 0;
  while (spec[k].op != i->op)
    if (++k == sizeof spec / sizeof *spec)
      return refuse(w, "an operation is outside what the witness knows");
  if (i->type != U64 || i->elem || i->target || i->n != spec[k].operands)
    return refuse(w, "a netx operation has other operands");
  if (i->op == NETX_RESOLVE && i->arg[0] == i->arg[1])
    return refuse(w, "a resolution writes over its host name");
  Term asked[5] = {0};
  for (unsigned j = 0; j < i->n; j++) {
    const unsigned reg = i->arg[j];
    if (spec[k].kind[j] == 0) {
      if (reg < w->f->first || reg >= at || w->p->ins[reg].type != U64)
        return refuse(w, "a netx operand has no number");
      if (!(asked[n++] = known(w, reg)))
        return false;
    } else {
      if (!offered(w, reg, at, spec[k].kind[j] == 2, asked + n))
        return false;
      n += 2;
    }
  }
  Event e = next_event(w);
  if (e.kind != E_CALL || e.to != LINK_EXTERNAL(spec[k].ext))
    return refuse(w, "a netx runtime call is not as it must be");
  for (unsigned j = 0; j < n; j++)
    if (w->reg[into[j]] != asked[j])
      return refuse(w, "a netx call is asked for something else");
  returned(w, 0);
  if (spec[k].lent >= 0)
    changed(w, i->arg[spec[k].lent], 0);
  const uint32_t v = value_at(w, at);
  /* C gives it in x0 on ARM64, and there the code has to move it. */
  const unsigned result = w->arm64 ? R_DI : R_AX;
  set_value(w, v, w->reg[result] = t_name(&w->terms, NAME_RESULT, v));
  return true;
}
/* The last declared buffer goes first. */
static bool released(Witness *w, unsigned reg, unsigned first, unsigned n) {
  for (unsigned k = first + n; k-- > first;) {
    uint32_t v;
    if (!buffer_at(w, reg, k, &v))
      return refuse(w, "a release names no buffer");
    Term x = known_part(w, reg, v - value_at(w, reg));
    if (!x || !runtime(w, ROUTINE_DROP))
      return false;
    if (w->reg[R_DI] != x)
      return refuse(w, "another buffer is released");
    returned(w, 0);
  }
  return true;
}
/* The n values from `to` on become those from `from` on. */
static void copied(Witness *w, uint32_t to, uint32_t from, unsigned n) {
  for (unsigned k = 0; k < n; k++)
    w->value[to + k] = w->value[from + k];
}
/* A register as a whole, which may be known without a cell. */
static void taken(Witness *w, uint32_t to, unsigned reg) {
  unsigned n = count_of(w, w->p->ins[reg].type);
  for (unsigned k = 0; k < n; k++)
    set_value(w, to + k, part_of(w, reg, k));
  if (owner_type(w, w->p->ins[reg].type))
    give_up(w, reg);
}
/* An owner must be whole where it is handed on. */
static bool whole(Witness *w, unsigned reg) {
  if (!owner_type(w, w->p->ins[reg].type))
    return true;
  uint32_t v;
  for (unsigned k = 0; buffer_at(w, reg, k, &v); k++)
    if (!known_part(w, reg, v - value_at(w, reg)))
      return false;
  return true;
}
static bool made(Witness *w, const Inst *i, unsigned at) {
  uint32_t v = value_at(w, at);
  for (unsigned n = 0; n < i->n; n++) {
    unsigned reg = w->p->operands[i->arg[0] + n];
    if (!whole(w, reg))
      return false;
    taken(w, v + member_at(w, i->type, n), reg);
  }
  return true;
}
static bool replaced(Witness *w, const Inst *i) {
  uint32_t v;
  unsigned first, n = buffers_in(w->p, w->layout, i->elem);
  if (!leaf_at(w, i->arg[0], i->target, i->elem, &v, &first))
    return refuse(w, "a member does not exist");
  if (i->elem >= BUFFER)
    n = 1;
  if (!whole(w, i->arg[0]) || !whole(w, i->arg[1]) ||
      !released(w, i->arg[0], first, n))
    return false;
  taken(w, v, i->arg[1]);
  for (unsigned k = 0; k < n; k++)
    forget_windows(w, i->arg[0], first + k);
  return true;
}
bool follow_storage(Witness *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  uint32_t v = value_at(w, at), from;
  unsigned n;
  if (i->op != NEW && owner_type(w, i->type) && holds_owner(w, at))
    return refuse(w, "a buffer is lost to a new one");
  switch (i->op) {
  case REGION_ENTER:
  case REGION_EXIT:
    if (!runtime(w, i->op == REGION_ENTER ? ROUTINE_ENTER : ROUTINE_LEAVE))
      return false;
    returned(w, 0);
    if (i->op == REGION_EXIT)
      close_region(w, i->target);
    return true;
  case ALLOC:
  case NEW:
    return allocated(w, i, at);
  case ARRAY:
  case COPY:
    return filled(w, i, at);
  case LEN: {
    if (!buffer_at(w, i->arg[0],
                   w->p->ins[i->arg[0]].type >= TYPE_FIRST ? i->target : 0,
                   &from))
      return refuse(w, "an operation names no storage");
    Term length = known_part(w, i->arg[0], from + 1 - value_at(w, i->arg[0]));
    if (!length)
      return false;
    set_value(w, v, length);
    return true;
  }
  case INDEX:
    return loaded(w, i, at);
  case SET:
    return stored(w, i);
  case SLICE:
  case BORROW:
    return windowed(w, i, at);
  case DROP:
    n = w->p->ins[i->arg[0]].type == HEAP
            ? 1
            : buffers_in(w->p, w->layout, w->p->ins[i->arg[0]].type);
    if (!released(w, i->arg[0], 0, n))
      return false;
    give_up(w, i->arg[0]);
    return true;
  case MOVE:
    if (!whole(w, i->arg[0]))
      return false;
    taken(w, v, i->arg[0]);
    return true;
  case REFILL:
    if (holds_owner(w, i->arg[0]))
      return refuse(w, "a buffer is lost to a new one");
    if (!whole(w, i->arg[1]))
      return false;
    taken(w, value_at(w, i->arg[0]), i->arg[1]);
    return true;
  case MAKE:
    return made(w, i, at);
  case FIELD:
    from = value_at(w, i->arg[0]) +
           member_at(w, w->p->ins[i->arg[0]].type, i->target);
    copied(w, v, from, count_of(w, i->type));
    return true;
  case INSERT:
    copied(w, v, value_at(w, i->arg[0]), count_of(w, i->type));
    taken(w, v + member_at(w, i->type, i->target), i->arg[1]);
    return true;
  case EXTRACT:
    if (!leaf_at(w, i->arg[0], i->target, i->type, &from, &n))
      return refuse(w, "a member does not exist");
    if (!holds_owner(w, i->arg[0]))
      return refuse(w, "a member is read of what owns nothing");
    copied(w, v, from, count_of(w, i->type));
    return true;
  case REPLACE:
    return replaced(w, i);
  case READ_IN:
  case WRITE_OUT:
  case WRITE_ERR:
    return transferred(w, i, at);
  case ARG_COUNT:
  case ARG_GET:
  case READ_FILE:
  case CREATE_FILE:
    return accessed(w, i, at);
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
    return networked(w, i, at);
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
    return netx_checked(w, i, at);
  case PUT_BYTES:
    return put_bytes(w, i, at);
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
    return bulk_read_bytes(w, i, at);
  default:
    return refuse(w, "an operation is outside what the witness knows");
  }
}
/* The discriminants of each enum from the lowest up, neighbours as one run. */
void all_runs(Witness *w) {
  const IR *p = w->p;
  for (unsigned t = 0; t < p->nt; t++) {
    const Type *d = &p->types[t];
    unsigned n = 0;
    w->runs[t] = 0;
    if (d->kind != ENUM)
      continue;
    Stretch *run = &w->run[d->first];
    uint64_t past = 0;
    /* The least one not yet seen, again and again. */
    for (unsigned seen = 0; seen < d->count; seen++) {
      uint64_t least = UINT64_MAX;
      for (unsigned k = 0; k < d->count; k++) {
        uint64_t v = p->variant_value[d->first + k];
        if (v < least && (!seen || v >= past))
          least = v;
      }
      if (n && run[n - 1].low + run[n - 1].span + 1 == least)
        run[n - 1].span++;
      else
        run[n++] = (Stretch){least, 0};
      past = least + 1;
    }
    w->runs[t] = (uint16_t)n;
  }
}
Term to_enum(Witness *w, const Inst *i, Term x) {
  Terms *t = &w->terms;
  unsigned type = i->type - TYPE_FIRST;
  const Stretch *run = &w->run[w->p->types[type].first];
  Term any = 0, bad = 0;
  for (unsigned k = 0; k < w->runs[type]; k++) {
    Term from = t_make(t, T_SUB, x, t_constant(t, run[k].low));
    bad = t_is(t, IS_BELOW, t_constant(t, run[k].span), from);
    any = k ? t_make(t, T_OR, any, t_not(t, bad)) : t_not(t, bad);
  }
  if (w->runs[type] > 1)
    bad = t_is(t, IS_EQUAL, any, t_constant(t, 0));
  return guard(w, bad, 409, i->at) ? x : 0;
}
