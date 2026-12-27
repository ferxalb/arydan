/* What each decoded instruction does to registers, frame and flags. */
#include "backend/check/witness.h"
#include <string.h>
const unsigned char argument_register[ARGUMENTS] = {R_DI, R_SI, R_DX,
                                                    R_CX, R_8,  R_9};
/* Those from 16 on are ARM64's alone, and the first of them are not kept. */
bool is_kept(unsigned r) {
  return r == R_BX || r == R_BP || (r >= R_12 && r <= R_15) ||
         (r >= 23 && r < 27);
}
static bool saves(const Witness *w, unsigned r) {
  for (unsigned k = 0; k < w->saved; k++)
    if (w->kept[k] == r)
      return true;
  return false;
}
bool usable(const Witness *w, unsigned r) {
  return r < (w->arm64 ? GENERAL : R_15 + 1) && r != R_SP &&
         !(r == R_15 && w->stateful) && (!is_kept(r) || saves(w, r));
}
/* A word of the frame that may hold a value, by its number from the top. */
static bool own(const Witness *w, uint32_t word) {
  return word >= w->saved && word < w->depth &&
         (word >= w->marked || !w->area[word]);
}
Term *place_of(Witness *w, uint32_t place) {
  if (place >= PLACE_REG && place < PLACE_REG + GENERAL)
    return usable(w, place - PLACE_REG) ? &w->reg[place - PLACE_REG] : NULL;
  if (place < PLACE_FRAME || !own(w, place - PLACE_FRAME))
    return NULL;
  Cell *cell = &w->frame[place - PLACE_FRAME];
  if (cell->stamp != w->stamp)
    *cell = (Cell){0, w->stamp};
  return &cell->term;
}
/* The word at a distance from rsp, or false if it is no whole word. */
static bool word_at(int32_t offset, uint32_t *word) {
  *word = (uint32_t)offset / 8;
  return offset >= 0 && offset % 8 == 0;
}
Term read_operand(Witness *w, const Where *from) {
  uint32_t word;
  Term x = 0;
  switch (from->at) {
  case AT_VALUE:
    return t_constant(&w->terms, from->value);
  case AT_REG:
    x = from->reg < GENERAL && from->reg != R_SP ? w->reg[from->reg] : 0;
    if (!x)
      refuse(w, "a register is read that holds nothing known");
    return x;
  case AT_STACK:
    if (!word_at(from->offset, &word))
      break;
    if (word < w->depth) {
      Cell *cell = &w->frame[w->depth - 1 - word];
      if (own(w, w->depth - 1 - word) && cell->stamp == w->stamp)
        x = cell->term;
      if (!x)
        refuse(w, "a frame word is read that holds nothing known");
      return x;
    }
    /* Above the return address: the arguments that no register carried, until
       a result replaces them. */
    word -= w->depth + 1; /* the return address itself wraps around */
    if (word < w->arriving || word < w->leaving) {
      if (w->above[word].stamp == w->stamp)
        x = w->above[word].term;
      if (!x)
        refuse(w, "an argument is read that is not there any more");
      return x;
    }
    break;
  default:
    break;
  }
  refuse(w, "memory outside the frame is read");
  return 0;
}
bool write_operand(Witness *w, const Where *to, Term x) {
  uint32_t word;
  if (!x)
    return refuse(w, "a value has no term");
  if (to->at == AT_REG) {
    if (!usable(w, to->reg))
      return refuse(w, "a register of the caller is changed");
    w->reg[to->reg] = x;
    return true;
  }
  if (to->at == AT_STACK && word_at(to->offset, &word)) {
    if (word < w->depth && own(w, w->depth - 1 - word)) {
      w->frame[w->depth - 1 - word] = (Cell){x, w->stamp};
      return true;
    }
    /* The words of the arguments are those of a result as well. */
    if (word > w->depth && word - w->depth - 1 < w->leaving) {
      w->above[word - w->depth - 1] = (Cell){x, w->stamp};
      return true;
    }
  }
  return refuse(w, "memory outside the frame is written");
}
static void flags(Witness *w, Setter by, Term a, Term b, Term result) {
  w->flags.by = by;
  w->flags.a = a;
  w->flags.b = b;
  w->flags.result = result;
}
/* What the instructions do that reach an element of storage, as an event, since
   what an element holds is for EryIR to say. */
static bool touches(Witness *w, const Decoded *d, Event *e) {
  Term where;
  *e = (Event){.kind = E_REFUSED};
  if (d->op == D_FILL || d->op == D_COPY) {
    const Terms *t = &w->terms;
    Term to = w->reg[R_DI], n = w->reg[R_CX], from = w->reg[R_SI];
    bool copy = d->op == D_COPY;
    if (!is_address(t, to) || !is_constant(t, n) ||
        (copy ? !is_address(t, from)
              : w->reg[R_AX] != t_constant(&w->terms, 0))) {
      refuse(w, "storage is filled with something else");
      return true;
    }
    *e = (Event){.kind = copy ? E_COPY : E_FILL,
                 .where = to,
                 .value = copy ? from : 0,
                 .count = t->node[n].value};
    w->reg[R_DI] = w->reg[R_CX] = 0;
    if (copy)
      w->reg[R_SI] = 0;
    return true;
  }
  if ((d->op == D_MOV || d->op == D_EXT) && element_at(w, &d->b, &where)) {
    if (!where)
      return true;
    if (d->a.at != AT_REG || !usable(w, d->a.reg))
      refuse(w, "a register of the caller is changed");
    else
      *e = (Event){.kind = E_READ,
                   .where = where,
                   .bytes = d->op == D_MOV ? 8 : d->bytes,
                   .into = d->a.reg,
                   .sign = d->op == D_EXT && d->sign};
    return true;
  }
  if ((d->op == D_MOV || d->op == D_STORE) && element_at(w, &d->a, &where)) {
    Term x = where ? read_operand(w, &d->b) : 0;
    if (x)
      *e = (Event){.kind = E_WRITE,
                   .where = where,
                   .value = x,
                   .bytes = d->op == D_MOV ? 8 : d->bytes};
    return true;
  }
  return false;
}
/* The address of an element, and of nothing else in the frame. */
static bool addressed(Witness *w, const Decoded *d) {
  Term where;
  if (!element_at(w, &d->b, &where) || !where)
    return refuse(w, "an address is taken that is not of storage");
  return write_operand(w, &d->a, where);
}
/* The condition of a jump or of SETcc, or 0 if the flags do not decide it. */
Term holds_condition(Witness *w, unsigned cc) {
  enum { O = 0, B = 1, E = 2, BE = 3, S = 4, L = 6, G = 7 };
  Terms *t = &w->terms;
  Term a = w->flags.a, b = w->flags.b, r = w->flags.result, x = 0,
       zero = t_constant(t, 0);
  unsigned test = cc >> 1;
  switch (w->flags.by) {
  case F_SUB:
    x = test == O    ? t_is(t, IS_SUB_OVER, a, b)
        : test == B  ? t_is(t, IS_BELOW, a, b)
        : test == E  ? t_is(t, IS_EQUAL, a, b)
        : test == BE ? t_not(t, t_is(t, IS_BELOW, b, a))
        : test == L || (test == S && b == zero) ? t_is(t, IS_LESS, a, b)
        : test == G ? t_not(t, t_is(t, IS_LESS, b, a))
                    : 0;
    break;
  case F_ADD:
    x = test == O   ? t_is(t, IS_ADD_OVER, a, b)
        : test == B ? t_is(t, IS_CARRY, a, b)
        : test == E ? t_is(t, IS_EQUAL, r, zero)
                    : 0;
    break;
  case F_LOGIC:
    x = test == E                ? t_is(t, IS_EQUAL, r, zero)
        : test == S || test == L ? t_is(t, IS_LESS, r, zero)
                                 : 0;
    break;
  case F_MUL:
    x = test == O || test == B ? t_is(t, IS_HIGH, a, b) : 0;
    break;
  case F_IMUL:
    x = test == O || test == B ? t_is(t, IS_MUL_OVER, a, b) : 0;
    break;
  case F_NONE:
    break;
  }
  if (!x)
    refuse(w, "a condition is tested that the flags do not hold");
  return cc & 1 ? t_not(t, x) : x;
}
/* rdx:rax divided by an operand. Neither fault of the instruction is possible:
   the upper half extends the lower, and EryIR has already excluded the divisor
   and the quotient that do not work, which `divides` records. */
static bool divide(Witness *w, const Decoded *d) {
  Terms *t = &w->terms;
  bool sign = d->op == D_IDIV;
  Term x = w->reg[R_AX], y = read_operand(w, &d->a);
  if (!x || !y ||
      w->reg[R_DX] != (sign ? t_make(t, T_SIGN, x, 0) : t_constant(t, 0)))
    return refuse(w, "a division has no proper dividend");
  Term q = t_make(t, sign ? T_SDIV : T_UDIV, x, y);
  if (!q || !t->node[q].divides)
    return refuse(w, "a division could fault");
  w->reg[R_AX] = q;
  w->reg[R_DX] = t_make(t, sign ? T_SREM : T_UREM, x, y);
  flags(w, F_NONE, 0, 0, 0);
  return true;
}
/* An unsigned division that is made in 32 bits if both operands have no more.
   With a the dividend in rax and d the divisor in rcx:

     mov rdx, rax    or rdx, rcx    shr rdx, 32    jne long
     div ecx         jmp done
     long: xor edx, edx    div rcx
     done:

   Without the jump rdx is 0, so a and d are both below 2^32, and edx:eax is a.
   The quotient is at most a and the rest below d, so both fit in 32 bits, and
   writing eax and edx clears the upper halves. With it this is the plain form.
   Either way rax is a / d and rdx a % d, and the instruction faults only for a
   d of 0. The first instruction has the form that the decoder refuses, so
   nothing else begins like this, and no jump leads into the middle. */
static const unsigned char shortest[] = {
    0x48, 0x89, 0xc2, 0x48, 0x09, 0xca, 0x48, 0xc1, 0xea, 0x20, 0x75,
    0x04, 0xf7, 0xf1, 0xeb, 0x05, 0x31, 0xd2, 0x48, 0xf7, 0xf1};
static bool shortest_at(const unsigned char *code, size_t n) {
  return n >= sizeof shortest && code[1] == shortest[1] &&
         !memcmp(code, shortest, sizeof shortest);
}
static bool divide_shortest(Witness *w) {
  static const Decoded plain = {.op = D_DIV, .a = {.at = AT_REG, .reg = R_CX}};
  w->reg[R_DX] = t_constant(&w->terms, 0);
  return divide(w, &plain);
}
static bool execute(Witness *w, const Decoded *d) {
  static const unsigned char kinds[] = {
      [D_ADD] = T_ADD, [D_OR] = T_OR,   [D_AND] = T_AND, [D_SUB] = T_SUB,
      [D_XOR] = T_XOR, [D_SHL] = T_SHL, [D_SHR] = T_SHR, [D_SAR] = T_SAR};
  static const Where dx = {.at = AT_REG, .reg = R_DX},
                     ax = {.at = AT_REG, .reg = R_AX};
  Terms *t = &w->terms;
  Term x, y, r;
  switch (d->op) {
  case D_MOV:
    return write_operand(w, &d->a, read_operand(w, &d->b));
  case D_LEA:
    return addressed(w, d);
  case D_EXT:
    return write_operand(
        w, &d->a, t_extend(t, read_operand(w, &d->b), d->bytes, d->sign));
  case D_XOR:
    if (d->b.at == AT_REG && d->a.reg == d->b.reg) {
      /* Whatever it held, it now holds 0. */
      r = t_constant(t, 0);
      flags(w, F_LOGIC, 0, 0, r);
      return write_operand(w, &d->a, r);
    }
    /* fallthrough */
  case D_ADD:
  case D_SUB:
  case D_OR:
  case D_AND:
    x = read_operand(w, &d->a);
    y = read_operand(w, &d->b);
    r = t_make(t, (TermKind)kinds[d->op], x, y);
    flags(w,
          d->op == D_ADD   ? F_ADD
          : d->op == D_SUB ? F_SUB
                           : F_LOGIC,
          x, y, r);
    return write_operand(w, &d->a, r);
  case D_CMP:
    x = read_operand(w, &d->a);
    y = read_operand(w, &d->b);
    flags(w, F_SUB, x, y, 0);
    return x && y;
  case D_TEST:
    x = read_operand(w, &d->a);
    flags(w, F_LOGIC, 0, 0, x);
    return x;
  case D_IMUL:
    x = read_operand(w, &d->b);
    y = read_operand(w, &d->c);
    flags(w, F_IMUL, x, y, 0);
    return write_operand(w, &d->a, t_make(t, T_MUL, x, y));
  case D_MUL:
    x = read_operand(w, &ax);
    y = read_operand(w, &d->a);
    flags(w, F_MUL, x, y, 0);
    return write_operand(w, &ax, t_make(t, T_MUL, x, y)) &&
           write_operand(w, &dx, t_make(t, T_HIGH, x, y));
  case D_DIV:
  case D_IDIV:
    return divide(w, d);
  case D_NEG:
    x = read_operand(w, &d->a);
    flags(w, F_SUB, t_constant(t, 0), x, 0);
    return write_operand(w, &d->a, t_make(t, T_NEG, x, 0));
  case D_NOT:
    return write_operand(w, &d->a, t_make(t, T_NOT, read_operand(w, &d->a), 0));
  case D_CQO:
    return write_operand(w, &dx, t_make(t, T_SIGN, read_operand(w, &ax), 0));
  case D_SHL:
  case D_SHR:
  case D_SAR:
    x = read_operand(w, &d->a);
    y = read_operand(w, &d->b);
    flags(w, F_NONE, 0, 0, 0);
    return write_operand(w, &d->a, t_make(t, (TermKind)kinds[d->op], x, y));
  case D_SETCC:
    return write_operand(w, &d->a,
                         t_make(t, T_BYTE, holds_condition(w, d->cc), 0));
  default:
    return refuse(w, "an instruction stands where none may");
  }
}
/* Whether the instruction names rsp as a value, which only the first and last
   instructions of a function do. */
static bool moves_stack(const Decoded *d) {
  return d->op == D_PUSH || d->op == D_POP || d->op == D_RET ||
         (d->a.at == AT_REG && d->a.reg == R_SP);
}
static unsigned next(Witness *w, Decoded *d) {
  unsigned n = decode(w->c->code + w->at, w->end - w->at, d);
  if (!n)
    refuse(w, "bytes are not one of the known instructions");
  w->at += n;
  return n;
}
Event step_machine(Witness *w) {
  Decoded d;
  if (w->arm64)
    return step_arm64(w);
  while (w->at < w->end) {
    uint32_t start = w->at;
    unsigned bulk = bulk_at(w->c->code + start, w->end - start);
    if (bulk) {
      w->at += bulk;
      return (Event){.kind = E_PUT};
    }
    EventKind read_kind;
    bulk = bulk_read_at(w->c->code + start, w->end - start, &read_kind);
    if (bulk) {
      w->at += bulk;
      return (Event){.kind = read_kind};
    }
    if (shortest_at(w->c->code + start, w->end - start)) {
      w->at += sizeof shortest;
      if (!divide_shortest(w))
        return (Event){.kind = E_REFUSED};
      continue;
    }
    if (!next(w, &d))
      return (Event){.kind = E_REFUSED};
    /* Where a jump goes, if that is inside the function. */
    int64_t to = (int64_t)w->at + d.distance;
    switch (d.op) {
    case D_JCC:
    case D_JMP: {
      Term when = d.op == D_JCC ? holds_condition(w, d.cc) : 0;
      if (to < 0 || to >= w->c->size || (d.op == D_JCC && !when)) {
        refuse(w, "a jump leaves the function");
        return (Event){.kind = E_REFUSED};
      }
      return (Event){.kind = d.op == D_JCC ? E_BRANCH : E_JUMP,
                     .when = when,
                     .to = (uint32_t)to};
    }
    case D_CALL:
      if (d.distance || w->link == w->c->nlinks ||
          w->c->links[w->link].at != start + 1) {
        refuse(w, "a call has no link");
        return (Event){.kind = E_REFUSED};
      }
      w->linked++;
      return (Event){.kind = E_CALL, .to = w->c->links[w->link++].target};
    default: {
      Event e;
      if (touches(w, &d, &e))
        return e;
      if (moves_stack(&d)) {
        w->at = start;
        return (Event){.kind = E_LEAVE};
      }
      if (!execute(w, &d)) {
        refuse(w, "an instruction has no meaning here");
        return (Event){.kind = E_REFUSED};
      }
    }
    }
  }
  return (Event){.kind = E_END};
}
/* push for each register of the caller that the body changes, then rsp goes
   down. `gap` is the distance from the lowest word written so far to rsp: the
   call has just written the return address, and a push writes where rsp comes
   to be. A write a page or less below the lowest one cannot pass over a guard
   page, so no step may leave more. The body moves rsp only by a call, which
   writes one word below, for its callee or for the trap routine. So the gap
   that stays may be a page less that word, and every function starts with none.
 */
bool prologue(Witness *w) {
  enum { PAGE = 4096, WORD = 8 };
  Decoded d = {0};
  if (w->arm64)
    return prologue_arm64(w);
  w->depth = w->saved = 0;
  w->end = w->c->block[0];
  if (w->end > w->c->size)
    return refuse(w, "a block lies outside the function");
  uint64_t gap = 0;
  while (w->at < w->end) {
    if (!next(w, &d))
      return false;
    if (d.op == D_PUSH && w->saved == w->depth && w->saved < KEPT &&
        is_kept(d.a.reg) && !(d.a.reg == R_15 && w->stateful) &&
        !saves(w, d.a.reg)) {
      w->kept[w->saved++] = d.a.reg;
      w->depth++;
    } else if (d.op == D_SUB && d.a.at == AT_REG && d.a.reg == R_SP &&
               d.b.at == AT_VALUE && d.b.value && d.b.value <= PAGE &&
               d.b.value % WORD == 0 && !gap) {
      w->depth += (unsigned)(d.b.value / WORD);
      gap = d.b.value;
      if (w->depth > w->room)
        return refuse(w, "a frame is too large");
    } else if (d.op == D_MOV && d.a.at == AT_STACK && !d.a.offset && gap)
      gap = 0;
    else
      return refuse(w, "a function does not begin as it must");
  }
  if (gap > PAGE - WORD)
    return refuse(w, "a call could pass over a page of the stack");
  /* The stack is aligned to 16 bytes where a call is made. */
  if (w->depth % 2 == 0)
    return refuse(w, "the stack is not aligned");
  return true;
}
bool epilogue(Witness *w) {
  Decoded d;
  unsigned held = w->saved;
  if (w->arm64)
    return epilogue_arm64(w);
  if (w->depth > w->saved &&
      (!next(w, &d) || d.op != D_ADD || d.a.at != AT_REG || d.a.reg != R_SP ||
       d.b.at != AT_VALUE || d.b.value != 8 * (uint64_t)(w->depth - w->saved)))
    return refuse(w, "a return does not release its frame");
  while (held)
    if (!next(w, &d) || d.op != D_POP || d.a.reg != w->kept[--held])
      return refuse(w, "a register of the caller is not restored");
  if (!next(w, &d) || d.op != D_RET || w->at != w->end)
    return refuse(w, "a function does not end as it must");
  return true;
}
Term passed(const Witness *w, unsigned n) {
  if (n < ARGUMENTS)
    return w->reg[argument_register[n]];
  uint32_t word = n - ARGUMENTS;
  if (word >= w->depth || !own(w, w->depth - 1 - word))
    return 0;
  const Cell *cell = &w->frame[w->depth - 1 - word];
  return cell->stamp == w->stamp ? cell->term : 0;
}
bool returned(Witness *w, uint32_t words) {
  for (unsigned r = 0; r < GENERAL; r++)
    if (!is_kept(r))
      w->reg[r] = 0;
  for (uint32_t n = 0; n < words; n++) {
    if (n >= w->depth || !own(w, w->depth - 1 - n))
      return refuse(w, "a call has no room for what it hands over");
    w->frame[w->depth - 1 - n].term = 0;
  }
  flags(w, F_NONE, 0, 0, 0);
  /* Whoever was called may have written to any storage. */
  forget_elements(w);
  return true;
}
static const unsigned char result_register[RESULTS] = {R_AX, R_DX, R_CX};
void delivered(Witness *w, uint32_t n, Term x) {
  if (n < RESULTS)
    w->reg[result_register[n]] = x;
  else
    w->frame[w->depth - 1 - (n - RESULTS)] = (Cell){x, w->stamp};
}
Term handed(const Witness *w, uint32_t n) {
  if (n < RESULTS)
    return w->reg[result_register[n]];
  const Cell *cell = &w->above[n - RESULTS];
  return cell->stamp == w->stamp ? cell->term : 0;
}
