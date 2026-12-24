/* EryIR to x86-64, one instruction at a time, with every place already known.
   An operation works in the register that is to hold its result, or in rax if
   that is a frame word or still holds an operand. */
#include "backend/native/x64/x64.h"
#include <stdlib.h>
static const unsigned char scratch[] = {RSI, RDI, R8, R9, R10, R11},
                           kept[] = {RBX, RBP, R12, R13, R14, R15},
                           argument[] = {RDI, RSI, RDX, RCX, R8, R9};
const Registers x64_registers = {scratch, kept, argument, 6, 6, 6};
/* The most instructions that one of EryIR becomes, that a block ends with and
   that a function begins with. A call takes three for each argument. */
enum {
  EACH = 24,
  EACH_ARGUMENT = 3,
  AT_END = 24,
  AT_START = 32 + EACH_ARGUMENT * ARGS + 2 * (8 * FRAME_WORDS / 4096 + 1),
  TRAPS_EACH = 2,
  EACH_TRAP = 4
};
Selection *selection_open(const IR *p) {
  size_t code = 0, traps = 0, labels = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    size_t n = f->end - f->first, blocks = f->block_end - f->block,
           m = AT_START + n * (EACH + EACH_TRAP * TRAPS_EACH) +
               blocks * (AT_END + 1);
    for (unsigned j = f->first; j < f->end; j++)
      if (p->ins[j].op == CALL)
        m += EACH_ARGUMENT * ARGS;
    code = m > code ? m : code;
    traps = n > traps ? n : traps;
    labels = blocks > labels ? blocks : labels;
  }
  traps *= TRAPS_EACH;
  labels += traps + 2;
  size_t head = (sizeof(Selection) + 15) & ~(size_t)15;
  unsigned char *at =
      malloc(head + code * sizeof(Machine) + traps * sizeof(struct TrapSite) +
             labels * sizeof(uint32_t));
  if (!at)
    return NULL;
  Selection *s = (Selection *)(void *)at;
  *s = (Selection){.p = p,
                   .code = (Machine *)(void *)(at + head),
                   .room = (uint32_t)code,
                   .trap_room = (uint32_t)traps};
  s->trap = (struct TrapSite *)(void *)(s->code + code);
  s->label = (uint32_t *)(void *)(s->trap + traps);
  return s;
}
void selection_close(Selection *s) { free(s); }

static Operand reg(uint32_t r) { return (Operand){REGISTER, {.reg = r}}; }
static Operand number(uint64_t v) { return (Operand){NUMBER, {.value = v}}; }
static bool same_operand(Operand a, Operand b) {
  return a.kind == b.kind && (a.kind == REGISTER ? a.reg == b.reg
                              : a.kind == STACK  ? a.offset == b.offset
                                                 : a.value == b.value);
}
/* Whether an instruction can carry the constant, which it extends by sign. */
static bool encodes(uint64_t v) {
  return v <= INT32_MAX || v >= UINT64_MAX - INT32_MAX;
}
static void put(Selection *s, Machine m) {
  if (s->n == s->room)
    s->overflow = true;
  else
    s->code[s->n++] = m;
}
static void two(Selection *s, MachineOp op, Operand to, Operand from) {
  put(s, (Machine){.op = (unsigned char)op, .to = to, .from = from});
}
static void one(Selection *s, MachineOp op, Operand to) {
  put(s, (Machine){.op = (unsigned char)op, .to = to});
}
static void jump(Selection *s, unsigned cc, uint32_t label) {
  put(s, (Machine){.op = M_JUMP, .cc = (unsigned char)cc, .label = label});
}
static void extend(Selection *s, Operand to, Operand from, unsigned type) {
  put(s, (Machine){.op = M_EXTEND,
                   .bytes = (unsigned char)type_bytes(type),
                   .sign = is_signed(type),
                   .to = to,
                   .from = from});
}
/* Any move. One that no single instruction makes goes through rax. */
static void move(Selection *s, Operand to, Operand from) {
  if (same_operand(to, from))
    return;
  if (to.kind == STACK &&
      (from.kind == STACK || (from.kind == NUMBER && !encodes(from.value)))) {
    two(s, M_MOV, reg(RAX), from);
    from = reg(RAX);
  }
  two(s, M_MOV, to, from);
}
static Operand at_place(const Selection *s, uint32_t place) {
  if (place < PLACE_FRAME)
    return reg(place - PLACE_REG);
  uint32_t word = place - PLACE_FRAME;
  return (Operand){STACK, {.offset = 8 * (s->w->frame - 1 - word)}};
}
/* Where the value of a register is. */
static Operand value(const Selection *s, unsigned r) {
  uint64_t v;
  if (constant_value(s->p, s->w->layout, &s->p->ins[r], &v))
    return number(v);
  return at_place(s, located(s->w, r - s->w->f->first));
}
/* The same, but in the given register if no instruction could carry it. */
static Operand usable(Selection *s, unsigned r, uint32_t spare) {
  Operand o = value(s, r);
  if (o.kind != NUMBER || encodes(o.value))
    return o;
  two(s, M_MOV, reg(spare), o);
  return reg(spare);
}
/* The same, and never a constant. */
static Operand held(Selection *s, unsigned r, uint32_t spare) {
  Operand o = value(s, r);
  if (o.kind != NUMBER)
    return o;
  two(s, M_MOV, reg(spare), o);
  return reg(spare);
}
/* Where the result of an instruction goes, or rax if nothing reads it. */
static Operand result(const Selection *s, unsigned at) {
  uint32_t place = located(s->w, at - s->w->f->first);
  return place ? at_place(s, place) : reg(RAX);
}
/* The register to compute in, which must not be where `other` still is. */
static Operand workplace(Operand to, Operand other) {
  return to.kind == REGISTER && !same_operand(to, other) ? to : reg(RAX);
}
/* A jump to a trap if the condition holds. */
static void trap(Selection *s, unsigned cc, unsigned code, Span at) {
  const Function *f = s->w->f;
  if (s->traps == s->trap_room) {
    s->overflow = true;
    return;
  }
  uint32_t module = f->module + 1u < module_count(s->p) ? f->module + 1u : 0;
  s->trap[s->traps] =
      (struct TrapSite){{at.start | code << 20, at.end | module << 20}};
  jump(s, cc, s->w->blocks + s->traps++);
}
/* Whether the exact result in `r` lies in a narrow type. rcx is used. */
static void fits(Selection *s, Operand r, unsigned type, unsigned code,
                 Span at) {
  extend(s, reg(RCX), r, type);
  two(s, M_CMP, reg(RCX), r);
  trap(s, CC_NE, code, at);
}
static bool commutes(unsigned op) {
  return op == ADD || op == MUL || op == BAND || op == BOR || op == BXOR ||
         op == WADD || op == WMUL;
}
/* + - * & | ^ in every form. */
static void arithmetic(Selection *s, const Inst *i, unsigned at) {
  unsigned x = i->arg[0], y = i->arg[1], bytes = type_bytes(i->type);
  bool sign = is_signed(i->type),
       checked = i->op == ADD || i->op == SUB || i->op == MUL;
  Operand to = result(s, at);
  if (commutes(i->op) &&
      (value(s, x).kind == NUMBER || same_operand(to, value(s, y)))) {
    unsigned swap = x;
    x = y;
    y = swap;
  }
  if (i->op == MUL && i->type == U64) {
    /* Only the one-operand form tells whether the upper half is used. */
    Operand b = held(s, y, RCX);
    move(s, reg(RAX), value(s, x));
    one(s, M_MUL, b);
    trap(s, CC_O, 401, i->at);
    move(s, to, reg(RAX));
    return;
  }
  Operand b = usable(s, y, RCX), r = workplace(to, b);
  static const unsigned char ops[OPCODES] = {
      [ADD] = M_ADD,  [SUB] = M_SUB,  [MUL] = M_IMUL,
      [WADD] = M_ADD, [WSUB] = M_SUB, [WMUL] = M_IMUL,
      [BAND] = M_AND, [BOR] = M_OR,   [BXOR] = M_XOR};
  if (ops[i->op] == M_IMUL && b.kind == NUMBER) {
    Operand a = held(s, x, RAX);
    put(s, (Machine){.op = M_IMUL3, .to = r, .from = a, .value = b.value});
  } else {
    move(s, r, value(s, x));
    two(s, (MachineOp)ops[i->op], r, b);
  }
  if (checked && bytes < 8)
    fits(s, r, i->type, 401, i->at);
  else if (checked)
    trap(s, sign ? CC_O : CC_B, 401, i->at);
  else if (bytes < 8 && i->op >= WADD && i->op <= WMUL)
    extend(s, r, r, i->type);
  move(s, to, r);
}
/* Whether multiplying by m and dropping 64 + *s bits divides by d. The witness
   finds d again from m and s and proves it. */
static bool reciprocal(uint64_t d, uint64_t *m, unsigned *s) {
  /* The smallest s with 2^s >= d leaves m in 64 bits only if rounding up costs
     no 65th bit. Try the shift below it, for which m has its top bit set. */
  unsigned k = 0;
  while (k < 63 && UINT64_C(2) << k < d)
    k++;
  if (!k)
    return false;
  /* m = 2^(64+k) / d rounded up, by long division. */
  uint64_t rest = 0, q = 0;
  for (unsigned bit = 64 + k + 1; bit-- > 0;) {
    uint64_t top = rest >> 63;
    rest = rest << 1 | (bit == 64 + k);
    q <<= 1;
    if (top || rest >= d) {
      rest -= d;
      q |= 1;
    }
  }
  if (!rest || d - rest > UINT64_C(1) << k)
    return false;
  *m = q + 1;
  *s = k;
  return *m >> 63;
}
/* Unsigned division by a constant that is not 0. */
static bool by_constant(Selection *s, const Inst *i, Operand to, uint64_t d) {
  unsigned x = i->arg[0], k = 0;
  uint64_t m;
  if (d < 2)
    return false;
  if (!(d & (d - 1))) {
    while (d >> k != 1)
      k++;
    Operand r = workplace(to, reg(RAX));
    if (i->op == DIV) {
      move(s, r, value(s, x));
      two(s, M_SHR, r, number(k));
    } else {
      Operand mask = number(d - 1);
      if (!encodes(d - 1)) {
        two(s, M_MOV, reg(RCX), mask);
        mask = reg(RCX);
      }
      move(s, r, value(s, x));
      two(s, M_AND, r, mask);
    }
    move(s, to, r);
    return true;
  }
  if (!reciprocal(d, &m, &k) || (i->op == REM && !encodes(d)))
    return false;
  Operand a = held(s, x, RCX);
  two(s, M_MOV, reg(RAX), number(m));
  one(s, M_MUL, a);
  two(s, M_SHR, reg(RDX), number(k));
  if (i->op == REM) {
    /* x - x / d * d */
    put(s,
        (Machine){.op = M_IMUL3, .to = reg(RDX), .from = reg(RDX), .value = d});
    Operand r = workplace(to, reg(RAX));
    move(s, r, a);
    two(s, M_SUB, r, reg(RDX));
    move(s, to, r);
  } else
    move(s, to, reg(RDX));
  return true;
}
static void compare_zero(Selection *s, Operand o) {
  if (o.kind == REGISTER)
    one(s, M_TEST, o);
  else
    two(s, M_CMP, o, number(0));
}
static void division(Selection *s, const Inst *i, unsigned at) {
  bool sign = is_signed(i->type);
  Operand to = result(s, at), b = value(s, i->arg[1]);
  bool constant = b.kind == NUMBER;
  uint64_t d = constant ? b.value : 0;
  if (!sign && constant && by_constant(s, i, to, d))
    return;
  b = held(s, i->arg[1], RCX);
  if (!constant || !d) {
    compare_zero(s, b);
    trap(s, CC_E, 402, i->at);
  }
  if (sign && (!constant || d == UINT64_MAX)) {
    /* least ^ a | ~b is 0 for the one quotient that does not fit. */
    Operand a = usable(s, i->arg[0], RDX);
    two(s, M_MOV, reg(RAX), number(0 - type_sign(i->type)));
    two(s, M_XOR, reg(RAX), a);
    two(s, M_MOV, reg(RDX), b);
    one(s, M_NOT, reg(RDX));
    two(s, M_OR, reg(RAX), reg(RDX));
    trap(s, CC_E, 401, i->at);
  }
  move(s, reg(RAX), value(s, i->arg[0]));
  if (sign)
    one(s, M_CQO, reg(RDX));
  else
    two(s, M_MOV, reg(RDX), number(0));
  one(s, sign ? M_IDIV : M_DIV, b);
  move(s, to, reg(i->op == DIV ? RAX : RDX));
}
static void shift(Selection *s, const Inst *i, unsigned at) {
  bool sign = is_signed(i->type);
  unsigned bits = 8 * type_bytes(i->type);
  MachineOp back = sign ? M_SAR : M_SHR;
  Operand to = result(s, at), n = value(s, i->arg[1]);
  if (n.kind != NUMBER || n.value >= bits) {
    move(s, reg(RCX), n);
    n = reg(RCX);
    two(s, M_CMP, n, number(bits));
    trap(s, CC_AE, 408, i->at);
  }
  Operand r = workplace(to, reg(RAX));
  move(s, r, value(s, i->arg[0]));
  if (i->op == SHR)
    two(s, back, r, n);
  else if (bits < 64) {
    two(s, M_SHL, r, n);
    fits(s, r, i->type, 401, i->at);
  } else {
    /* Shifting back finds the operand again if no bit was lost. */
    two(s, M_MOV, reg(RDX), r);
    two(s, M_SHL, reg(RDX), n);
    two(s, back, reg(RDX), n);
    two(s, M_CMP, reg(RDX), r);
    trap(s, CC_NE, 401, i->at);
    two(s, M_SHL, r, n);
  }
  move(s, to, r);
}
/* Compares and returns the condition code that holds when the result is 1. */
static unsigned comparison(Selection *s, const Inst *i) {
  static const unsigned char codes[2][6] = {
      {CC_E, CC_NE, CC_B, CC_BE, CC_A, CC_AE},
      {CC_E, CC_NE, CC_L, CC_LE, CC_G, CC_GE}};
  /* The code for the operands the other way round. */
  static const unsigned char turned[6] = {0, 1, 4, 5, 2, 3};
  unsigned x = i->arg[0], y = i->arg[1], k = i->op - EQ;
  if (value(s, x).kind == NUMBER && value(s, y).kind != NUMBER) {
    unsigned swap = x;
    x = y;
    y = swap;
    k = turned[k];
  }
  Operand b = usable(s, y, RCX), a = held(s, x, RAX);
  if (a.kind == STACK && b.kind == STACK) {
    two(s, M_MOV, reg(RAX), a);
    a = reg(RAX);
  }
  if (a.kind == REGISTER && b.kind == NUMBER && !b.value && k < 2)
    one(s, M_TEST, a);
  else if (a.kind == STACK && b.kind == REGISTER) {
    /* Memory is only ever the second operand, or compared with a constant. */
    two(s, M_CMP, b, a);
    k = turned[k];
  } else
    two(s, M_CMP, a, b);
  return codes[is_signed(i->elem)][k];
}
static void conversion(Selection *s, const Inst *i, unsigned at) {
  unsigned from = i->elem, to = i->type;
  bool was = is_signed(from), is = is_signed(to);
  Operand target = result(s, at);
  if ((was && to == U64) || (!was && to == I64 && from == U64)) {
    Operand a = held(s, i->arg[0], RAX);
    two(s, M_CMP, a, number(0));
    trap(s, CC_L, 407, i->at);
  } else if (!was && is && type_bytes(to) <= type_bytes(from)) {
    Operand a = held(s, i->arg[0], RAX);
    two(s, M_CMP, a, number(type_sign(to) - 1));
    trap(s, CC_A, 407, i->at);
  } else if (type_bytes(to) < type_bytes(from) || (was && !is))
    fits(s, held(s, i->arg[0], RAX), to, 407, i->at);
  move(s, target, value(s, i->arg[0]));
}
/* Moves that happen together. Those into the frame come first, while every
   source is still intact, then each whose target nobody waits for. What is left
   is a ring, which rax opens. */
static void together(Selection *s, Operand *to, Operand *from, unsigned n) {
  for (unsigned k = 0; k < n; k++)
    if (to[k].kind == STACK)
      move(s, to[k], from[k]);
  unsigned waiting = 0;
  for (unsigned k = 0; k < n; k++)
    if (to[k].kind == REGISTER && !same_operand(to[k], from[k]))
      waiting |= 1u << k;
  while (waiting) {
    bool moved = false;
    for (unsigned k = 0; k < n; k++) {
      if (!(waiting >> k & 1))
        continue;
      bool blocked = false;
      for (unsigned j = 0; j < n; j++)
        blocked |= j != k && waiting >> j & 1 && same_operand(from[j], to[k]);
      if (blocked)
        continue;
      two(s, M_MOV, to[k], from[k]);
      waiting &= ~(1u << k);
      moved = true;
    }
    if (moved || !waiting)
      continue;
    unsigned k = 0;
    while (!(waiting >> k & 1))
      k++;
    two(s, M_MOV, reg(RAX), to[k]);
    for (unsigned j = 0; j < n; j++)
      if (waiting >> j & 1 && same_operand(from[j], to[k]))
        from[j] = reg(RAX);
  }
}
static void call(Selection *s, const Inst *i, unsigned at) {
  Operand to[ARGS], from[ARGS];
  for (unsigned n = 0; n < i->n; n++) {
    from[n] = value(s, i->arg[n]);
    to[n] =
        n < 6 ? reg(argument[n]) : (Operand){STACK, {.offset = 8 * (n - 6)}};
  }
  together(s, to, from, i->n);
  put(s, (Machine){.op = M_CALL, .label = i->target});
  if (located(s->w, at - s->w->f->first))
    move(s, result(s, at), reg(RAX));
}
static void instruction(Selection *s, unsigned at) {
  const Inst *i = &s->p->ins[at];
  Operand to, r;
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case SIZE_OF:
  case ALIGN_OF:
    return;
  case LOAD:
    if (s->w->role[at - s->w->f->first] == ROLE_PLACE)
      move(s, result(s, at),
           at_place(
               s, located(s->w, s->w->registers + i->target - s->w->f->slot)));
    return;
  case STORE: {
    uint32_t place = located(s->w, s->w->registers + i->target - s->w->f->slot);
    if (place)
      move(s, at_place(s, place), value(s, i->arg[0]));
    return;
  }
  case CALL:
    call(s, i, at);
    return;
  case DIV:
  case REM:
    division(s, i, at);
    return;
  case SHL:
  case SHR:
    shift(s, i, at);
    return;
  case CAST:
    conversion(s, i, at);
    return;
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE: {
    unsigned cc = comparison(s, i);
    to = result(s, at);
    r = workplace(to, reg(RAX));
    put(s, (Machine){.op = M_SET, .cc = (unsigned char)cc, .to = r});
    extend(s, r, r, BOOL);
    move(s, to, r);
    return;
  }
  case NOT:
  case BNOT:
  case NEG:
    to = result(s, at);
    r = workplace(to, reg(RAX));
    move(s, r, value(s, i->arg[0]));
    if (i->op == NOT)
      two(s, M_XOR, r, number(1));
    else
      one(s, i->op == NEG ? M_NEG : M_NOT, r);
    if (i->op == NEG && i->type == I64)
      trap(s, CC_O, 401, i->at);
    else if (i->op == NEG)
      fits(s, r, i->type, 401, i->at);
    else if (i->op == BNOT && !is_signed(i->type) && i->type != U64)
      extend(s, r, r, i->type);
    move(s, to, r);
    return;
  default:
    arithmetic(s, i, at);
  }
}
static void terminator(Selection *s, unsigned b) {
  const Function *f = s->w->f;
  const Block *block = &s->p->blocks[f->block + b];
  uint32_t to = block->to - f->block, other = block->other - f->block;
  if (block->term == RETURN) {
    if (f->returns != UNIT)
      move(s, reg(RAX), value(s, block->value));
    uint32_t bytes = 8 * (s->w->frame - s->w->saved);
    if (bytes)
      two(s, M_ADD, reg(RSP), number(bytes));
    for (unsigned k = s->w->saved; k-- > 0;)
      one(s, M_POP, reg(s->w->pushed[k]));
    one(s, M_RET, reg(RAX));
    return;
  }
  if (block->term == BRANCH && to != other) {
    unsigned cc = CC_NE;
    if (s->w->role[block->value - f->first] == ROLE_FLAGS)
      cc = comparison(s, &s->p->ins[block->value]);
    else {
      Operand v = value(s, block->value);
      if (v.kind == NUMBER) {
        to = v.value ? to : other;
        cc = ALWAYS;
      } else
        compare_zero(s, v);
    }
    if (cc != ALWAYS && to == b + 1) {
      jump(s, cc ^ 1, other);
      return;
    }
    if (cc != ALWAYS) {
      jump(s, cc, to);
      to = other;
    }
  }
  if (to != b + 1)
    jump(s, ALWAYS, to);
}
/* The registers of the caller, then room for the frame, a page at a time with
   a write to each, then the arguments into their places. What is left without a
   write is less than a page by the word that a call puts below it, so that word
   is at most a page below the last one written. */
static void start(Selection *s) {
  enum { PAGE = 4096, REST = PAGE - 8 };
  const Work *w = s->w;
  for (unsigned k = 0; k < w->saved; k++)
    one(s, M_PUSH, reg(w->pushed[k]));
  uint32_t bytes = 8 * (w->frame - w->saved);
  while (bytes > REST) {
    two(s, M_SUB, reg(RSP), number(PAGE));
    two(s, M_MOV, (Operand){STACK, {.offset = 0}}, reg(RAX));
    bytes -= PAGE;
  }
  if (bytes)
    two(s, M_SUB, reg(RSP), number(bytes));
  put(s, (Machine){.op = M_LABEL, .label = 0});
  Operand to[ARGS], from[ARGS];
  unsigned n = 0;
  for (unsigned k = 0; k < w->f->arity; k++) {
    uint32_t place = located(w, k);
    if (!place)
      continue;
    to[n] = at_place(s, place);
    from[n++] = k < 6
                    ? reg(argument[k])
                    : (Operand){STACK, {.offset = 8 * (w->frame + 1 + k - 6)}};
  }
  together(s, to, from, n);
}
bool x64_select(Selection *s, Work *w) {
  s->w = w;
  s->n = s->traps = 0;
  s->overflow = false;
  const Function *f = w->f;
  start(s);
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &s->p->blocks[f->block + b];
    if (b)
      put(s, (Machine){.op = M_LABEL, .label = b});
    for (unsigned at = block->first; at < block->end; at++)
      /* A comparison that the branch alone reads is made there. */
      if (w->role[at - f->first] != ROLE_FLAGS)
        instruction(s, at);
    terminator(s, b);
  }
  put(s, (Machine){.op = M_LABEL, .label = w->blocks + s->trap_room});
  /* Each trap says what it is and goes to the one call at the end. */
  for (uint32_t k = 0; k < s->traps; k++) {
    put(s, (Machine){.op = M_LABEL, .label = w->blocks + k});
    two(s, M_MOV, reg(RDI), number(s->trap[k].what[0]));
    two(s, M_MOV, reg(RSI), number(s->trap[k].what[1]));
    if (k + 1 < s->traps)
      jump(s, ALWAYS, w->blocks + s->trap_room + 1);
  }
  if (s->traps) {
    put(s, (Machine){.op = M_LABEL, .label = w->blocks + s->trap_room + 1});
    put(s, (Machine){.op = M_CALL, .label = LINK_TRAP});
    one(s, M_STOP, reg(RAX));
  }
  return !s->overflow;
}
