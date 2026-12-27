/* What each decoded instruction of ARM64 does to registers, frame and flags, in
   the terms that machine.c has for x86-64. The same rules of EryIR read both.

   The registers have the numbers that a claim uses: those that hand something
   over the numbers of the ones that do so on x86-64, then the others. x18 is
   the system's, and x29 and x30 are for frames and calls, so no function may
   name them but where it begins and ends. */
#include "backend/check/decode_arm64.h"
#include "backend/check/witness.h"
enum { NOBODY = 0xff, LINK_REGISTER = 30 };
static const unsigned char here[] = {
    R_DI, R_SI, R_DX, R_CX, R_8, R_9, R_10, R_11,   R_AX,   16,    17,
    18,   19,   20,   21,   22,  27,  28,   NOBODY, R_BX,   R_BP,  R_12,
    R_13, R_14, R_15, 23,   24,  25,  26,   NOBODY, NOBODY, NOBODY};
enum { FIRST_TEMP = 27, SECOND_TEMP };
static Term get(Witness *w, unsigned r) {
  if (r == A_ZERO)
    return t_constant(&w->terms, 0);
  Term x = r < A_ZERO && here[r] != NOBODY ? w->reg[here[r]] : 0;
  if (!x)
    refuse(w, "a register is read that holds nothing known");
  return x;
}
/* Where a value goes, or NULL if no value may go there. */
static Term *into(Witness *w, unsigned r) {
  if (r < A_ZERO && here[r] != NOBODY && usable(w, here[r])) {
    if (here[r] == w->upper_in)
      w->upper = 0;
    return &w->reg[here[r]];
  }
  refuse(w, "a register of the caller is changed");
  return NULL;
}
static bool set(Witness *w, unsigned r, Term x) {
  Term *to = into(w, r);
  if (!x)
    return refuse(w, "a value has no term");
  if (to)
    *to = x;
  return to;
}
static void flags(Witness *w, Setter by, Term a, Term b, Term result) {
  w->flags.by = by;
  w->flags.a = a;
  w->flags.b = b;
  w->flags.result = result;
  w->upper_tested = false;
}
/* A condition of ARM64 as the one of x86-64 that asks the same of what set the
   flags last, or as the overflow of a product. */
static Term condition(Witness *w, unsigned cc) {
  enum {
    IF_EQ,
    IF_NE,
    IF_CS,
    IF_CC,
    IF_VS = 6,
    IF_VC,
    IF_HI,
    IF_LS,
    IF_GE,
    IF_LT,
    IF_GT,
    IF_LE,
    OTHER = 0xff
  };
  static const unsigned char same[] = {
      [IF_EQ] = 4,  [IF_NE] = 5,  [IF_CS] = OTHER, [IF_CC] = OTHER, OTHER,
      OTHER,        [IF_VS] = 0,  [IF_VC] = 1,     [IF_HI] = 7,     [IF_LS] = 6,
      [IF_GE] = 13, [IF_LT] = 12, [IF_GT] = 15,    [IF_LE] = 14};
  enum { OVER = 0, BELOW = 2 };
  Terms *t = &w->terms;
  const Setter by = w->flags.by;
  const unsigned no = cc & 1;
  if (by == F_IMUL) {
    if (cc <= IF_NE)
      return holds_condition(w, OVER | !no);
  } else if (cc == IF_CS || cc == IF_CC) {
    /* A sum sets it when it carries, a difference when it does not borrow. */
    if (by == F_ADD || by == F_SUB)
      return holds_condition(w, BELOW | (by == F_ADD ? no : !no));
  } else if (cc < sizeof same && same[cc] != OTHER) {
    /* An upper half that is not 0 is a product that needs it. */
    if (by == F_SUB && cc <= IF_NE && w->flags.b == t_constant(t, 0) &&
        w->upper_tested) {
      const Term high = t_is(t, IS_HIGH, w->of[0], w->of[1]);
      return no ? high : t_not(t, high);
    }
    return holds_condition(w, same[cc]);
  }
  refuse(w, "a condition is tested that the flags do not hold");
  return 0;
}
/* A place in memory. One that a constant in a register is a part of is known
   as well, which frames need that are larger than an instruction can say. */
static bool place(Witness *w, const Arm *a, Where *at) {
  *at = (Where){.at = AT_MEMORY, .offset = a->indexed ? 0 : (int32_t)a->value};
  if (a->n == A_STACK) {
    at->at = AT_STACK;
    if (!a->indexed)
      return true;
    const Term x = get(w, a->m);
    const uint64_t v = is_constant(&w->terms, x) ? w->terms.node[x].value : 0;
    if (!v || v > (uint32_t)INT32_MAX >> a->shift)
      return refuse(w, "memory outside the frame is reached");
    at->offset = (int32_t)(v << a->shift);
    return true;
  }
  if (here[a->n] == NOBODY || (a->indexed && here[a->m] == NOBODY))
    return refuse(w, "memory outside the frame is reached");
  at->reg = here[a->n];
  if (a->indexed) {
    at->index = here[a->m];
    at->scale = (unsigned char)(1 << a->shift);
  }
  return true;
}
static Event load(Witness *w, const Arm *a) {
  const Event none = {.kind = E_REFUSED};
  Where from;
  Term where, *to = into(w, a->d);
  if (!to || !place(w, a, &from))
    return none;
  if (element_at(w, &from, &where))
    return !where ? none
                  : (Event){.kind = E_READ,
                            .where = where,
                            .bytes = a->bytes,
                            .into = here[a->d],
                            .sign = a->sign};
  const Term x = read_operand(w, &from);
  *to = a->bytes == 8 ? x : t_extend(&w->terms, x, a->bytes, a->sign);
  return *to ? (Event){.kind = E_END} : none;
}
static Event store(Witness *w, const Arm *a) {
  const Event none = {.kind = E_REFUSED};
  Where to;
  Term where;
  const Term x = get(w, a->d);
  if (!x || !place(w, a, &to))
    return none;
  if (element_at(w, &to, &where))
    return !where ? none
                  : (Event){.kind = E_WRITE,
                            .where = where,
                            .value = x,
                            .bytes = a->bytes};
  if (a->bytes != 8) {
    refuse(w, "a part of a frame word is written");
    return none;
  }
  return write_operand(w, &to, x) ? (Event){.kind = E_END} : none;
}
/* Words of storage from x0 on, 0 or those from x1 on. The loop runs once before
   it counts, so no words are not what it can do. */
static Event many(Witness *w, bool copied) {
  const Terms *t = &w->terms;
  const Term to = w->reg[R_DI], n = w->reg[R_CX], from = w->reg[R_SI];
  if (!is_address(t, to) || !is_constant(t, n) || !t->node[n].value ||
      (copied && !is_address(t, from))) {
    refuse(w, "storage is filled with something else");
    return (Event){.kind = E_REFUSED};
  }
  const Event e = {.kind = copied ? E_COPY : E_FILL,
                   .where = to,
                   .value = copied ? from : 0,
                   .count = t->node[n].value};
  w->reg[R_DI] = w->reg[R_CX] = 0;
  if (copied)
    w->reg[R_SI] = w->reg[FIRST_TEMP] = 0;
  flags(w, F_NONE, 0, 0, 0);
  return e;
}
/* Sums and differences, of numbers or of an address and a number. */
static bool sum(Witness *w, const Arm *a) {
  Terms *t = &w->terms;
  const bool minus = a->op == A_SUB;
  if (a->n == A_STACK) {
    /* The address of an array of the frame, and of nothing else there. */
    const Where at = {.at = AT_STACK, .offset = (int32_t)a->value};
    Term where;
    if (minus || !a->number || !element_at(w, &at, &where) || !where)
      return refuse(w, "an address is taken that is not of storage");
    return set(w, a->d, where);
  }
  Term x = get(w, a->n), y = a->number ? t_constant(t, a->value) : get(w, a->m);
  if (!x || !y)
    return false;
  if (is_address(t, x) && !a->flags)
    return set(w, a->d,
               minus ? a->number ? t_at(t, x, 0, 0, 0 - a->value) : 0
                     : t_at(t, x, y, 1u << a->shift, 0));
  if (a->shift)
    return refuse(w, "an address is taken that is not of storage");
  if (minus && a->n == A_ZERO && !a->number) {
    if (a->flags)
      flags(w, F_SUB, x, y, 0);
    return set(w, a->d, t_make(t, T_NEG, y, 0));
  }
  if (minus && a->flags && a->d == A_ZERO) {
    flags(w, F_SUB, x, y, 0);
    w->upper_tested = x == w->upper && here[a->n] == w->upper_in;
    return true;
  }
  const Term r = t_make(t, minus ? T_SUB : T_ADD, x, y);
  if (a->flags)
    flags(w, minus ? F_SUB : F_ADD, x, y, r);
  return set(w, a->d, r);
}
static bool on_bits(Witness *w, const Arm *a) {
  Terms *t = &w->terms;
  if (a->op == A_OR && a->n == A_ZERO && !a->number)
    return set(w, a->d, get(w, a->m)); /* mov, of an address too */
  const Term x = get(w, a->n),
             y = a->number ? t_constant(t, a->value) : get(w, a->m),
             r = t_make(t,
                        a->op == A_AND  ? T_AND
                        : a->op == A_OR ? T_OR
                                        : T_XOR,
                        x, y);
  if (a->flags)
    flags(w, F_LOGIC, 0, 0, r);
  return set(w, a->d, r);
}
/* EryIR has already excluded the divisor and the quotient that do not work, and
   `divides` records that. What ARM64 gives for them is never asked for. */
static bool divide(Witness *w, const Arm *a) {
  Terms *t = &w->terms;
  const Term x = get(w, a->n), y = get(w, a->m),
             q = x && y ? t_make(t, a->op == A_SDIV ? T_SDIV : T_UDIV, x, y)
                        : 0;
  if (!q || !t->node[q].divides)
    return refuse(w, "a division could fault");
  return set(w, a->d, q);
}
/* a - n * m, which is the rest if n is what a divided by m makes, however that
   was reached: by a shift, or as a number if both are. */
static bool rest(Witness *w, const Arm *a) {
  Terms *t = &w->terms;
  const Term from = get(w, a->a), q = get(w, a->n), by = get(w, a->m);
  if (!from || !q || !by)
    return false;
  if (q == t_make(t, T_UDIV, from, by))
    return set(w, a->d, t_make(t, T_UREM, from, by));
  if (q == t_make(t, T_SDIV, from, by))
    return set(w, a->d, t_make(t, T_SREM, from, by));
  return set(w, a->d, t_make(t, T_SUB, from, t_make(t, T_MUL, q, by)));
}
static bool execute(Witness *w, const Arm *a) {
  Terms *t = &w->terms;
  Term x, y;
  switch (a->op) {
  case A_CONSTANT:
    return set(w, a->d, t_constant(t, a->value));
  case A_ADD:
  case A_SUB:
    return sum(w, a);
  case A_AND:
  case A_OR:
  case A_XOR:
    return on_bits(w, a);
  case A_NOT:
    return set(w, a->d, t_make(t, T_NOT, get(w, a->m), 0));
  case A_MUL:
    return set(w, a->d, t_make(t, T_MUL, get(w, a->n), get(w, a->m)));
  case A_HIGH: /* which two constants have too, but as a number */
    w->of[0] = get(w, a->n);
    w->of[1] = get(w, a->m);
    x = t_make(t, T_HIGH, w->of[0], w->of[1]);
    if (!set(w, a->d, x))
      return false;
    w->upper = x;
    w->upper_in = here[a->d];
    return true;
  case A_PRODUCT:
    x = get(w, a->n);
    y = get(w, a->m);
    flags(w, F_IMUL, x, y, 0);
    w->reg[SECOND_TEMP] = 0;
    return set(w, a->d, t_make(t, T_MUL, x, y));
  case A_UDIV:
  case A_SDIV:
    return divide(w, a);
  case A_REST:
    return rest(w, a);
  case A_SHL:
  case A_SHR:
  case A_SAR:
    y = a->number ? t_constant(t, a->value) : get(w, a->m);
    return set(w, a->d,
               t_make(t,
                      a->op == A_SHL   ? T_SHL
                      : a->op == A_SHR ? T_SHR
                                       : T_SAR,
                      get(w, a->n), y));
  case A_EXTEND:
    return set(w, a->d, t_extend(t, get(w, a->n), a->bytes, a->sign));
  case A_SET: /* all of the register, so the value is the condition */
    return set(w, a->d, condition(w, a->cc));
  default:
    return refuse(w, "an instruction stands where none may");
  }
}
static unsigned next(Witness *w, Arm *a) {
  const unsigned n = decode_arm64(w->c->code + w->at, w->end - w->at, a);
  if (!n)
    refuse(w, "bytes are not one of the known instructions");
  w->at += n;
  return n;
}
Event step_arm64(Witness *w) {
  const Event refused = {.kind = E_REFUSED};
  Arm a;
  while (w->at < w->end) {
    const uint32_t start = w->at;
    if (!next(w, &a))
      return refused;
    Event e;
    switch (a.op) {
    case A_PUT:
      return (Event){.kind = E_PUT};
    case A_FIND:
      return (Event){.kind = E_FIND};
    case A_COUNT:
      return (Event){.kind = E_COUNT};
    case A_EQ:
      return (Event){.kind = E_EQ};
    case A_PREFIX:
      return (Event){.kind = E_PREFIX};
    case A_FILL:
    case A_COPY:
      return many(w, a.op == A_COPY);
    case A_JUMP:
    case A_BRANCH: {
      const int64_t to = (int64_t)start + a.distance;
      const Term when = a.op == A_BRANCH ? condition(w, a.cc) : 0;
      if (to < 0 || to >= w->c->size || (a.op == A_BRANCH && !when)) {
        refuse(w, "a jump leaves the function");
        return refused;
      }
      return (Event){.kind = a.op == A_BRANCH ? E_BRANCH : E_JUMP,
                     .when = when,
                     .to = (uint32_t)to};
    }
    case A_CALL:
      if (w->bare || w->link == w->c->nlinks ||
          w->c->links[w->link].at != start) {
        refuse(w, w->bare ? "a function without a frame calls another"
                          : "a call has no link");
        return refused;
      }
      w->linked++;
      return (Event){.kind = E_CALL, .to = w->c->links[w->link++].target};
    case A_LOAD:
      if (a.d == LINK_REGISTER)
        break;
      e = load(w, &a);
      if (e.kind != E_END)
        return e;
      continue;
    case A_STORE:
      e = store(w, &a);
      if (e.kind != E_END)
        return e;
      continue;
    case A_LOAD_TWO:
    case A_RETURN:
      break;
    default:
      if (a.d == A_STACK)
        break;
      if (!execute(w, &a)) {
        refuse(w, "an instruction has no meaning here");
        return refused;
      }
      continue;
    }
    /* The way out, which only a return may take. */
    w->at = start;
    return (Event){.kind = E_LEAVE};
  }
  return (Event){.kind = E_END};
}
/* sub sp, then the link and the registers of the caller that change into the
   highest words, two at a time, and more of sub sp. A word that is not written
   may only lie so far below one that is that no guard page fits between. A call
   writes nothing, but whoever is called writes at most 16 bytes below. A
   function that needs no frame has nothing here, calls nobody and leaves these
   registers and the stack alone. */
enum { PAGE = 4096, BELOW = 16, STEP = PAGE - BELOW, NEAR = 504 };
static bool may_save(const Witness *w, unsigned r) {
  if (r >= A_ZERO || here[r] == NOBODY || !is_kept(here[r]) ||
      (here[r] == R_15 && w->stateful) || w->saved == KEPT)
    return false;
  for (unsigned k = 0; k < w->saved; k++)
    if (w->kept[k] == here[r])
      return false;
  return true;
}
bool prologue_arm64(Witness *w) {
  static const char form[] = "a function does not begin as it must";
  Arm a;
  w->depth = w->saved = w->first = 0;
  w->end = w->c->block[0];
  if (w->end > w->c->size)
    return refuse(w, "a block lies outside the function");
  w->bare = !w->end;
  if (w->bare) {
    w->depth = w->saved = 1; /* a word that is nobody's */
    w->kept[0] = GENERAL;
    return !w->arriving && !w->leaving
               ? true
               : refuse(w, "a function without a frame takes words");
  }
  if (!next(w, &a) || a.op != A_SUB || !a.number || a.flags || a.d != A_STACK ||
      a.n != A_STACK || !a.value || a.value > NEAR || a.value % 16)
    return refuse(w, form);
  w->first = (uint32_t)a.value;
  uint64_t whole = w->first;
  uint32_t top = w->first; /* what lies above it is written */
  bool linked = false;
  while (w->at < w->end) {
    const uint32_t start = w->at;
    if (!next(w, &a))
      return false;
    if (a.op != A_STORE_TWO && a.op != A_STORE) {
      w->at = start;
      break;
    }
    const bool two = a.op == A_STORE_TWO;
    const uint32_t size = two ? 16 : 8;
    if (top < size || a.value != top - size || a.n != A_STACK || a.bytes % 8 ||
        a.indexed)
      return refuse(w, form);
    /* The higher one of two is the second. */
    const unsigned r[2] = {two ? a.a : a.d, a.d};
    for (unsigned k = 0; k < size / 8; k++) {
      if (!linked) {
        if (r[k] != LINK_REGISTER)
          return refuse(w, form);
        linked = true;
      } else if (!may_save(w, r[k]))
        return refuse(w, form);
      else
        w->kept[w->saved++] = here[r[k]];
    }
    top -= size;
  }
  if (!linked)
    return refuse(w, form);
  uint64_t gap = top;
  while (w->at < w->end) {
    if (!next(w, &a))
      return false;
    if (a.op == A_SUB && a.number && !a.flags && a.d == A_STACK &&
        a.n == A_STACK && a.value && a.value % 16 == 0 &&
        gap + a.value <= PAGE) {
      whole += a.value;
      gap += a.value;
      if (whole / 8 > w->room)
        return refuse(w, "a frame is too large");
    } else if (a.op == A_STORE && a.bytes == 8 && a.d == A_ZERO &&
               a.n == A_STACK && !a.indexed && !a.value && gap)
      gap = 0;
    else
      return refuse(w, form);
  }
  if (gap > PAGE - BELOW)
    return refuse(w, "a call could pass over a page of the stack");
  /* The word above the frame has the link, as the return address on x86-64. */
  w->depth = (unsigned)(whole / 8 - 1);
  return true;
}
bool epilogue_arm64(Witness *w) {
  const uint32_t whole = 8 * (w->depth + 1);
  uint32_t top = w->first;
  Arm a;
  if (!w->bare) {
    if (whole > w->first &&
        (!next(w, &a) || a.op != A_ADD || !a.number || a.flags ||
         a.d != A_STACK || a.n != A_STACK || a.value != whole - w->first))
      return refuse(w, "a return does not release its frame");
    for (unsigned k = 0; k <= w->saved; k += 2) {
      /* The link, then those that were saved, in the same order. */
      const bool two = k < w->saved;
      top -= two ? 16 : 8;
      if (!next(w, &a) || a.op != (two ? A_LOAD_TWO : A_LOAD) ||
          a.n != A_STACK || a.indexed || a.value != top || a.bytes % 8 ||
          a.sign)
        return refuse(w, "a register of the caller is not restored");
      const unsigned r[2] = {two ? a.a : a.d, a.d};
      for (unsigned j = 0; j <= two; j++)
        if (k + j ? here[r[j]] != w->kept[k + j - 1] : r[j] != LINK_REGISTER)
          return refuse(w, "a register of the caller is not restored");
    }
    if (!next(w, &a) || a.op != A_ADD || !a.number || a.flags ||
        a.d != A_STACK || a.n != A_STACK || a.value != w->first)
      return refuse(w, "a return does not release its frame");
  }
  if (!next(w, &a) || a.op != A_RETURN || w->at != w->end)
    return refuse(w, "a function does not end as it must");
  return true;
}
unsigned piece_arm64(const unsigned char *code, size_t n, Piece *p) {
  Arm a;
  const unsigned length = decode_arm64(code, n, &a);
  *p = (Piece){.kind = P_OTHER};
  if (length && a.op == A_CONSTANT && here[a.d] != NOBODY)
    *p = (Piece){.kind = P_CONSTANT, .reg = here[a.d], .value = a.value};
  else if (length && a.op == A_JUMP)
    *p = (Piece){.kind = P_JUMP, .distance = (int64_t)a.distance - length};
  return length;
}
bool stops_arm64(const unsigned char *code) {
  static const unsigned char want[] = {0x00, 0x00, 0x00, 0x94,
                                       0x20, 0x00, 0x20, 0xd4};
  for (unsigned k = 0; k < sizeof want; k++)
    if (code[k] != want[k])
      return false;
  return true;
}
