/* Final operations to the bytes of ARM64. An operation on two operands works in
   the register that is to hold its result, and one that memory or a large
   constant takes part in loads that first. What an operation leaves in the
   flags is only made where a jump or M_SET reads it. */
#include "backend/native/arm64/arm64.h"
#include <string.h>
enum { ZERO = 31, STACK_POINTER = 31, LINK = 30, PAGE = 4096 };
/* Registers as the operations have them, and which ones they are here. x18 is
   the system's and x29 the frame of whoever has one, so nothing names them. */
static const unsigned char hardware[] = {
    [RAX] = 8,  [RCX] = 3, [RDX] = 2,  [RBX] = 19, [RSP] = STACK_POINTER,
    [RBP] = 20, [RSI] = 1, [RDI] = 0,  [R8] = 4,   [R9] = 5,
    [R10] = 6,  [R11] = 7, [R12] = 21, [R13] = 22, [R14] = 23,
    [R15] = 24, 9,         10,         11,         12,
    13,         14,        15,         25,         26,
    27,         28,        16,         17};
static const unsigned char scratch[] = {RSI, RDI, R8, R9, R10, R11, 16,
                                        17,  18,  19, 20, 21,  22},
                           kept[] = {RBX, RBP, R12, R13, R14,
                                     23,  24,  25,  26,  R15},
                           argument[] = {RDI, RSI, RDX, RCX, R8, R9};
const Registers arm64_registers = {scratch, kept, argument, 13, 10, 6, 3};
const Registers arm64_fewer_registers = {scratch, kept, argument, 13, 9, 6, 3};
/* The two that hold what an operation loads for itself. */
enum { VALUE = 16, ADDRESS = 17 };
/* What the flags say, as the conditions to read them depend on it. */
typedef enum { BY_SUB, BY_ADD, BY_PRODUCT } Setter;
typedef struct {
  unsigned char *at;
  uint32_t n;
  Setter by;
} Out;
static void word(Out *b, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    b->at[b->n++] = (unsigned char)(v >> (8 * k));
}
/* An operation on three registers. */
static void three(Out *b, uint32_t op, unsigned d, unsigned n, unsigned m) {
  word(b, op | m << 16 | n << 5 | d);
}
/* The fewest of movz or movn and then movk, by increasing place. */
static void constant(Out *b, unsigned d, uint64_t v) {
  unsigned zeros = 0, ones = 0;
  for (unsigned k = 0; k < 4; k++) {
    const uint64_t part = v >> (16 * k) & 0xffff;
    zeros += !part;
    ones += part == 0xffff;
  }
  const bool inverse = ones > zeros;
  const uint64_t rest = inverse ? 0xffff : 0;
  bool begun = false;
  for (unsigned k = 0; k < 4; k++) {
    const uint32_t part = (uint32_t)(v >> (16 * k) & 0xffff);
    if (part == rest && (begun || k < 3))
      continue;
    if (part == rest) { /* all are the same: the first one says so */
      word(b, (inverse ? 0x92800000 : 0xd2800000) | d);
      return;
    }
    const uint32_t op = begun ? 0xf2800000 : inverse ? 0x92800000 : 0xd2800000;
    word(b, op | k << 21 | (begun || !inverse ? part : 0xffff - part) << 5 | d);
    begun = true;
  }
}
/* d = n + v or n - v, where either register may be the stack pointer, for a
   value below 2^24. */
static void step(Out *b, bool minus, unsigned d, unsigned n, uint32_t v) {
  const uint32_t op = minus ? 0xd1000000 : 0x91000000;
  if (v >> 12) {
    word(b, op | 1 << 22 | v >> 12 << 10 | n << 5 | d);
    n = d;
  }
  if (v & 0xfff || !(v >> 12))
    word(b, op | (v & 0xfff) << 10 | n << 5 | d);
}
/* The address base + index * scale + distance: what a load can still add to a
   register is left to it if `size` bytes are loaded, and with a size of 0 all
   of it goes to `d`. */
typedef struct {
  unsigned base, index;
  uint32_t offset; /* in units of the size */
  bool indexed;
} Address;
static Address reach(Out *b, const Operand *o, unsigned size) {
  unsigned base = STACK_POINTER;
  int64_t distance = 0;
  Address a = {0};
  if (o->kind == MEMORY) {
    base = hardware[o->memory.base];
    distance = o->memory.distance;
    a.indexed = o->memory.scale;
    a.index = hardware[o->memory.index];
  } else
    distance = o->offset;
  a.base = base;
  if (!a.indexed && size && distance >= 0 && !(distance % size) &&
      distance / size < 4096) {
    a.offset = (uint32_t)(distance / size);
    return a;
  }
  if (!distance && !(a.indexed && base == STACK_POINTER))
    return a;
  a.base = ADDRESS;
  if (distance > -(1 << 24) && distance < 1 << 24)
    step(b, distance < 0, ADDRESS, base,
         (uint32_t)(distance < 0 ? -distance : distance));
  else {
    /* Only a register, as no frame has so many bytes. */
    constant(b, ADDRESS, (uint64_t)distance);
    three(b, 0x8b000000, ADDRESS, base, ADDRESS);
  }
  return a;
}
/* A load or a store of 1, 2, 4 or 8 bytes. */
static void access(Out *b, const Operand *o, unsigned bytes, bool store,
                   bool sign, unsigned t) {
  const unsigned size = bytes == 8 ? 3 : bytes == 4 ? 2 : bytes == 2 ? 1 : 0;
  const Address a = reach(b, o, bytes);
  const uint32_t what = store               ? 0
                        : sign && bytes < 8 ? 2
                                            : 1,
                 op = (uint32_t)size << 30 | what << 22 | a.base << 5 | t;
  if (a.indexed)
    word(b, op | 0x38206800 | (uint32_t)a.index << 16 | (size ? 1u << 12 : 0));
  else
    word(b, op | 0x39000000 | a.offset << 10);
}
/* An operand in a register: in its own, or in the one given. */
static unsigned in(Out *b, const Operand *o, unsigned spare) {
  if (o->kind == REGISTER)
    return hardware[o->reg];
  if (o->kind == NUMBER) {
    if (!o->value)
      return ZERO;
    constant(b, spare, o->value);
  } else
    access(b, o, 8, false, false, spare);
  return spare;
}
/* Whether add and sub can carry a constant, and as which 13 bits. */
static bool short_sum(uint64_t v, uint32_t *bits) {
  if (v >> 12 && (v & 0xfff || v >> 24))
    return false;
  *bits = (uint32_t)(v >> 12 ? 1u << 22 | (uint32_t)(v >> 12) << 10 : v << 10);
  return true;
}
/* The same for operations on bits: an unbroken run of ones, turned around. */
static bool short_bits(uint64_t v, uint32_t *bits) {
  unsigned ones = 0, turn = 0;
  if (!v || !~v)
    return false;
  while (!(v & 1) || v >> 63) { /* until the run begins at the bottom */
    v = v >> 63 | v << 1;
    turn++;
  }
  while (v >> ones & 1)
    ones++;
  if (v >> ones)
    return false;
  *bits = 1u << 22 | turn << 16 | (ones - 1) << 10;
  return true;
}
/* Whether a jump or M_SET reads what operation k leaves in the flags. Those
   between them and it leave the flags alone. */
static bool read_later(const Selection *s, uint32_t k) {
  while (++k < s->n)
    switch ((MachineOp)s->code[k].op) {
    case M_JUMP:
      return s->code[k].cc != ALWAYS;
    case M_SET:
      return true;
    case M_MOV:
    case M_EXTEND:
    case M_LEA:
    case M_STORE:
    case M_NOT:
    case M_CQO:
      continue;
    default:
      return false;
    }
  return false;
}
static void compare(Out *b, unsigned n, const Operand *with) {
  uint32_t bits;
  b->by = BY_SUB;
  if (with->kind == NUMBER && short_sum(with->value, &bits))
    word(b, 0xf1000000 | bits | n << 5 | ZERO);
  else if (with->kind == NUMBER && short_sum(0 - with->value, &bits))
    word(b, 0xb1000000 | bits | n << 5 | ZERO);
  else
    three(b, 0xeb000000, ZERO, n, in(b, with, VALUE));
}
/* Whether an addition to d of 12 bits would read as the second half of what
   stands before it, as step writes a constant of 24 bits. The two are then
   different values, and no reader could tell. */
static bool halves(const Out *b, uint32_t op, unsigned d) {
  if (b->n < 4)
    return false;
  const unsigned char *at = b->at + b->n - 4;
  const uint32_t before = at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
                          (uint32_t)at[3] << 24;
  return (before & 0xffc0001f) == (op | 1u << 22 | d);
}
/* d = n op m, with the flags if somebody reads them. */
static void operation(Out *b, const Machine *m, unsigned n, bool flags) {
  static const uint32_t by_register[] = {[M_ADD] = 0x8b000000,
                                         [M_OR] = 0xaa000000,
                                         [M_AND] = 0x8a000000,
                                         [M_SUB] = 0xcb000000,
                                         [M_XOR] = 0xca000000},
                        by_number[] = {[M_ADD] = 0x91000000,
                                       [M_OR] = 0xb2000000,
                                       [M_AND] = 0x92000000,
                                       [M_SUB] = 0xd1000000,
                                       [M_XOR] = 0xd2000000};
  const unsigned d = hardware[m->to.reg];
  const bool sum = m->op == M_ADD || m->op == M_SUB;
  /* and sets them by itself, or and xor cannot. */
  const uint32_t set = !flags           ? 0
                       : sum            ? 1u << 29
                       : m->op == M_AND ? 3u << 29
                                        : 0;
  uint32_t bits;
  if (m->from.kind == NUMBER &&
      (sum ? short_sum : short_bits)(m->from.value, &bits) &&
      !(sum && n == d && !(bits >> 22) && halves(b, by_number[m->op], d)))
    word(b, by_number[m->op] | set | bits | n << 5 | d);
  else
    three(b, by_register[m->op] | set, d, n, in(b, &m->from, VALUE));
  b->by = m->op == M_ADD ? BY_ADD : BY_SUB;
  if (flags && !sum && !set)
    word(b, 0xf100001f | d << 5); /* cmp d, 0 */
}
/* d = n * m. Three instructions tell whether 64 bits with a sign hold it. */
static void product(Out *b, unsigned d, unsigned n, unsigned m, bool flags) {
  if (flags)
    three(b, 0x9b407c00, ADDRESS, n, m); /* smulh */
  three(b, 0x9b007c00, d, n, m);
  if (flags) {
    word(b, 0xeb80fc1f | d << 16 | ADDRESS << 5); /* cmp x17, d, asr 63 */
    b->by = BY_PRODUCT;
  }
}
/* Quotient and rest. `bytes` says which of the two is read: 1, 2 or both. */
static void divide(Out *b, const Machine *m) {
  const unsigned a = hardware[RAX], rest = hardware[RDX],
                 by = in(b, &m->to, ADDRESS);
  const uint32_t op = m->op == M_IDIV ? 0x9ac00c00 : 0x9ac00800;
  const unsigned q = m->bytes == 1 ? a : VALUE;
  three(b, op, q, a, by);
  if (m->bytes != 1)
    word(b, 0x9b008000 | by << 16 | a << 10 | q << 5 | rest); /* msub */
  if (m->bytes != 1 && m->bytes != 2)
    three(b, 0xaa0003e0, a, 0, q);
}
static void shift(Out *b, const Machine *m, unsigned n) {
  const unsigned d = hardware[m->to.reg];
  const uint32_t by = (uint32_t)m->from.value;
  if (m->from.kind != NUMBER || !by) {
    static const uint32_t ops[] = {
        [M_SHL] = 0x9ac02000, [M_SHR] = 0x9ac02400, [M_SAR] = 0x9ac02800};
    three(b, ops[m->op], d, n, in(b, &m->from, VALUE));
    return;
  }
  const uint32_t op = m->op == M_SAR ? 0x93400000 : 0xd3400000;
  if (m->op == M_SHL)
    word(b, op | (64 - by) << 16 | (63 - by) << 10 | n << 5 | d);
  else
    word(b, op | by << 16 | 63u << 10 | n << 5 | d);
}
static void extend(Out *b, const Machine *m) {
  const unsigned d = hardware[m->to.reg];
  if (m->from.kind != REGISTER) {
    access(b, &m->from, m->bytes, false, m->sign, d);
    return;
  }
  const unsigned n = hardware[m->from.reg];
  if (m->sign)
    word(b, 0x93400000 | (8u * m->bytes - 1) << 10 | n << 5 | d);
  else if (m->bytes == 4)
    three(b, 0x2a0003e0, d, 0, n);
  else
    word(b, 0x53000000 | (8u * m->bytes - 1) << 10 | n << 5 | d);
}
/* Words upwards from x0, x3 of them: 0, or those from x1 on. */
static void words(Out *b, bool copied) {
  if (copied)
    word(b, 0xf8408430);                     /* ldr x16, [x1], 8 */
  word(b, copied ? 0xf8008410 : 0xf800841f); /* str x16 or xzr, [x0], 8 */
  word(b, 0xf1000463);                       /* subs x3, x3, 1 */
  word(b, copied ? 0x54ffffa1 : 0x54ffffc1); /* b.ne to the first */
}
/* The registers of the caller that change, two at a time, the link highest.
   Everything below them is the rest of the frame. */
static void saved(Out *b, const Work *w, uint32_t top, bool store) {
  unsigned reg[13], n = 0;
  reg[n++] = LINK;
  for (unsigned k = 0; k < w->saved; k++)
    reg[n++] = hardware[w->pushed[k]];
  for (unsigned k = 0; k < n; k += 2) {
    /* Two lie from the lower address up. */
    const uint32_t at = top / 8 - k - 2;
    if (k + 1 < n)
      word(b, (store ? 0xa9000000 : 0xa9400000) | at << 15 |
                  (uint32_t)reg[k] << 10 | STACK_POINTER << 5 | reg[k + 1]);
    else
      word(b, (store ? 0xf9000000 : 0xf9400000) | (at + 1) << 10 |
                  STACK_POINTER << 5 | reg[k]);
  }
}
/* How far the stack pointer goes down before those are stored: as far as it has
   to, unless that is too far for the instructions that store them. */
static uint32_t first_step(const Work *w, uint32_t whole) {
  enum { NEAR = 504 };
  return whole <= NEAR ? whole : (8 * (w->saved + 1) + 15) / 16 * 16;
}
/* A function without a frame: nothing is saved or kept, nothing arrives or
   leaves on the stack, and what it calls is the routine of a trap, which does
   not come back. */
static bool bare(const Selection *s) {
  const Work *w = s->w;
  const Words n = words_of(w, w->f);
  if (w->saved + w->areas + w->spills + w->outgoing ||
      n.arguments > arm64_registers.narguments ||
      n.results > arm64_registers.nresults)
    return false;
  for (uint32_t k = 0; k < s->n; k++)
    if (s->code[k].op == M_CALL && s->code[k].label != LINK_TRAP)
      return false;
  return true;
}
/* The frame that x64/call.c lays out, with the link where the return address is
   there, so that every offset is the same. It is entered a page at a time with
   a store to each, and what is left without one is less than a page. */
enum { REST = PAGE - 16 };
_Static_assert(FRAME_WORDS < (1 << 24) / 8 - 2, "two instructions add a frame");
static void enter(Out *b, const Work *w) {
  const uint32_t whole = 8 * (w->frame + 1), first = first_step(w, whole);
  uint32_t rest = whole - first;
  /* The lowest word has nothing if their number is odd, and that word counts
     for the distance to the next one that is written. */
  uint32_t gap = first - 8 * (w->saved + 1);
  step(b, true, STACK_POINTER, STACK_POINTER, first);
  saved(b, w, first, true);
  while (rest && gap + rest > REST) {
    const uint32_t by = gap ? REST : PAGE;
    step(b, true, STACK_POINTER, STACK_POINTER, by);
    word(b, 0xf9000000 | STACK_POINTER << 5 | ZERO);
    rest -= by;
    gap = 0;
  }
  if (rest)
    step(b, true, STACK_POINTER, STACK_POINTER, rest);
}
static void leave(Out *b, const Work *w) {
  const uint32_t whole = 8 * (w->frame + 1), first = first_step(w, whole);
  if (whole > first)
    step(b, false, STACK_POINTER, STACK_POINTER, whole - first);
  saved(b, w, first, false);
  step(b, false, STACK_POINTER, STACK_POINTER, first);
}
static void address(Out *b, unsigned d, const Operand *o) {
  if (o->kind == MEMORY && o->memory.scale) {
    const Address a = reach(b, o, 0);
    unsigned k = 0;
    while (o->memory.scale >> k > 1)
      k++;
    word(b, 0x8b000000 | (uint32_t)a.index << 16 | k << 10 | a.base << 5 | d);
    return;
  }
  const bool memory = o->kind == MEMORY;
  const unsigned base = memory ? hardware[o->memory.base] : STACK_POINTER;
  const int64_t distance = memory ? o->memory.distance : (int64_t)o->offset;
  if (distance > -(1 << 24) && distance < 1 << 24)
    step(b, distance < 0, d, base,
         (uint32_t)(distance < 0 ? -distance : distance));
  else {
    constant(b, ADDRESS, (uint64_t)distance);
    three(b, 0x8b000000, d, base, ADDRESS);
  }
}
static void move(Out *b, const Machine *m) {
  if (m->to.kind != REGISTER)
    access(b, &m->to, 8, true, false, in(b, &m->from, VALUE));
  else if (m->from.kind == REGISTER)
    three(b, 0xaa0003e0, hardware[m->to.reg], 0, hardware[m->from.reg]);
  else if (m->from.kind == NUMBER)
    constant(b, hardware[m->to.reg], m->from.value);
  else
    access(b, &m->from, 8, false, false, hardware[m->to.reg]);
}
/* A condition as ARM64 counts them. A sum that is carried sets the bit that a
   difference clears when it borrows. */
static unsigned condition(const Out *b, unsigned cc) {
  static const unsigned char here[] = {
      [CC_O] = 6,   7,           [CC_B] = 3, [CC_AE] = 2, [CC_E] = 0,
      [CC_NE] = 1,  [CC_BE] = 9, [CC_A] = 8, [CC_L] = 11, [CC_GE] = 10,
      [CC_LE] = 13, [CC_G] = 12};
  if (b->by == BY_PRODUCT)
    return cc & 1 ? 0 : 1;
  if (b->by == BY_ADD && (cc == CC_B || cc == CC_AE))
    return cc == CC_B ? 2 : 3;
  return here[cc];
}
/* One operation, which works on `n` where it has the register of its result to
   work on. */
static void encode(Out *b, const Selection *s, uint32_t k, unsigned n,
                   bool framed) {
  const Machine *m = &s->code[k];
  const unsigned d = m->to.kind == REGISTER ? hardware[m->to.reg] : 0;
  switch ((MachineOp)m->op) {
  case M_MOV:
    move(b, m);
    return;
  case M_ADD:
  case M_OR:
  case M_AND:
  case M_SUB:
  case M_XOR:
    operation(b, m, n, read_later(s, k));
    return;
  case M_CMP:
    compare(b, in(b, &m->to, ADDRESS), &m->from);
    return;
  case M_TEST:
    compare(b, d, &(Operand){NUMBER, {.value = 0}});
    return;
  case M_IMUL:
    product(b, d, n, in(b, &m->from, VALUE), read_later(s, k));
    return;
  case M_IMUL3: {
    const unsigned a = in(b, &m->from, VALUE);
    const unsigned spare = a == VALUE ? d : VALUE;
    constant(b, spare, m->value);
    product(b, d, a, spare, read_later(s, k));
    return;
  }
  case M_MUL: {
    const unsigned by = in(b, &m->to, VALUE), low = hardware[RAX],
                   high = hardware[RDX];
    three(b, 0x9bc07c00, high, low, by); /* umulh */
    if (m->bytes != 1)
      three(b, 0x9b007c00, low, low, by);
    if (read_later(s, k)) {
      word(b, 0xf100001f | high << 5);
      b->by = BY_PRODUCT;
    }
    return;
  }
  case M_SHORTEST:
  case M_IDIV:
    divide(b, m);
    return;
  case M_NEG:
    b->by = BY_SUB;
    three(b, read_later(s, k) ? 0xeb0003e0 : 0xcb0003e0, d, 0, n);
    return;
  case M_NOT:
    three(b, 0xaa2003e0, d, 0, n);
    return;
  case M_CQO: /* a division here takes no upper half */
    return;
  case M_SHL:
  case M_SHR:
  case M_SAR:
    shift(b, m, n);
    return;
  case M_SET:
    word(b, 0x9a9f07e0 | (condition(b, m->cc) ^ 1) << 12 | d);
    return;
  case M_EXTEND:
    /* M_SET has made all of its register. */
    if (!k || s->code[k - 1].op != M_SET || m->from.kind != REGISTER ||
        m->from.reg != m->to.reg || s->code[k - 1].to.reg != m->to.reg)
      extend(b, m);
    return;
  case M_LEA:
    address(b, d, &m->from);
    return;
  case M_STORE:
    access(b, &m->to, m->bytes, true, false, in(b, &m->from, VALUE));
    return;
  case M_FILL:
  case M_COPY:
    words(b, m->op == M_COPY);
    return;
  case M_PUT:
    for (unsigned j = 0; j < ARM64_BULK; j++)
      word(b, arm64_bulk[j]);
    return;
  case M_FIND:
    for (unsigned j = 0; j < ARM64_FIND; j++)
      word(b, arm64_find[j]);
    return;
  case M_COUNT:
    for (unsigned j = 0; j < ARM64_COUNT; j++)
      word(b, arm64_count[j]);
    return;
  case M_EQ:
    for (unsigned j = 0; j < ARM64_EQ; j++)
      word(b, arm64_eq[j]);
    return;
  case M_PREFIX:
    for (unsigned j = 0; j < ARM64_PREFIX; j++)
      word(b, arm64_prefix[j]);
    return;
  case M_CALL:
    word(b, ARM64_CALL);
    /* A function that is linked gives its result where C has it. */
    if (is_external_netx(LINK_EXTERNAL(0) - m->label))
      word(b, 0xaa0003e8); /* mov x8, x0 */
    return;
  case M_ENTER:
    if (framed)
      enter(b, s->w);
    return;
  case M_LEAVE:
    if (framed)
      leave(b, s->w);
    word(b, 0xd65f03c0);
    return;
  case M_STOP:
    word(b, 0xd4200020);
    return;
  case M_RET:
  case M_PUSH:
  case M_POP:
  case M_JUMP:
  case M_LABEL:
    return;
  }
}
/* Whether the next operation can read what a move only brings into its place,
   from where it is. */
static bool joined(const Selection *s, uint32_t k) {
  const Machine *m = &s->code[k], *next = m + 1;
  if (m->op != M_MOV || k + 1 == s->n || m->to.kind != REGISTER ||
      m->from.kind != REGISTER || next->to.kind != REGISTER ||
      next->to.reg != m->to.reg)
    return false;
  switch ((MachineOp)next->op) {
  case M_ADD:
  case M_OR:
  case M_AND:
  case M_SUB:
  case M_XOR:
  case M_IMUL:
  case M_SHL:
  case M_SHR:
  case M_SAR:
    return next->from.kind != REGISTER || next->from.reg != m->to.reg;
  case M_NEG:
  case M_NOT:
    return true;
  default:
    return false;
  }
}
/* A conditional jump reaches 2^20 bytes in both directions. One further on is
   the opposite one past a jump that has no condition. */
static bool near(int64_t distance) {
  return distance >= -(1 << 20) && distance < 1 << 20;
}
static uint32_t settle(const Selection *s) {
  uint32_t at = 0;
  for (uint32_t k = 0; k < s->n; k++)
    if (s->code[k].op == M_LABEL)
      s->label[s->code[k].label] = at;
    else
      at += s->length[k];
  return at;
}
bool arm64_encode(const Selection *s, Work *w, Code *c) {
  enum { INSTRUCTION = 4 };
  Out b = {.at = s->draft};
  const bool framed = !bare(s);
  uint32_t calls = 0;
  unsigned from = 0;
  bool moved = false;
  for (uint32_t k = 0; k < s->n; k++) {
    const Machine *m = &s->code[k];
    const uint32_t before = b.n;
    const bool skipped = joined(s, k);
    if (skipped)
      from = hardware[m->from.reg];
    else if (m->op == M_JUMP) {
      /* The condition while it is known, and the distance later. */
      const bool always = m->cc == ALWAYS;
      word(&b, always ? 0x14000000 : 0x54000000 | condition(&b, m->cc));
    } else
      encode(&b, s, k,
             moved                    ? from
             : m->to.kind == REGISTER ? hardware[m->to.reg]
                                      : 0,
             framed);
    moved = skipped;
    s->length[k] = b.n - before;
    calls += m->op == M_CALL;
  }
  /* A longer jump can only push others apart, so none ever shrinks, and each
     round but the last makes one longer. */
  uint32_t size = settle(s);
  for (bool grown = size >= 1 << 20; grown;) {
    uint32_t at = 0;
    grown = false;
    for (uint32_t k = 0; k < s->n; k++) {
      const Machine *m = &s->code[k];
      if (m->op == M_LABEL)
        continue;
      if (m->op == M_JUMP && m->cc != ALWAYS && s->length[k] == INSTRUCTION &&
          !near((int64_t)s->label[m->label] - at)) {
        s->length[k] = 2 * INSTRUCTION;
        grown = true;
      }
      at += s->length[k];
    }
    size = settle(s);
  }
  if (!code_reserve(c, size, calls))
    return false;
  const unsigned char *draft = s->draft;
  Out o = {.at = c->text + c->size};
  for (uint32_t k = 0; k < s->n; k++) {
    const Machine *m = &s->code[k];
    const uint32_t length = s->length[k];
    if (m->op != M_JUMP) {
      if (m->op == M_CALL)
        c->links[c->nlinks++] = (Link){c->size + o.n, m->label};
      if (length)
        memcpy(o.at + o.n, draft, length);
      o.n += length;
      draft += length;
      continue;
    }
    uint32_t distance = (s->label[m->label] - o.n) / INSTRUCTION;
    const uint32_t cc = draft[0] & 0xf;
    draft += INSTRUCTION;
    if (m->cc != ALWAYS && length == INSTRUCTION) {
      word(&o, 0x54000000 | (distance & 0x7ffff) << 5 | cc);
      continue;
    }
    if (m->cc != ALWAYS) {
      word(&o, 0x54000000 | 2 << 5 | (cc ^ 1));
      distance--;
    }
    word(&o, 0x14000000 | (distance & 0x3ffffff));
  }
  c->size += size;
  for (uint32_t k = 0; k < w->blocks; k++)
    w->offset[k] = s->label[w->turn[k]];
  w->offset[w->blocks] = s->label[w->blocks + s->trap_room];
  return true;
}
