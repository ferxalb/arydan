/* EryIR to x86-64, one instruction at a time, with every place already known.
   An operation works in the register that is to hold its result, or in rax if
   that is a frame word or still holds an operand. */
#include "backend/native/reciprocal.h"
#include "backend/native/x64/build.h"
#include <stdlib.h>
static const unsigned char scratch[] = {RSI, RDI, R8, R9, R10, R11},
                           kept[] = {RBX, RBP, R12, R13, R14, R15},
                           argument[] = {RDI, RSI, RDX, RCX, R8, R9};
const Registers x64_registers = {scratch, kept, argument, 6, 6, 6, 3};
const Registers x64_fewer_registers = {scratch, kept, argument, 6, 5, 6, 3};
/* The most instructions that a block ends with and that a function begins with,
   besides what it takes for each value of a result and of the arguments.
   x64_most has those for one instruction of EryIR. */
enum {
  EACH_VALUE = 3,
  AT_END = 24 + 6, /* with the constants of the loops that follow */
  AT_START = 40 + 2 * (8 * FRAME_WORDS / 4096 + 1),
  TRAPS_EACH = 2,
  EACH_TRAP = 4
};
Selection *selection_open(Work *w, bool arm64) {
  const IR *p = w->p;
  Selection start = {.p = p, .w = w, .framed = arm64};
  x64_runs(&start);
  size_t code = 0, traps = 0, labels = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    Words words = words_of(w, f);
    size_t n = f->end - f->first, blocks = f->block_end - f->block,
           m = AT_START + EACH_VALUE * words.arguments +
               n * EACH_TRAP * TRAPS_EACH +
               blocks * (AT_END + 1 + EACH_VALUE * words.results);
    for (unsigned j = f->first; j < f->end; j++)
      m += x64_most(&start, &p->ins[j]);
    code = m > code ? m : code;
    traps = n > traps ? n : traps;
    labels = blocks > labels ? blocks : labels;
  }
  traps *= TRAPS_EACH;
  labels += traps + 2;
  /* Bytes of an operation: one instruction, or as many as arm64 needs. */
  const size_t longest = arm64 ? 64 : 15;
  size_t head = (sizeof(Selection) + 15) & ~(size_t)15;
  unsigned char *at =
      malloc(head + code * sizeof(Machine) + traps * sizeof(struct TrapSite) +
             (labels + code) * sizeof(uint32_t) + code * longest);
  if (!at)
    return NULL;
  Selection *s = (Selection *)(void *)at;
  *s = start;
  s->code = (Machine *)(void *)(at + head);
  s->room = (uint32_t)code;
  s->trap_room = (uint32_t)traps;
  s->trap = (struct TrapSite *)(void *)(s->code + code);
  s->label = (uint32_t *)(void *)(s->trap + traps);
  s->length = s->label + labels;
  s->draft = (unsigned char *)(s->length + code);
  return s;
}
void selection_close(Selection *s) { free(s); }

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
/* r = a * by, where nobody asks the flags. */
static void scaled(Selection *s, Operand r, Operand a, uint64_t by) {
  unsigned k = 0;
  while (k < 63 && by >> k != 1)
    k++;
  if (by != UINT64_C(1) << k) {
    put(s, (Machine){.op = M_IMUL3, .to = r, .from = a, .value = by});
    return;
  }
  move(s, r, a);
  if (k)
    two(s, M_SHL, r, number(k));
}
/* + - * & | ^ in every form. */
static void arithmetic(Selection *s, const Inst *i, unsigned at) {
  unsigned x = i->arg[0], y = i->arg[1], bytes = type_bytes(i->type);
  bool sign = is_signed(i->type),
       checked = (i->op == ADD || i->op == SUB || i->op == MUL) &&
                 !leaves(s->w, at, OMIT_FIRST);
  Operand to = result(s, at);
  if (commutes(i->op) &&
      (value(s, x).kind == NUMBER || same_operand(to, value(s, y)))) {
    unsigned swap = x;
    x = y;
    y = swap;
  }
  Operand by = value(s, y);
  if (i->op == MUL && i->type == U64 && checked && by.kind == NUMBER &&
      value(s, x).kind != NUMBER && limits_product(by.value)) {
    /* The largest factor whose product fits is known, and to compare with it
       takes less than to make the upper half of the product. */
    Operand a = value(s, x), r = to.kind == REGISTER ? to : reg(RAX);
    two(s, M_CMP, in_register(s, UINT64_MAX / by.value, RCX), a);
    trap(s, CC_B, 401, i->at);
    scaled(s, r, a, by.value);
    move(s, to, r);
    return;
  }
  if (i->op == MUL && i->type == U64 && checked) {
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
    if (checked && bytes == 8)
      put(s, (Machine){.op = M_IMUL3, .to = r, .from = a, .value = b.value});
    else
      scaled(s, r, a, b.value);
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
/* Unsigned division by a constant that is not 0. `rest` is where the rest goes
   as well if `both` are wanted, and then `to` is for the quotient. */
static bool by_constant(Selection *s, const Inst *i, Operand to, uint64_t d,
                        bool both, Operand rest) {
  unsigned x = i->arg[0], k = 0;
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
  /* A constant dividend that needs a register would take the one that the
     divisor may need below. */
  Operand a = value(s, x);
  Reciprocal by;
  if (a.kind == NUMBER || !reciprocal(64, d, &by))
    return false;
  Operand m = in_register(s, by.multiplier, RAX);
  if (m.reg != RAX)
    move(s, reg(RAX), a);
  put(s, (Machine){.op = M_MUL, .bytes = 1, .to = m.reg == RAX ? a : m});
  if (by.extra) {
    /* The upper half of a product with 2^64 more is that much more by x, and
       half of the sum always fits: h + (x - h) / 2. */
    move(s, reg(RAX), a);
    two(s, M_SUB, reg(RAX), reg(RDX));
    two(s, M_SHR, reg(RAX), number(1));
    two(s, M_ADD, reg(RDX), reg(RAX));
    by.shift--;
  }
  two(s, M_SHR, reg(RDX), number(by.shift));
  if (both) /* the places may be those of the dividend: rcx has it later */
    two(s, M_MOV, reg(RAX), reg(RDX));
  if (i->op == REM || both) {
    /* x - x / d * d */
    if (encodes(d))
      put(s, (Machine){
                 .op = M_IMUL3, .to = reg(RDX), .from = reg(RDX), .value = d});
    else {
      two(s, M_MOV, reg(RCX), number(d));
      two(s, M_IMUL, reg(RDX), reg(RCX));
    }
    Operand r = both ? reg(RCX) : workplace(to, reg(RAX));
    move(s, r, a);
    two(s, M_SUB, r, reg(RDX));
    if (both)
      move(s, to, reg(RAX));
    move(s, both ? rest : to, r);
  } else
    move(s, to, reg(RDX));
  return true;
}
/* Leaves in the flags whether a register is 0. An operation on bits that has
   just made it has left that already. */
static void test_zero(Selection *s, Operand r) {
  const Machine *m = s->n ? &s->code[s->n - 1] : NULL;
  if (!m || (m->op != M_AND && m->op != M_OR && m->op != M_XOR) ||
      !same_operand(m->to, r))
    one(s, M_TEST, r);
}
static void compare_zero(Selection *s, Operand o) {
  if (o.kind == REGISTER)
    test_zero(s, o);
  else
    two(s, M_CMP, o, number(0));
}
static void division(Selection *s, const Inst *i, unsigned at) {
  bool sign = is_signed(i->type);
  uint32_t partner = s->w->partner[at - s->w->f->first];
  bool both = partner != NOWHERE, first = i->op == DIV;
  /* With a partner, the quotient and the rest. */
  Operand to = result(s, both && !first ? partner : at),
          rest = both ? result(s, first ? partner : at) : to,
          b = value(s, i->arg[1]);
  bool constant = b.kind == NUMBER;
  uint64_t d = constant ? b.value : 0;
  if (!sign && constant && by_constant(s, i, to, d, both, rest))
    return;
  if (sign)
    b = held(s, i->arg[1], RCX);
  else {
    move(s, reg(RCX), b);
    b = reg(RCX);
  }
  if ((!constant || !d) && !leaves(s->w, at, OMIT_FIRST)) {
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
  put(s, (Machine){.op = sign ? M_IDIV : M_SHORTEST,
                   .bytes = both    ? 3
                            : first ? 1
                                    : 2,
                   .to = b}); /* rdx:rax = the rest and the quotient */
  if (first || both)
    move(s, to, reg(RAX));
  if (!first || both)
    move(s, rest, reg(RDX));
}
static void shift(Selection *s, const Inst *i, unsigned at) {
  bool sign = is_signed(i->type);
  unsigned bits = 8 * type_bytes(i->type);
  MachineOp back = sign ? M_SAR : M_SHR;
  Operand to = result(s, at), n = value(s, i->arg[1]);
  if (n.kind != NUMBER || n.value >= bits) {
    move(s, reg(RCX), n);
    n = reg(RCX);
    if (!leaves(s->w, at, OMIT_FIRST)) {
      two(s, M_CMP, n, number(bits));
      trap(s, CC_AE, 408, i->at);
    }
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
    test_zero(s, a);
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
static void instruction(Selection *s, unsigned at) {
  const Inst *i = &s->p->ins[at];
  Operand to, r;
  /* One that repeats a value has no code, but for the check of an INDEX. */
  if (divided_before(s->w, at) ||
      (s->w->role[value_of(s->w, at)] == ROLE_ALIAS && i->op != INDEX) ||
      s->w->role[value_of(s->w, at)] == ROLE_OFFSET)
    return;
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case SIZE_OF:
  case ALIGN_OF:
    return;
  case LOAD:
    if (i->type >= TYPE_FIRST && is_struct(s->p, i->type))
      break;
    if (s->w->role[value_of(s->w, at)] == ROLE_PLACE)
      move(s, result(s, at),
           at_place(s,
                    located(s->w, s->w->slot_base[i->target - s->w->f->slot])));
    return;
  case STORE: {
    if (i->elem >= TYPE_FIRST && is_struct(s->p, i->elem))
      break;
    uint32_t place = located(s->w, s->w->slot_base[i->target - s->w->f->slot]);
    if (place)
      move(s, at_place(s, place), value(s, i->arg[0]));
    return;
  }
  case CALL:
    if (!leaves(s->w, at, OMIT_CALL))
      x64_call(s, i, at);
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
    if (i->type >= TYPE_FIRST)
      x64_to_enum(s, i, at);
    else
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
    break;
  }
  if (!x64_storage(s, i, at))
    arithmetic(s, i, at);
}
/* `next` is the block whose code comes after that of b. */
static void terminator(Selection *s, unsigned b, unsigned next) {
  const Function *f = s->w->f;
  const Block *block = &s->p->blocks[f->block + b];
  uint32_t to = block->to - f->block, other = block->other - f->block;
  if (block->term == RETURN) {
    if (!s->framed && s->w->f->returns != UNIT &&
        parts_of(s->w, s->w->f->returns) == 1 && s->n &&
        s->code[s->n - 1].op == M_MOV &&
        s->code[s->n - 1].to.kind == REGISTER) {
      uint32_t v = value_of(s->w, block->value);
      uint32_t p = located(s->w, v);
      if (s->w->role[v] == ROLE_PLACE && s->w->home[v] == s->block &&
          s->w->uses[v] == 1 && p >= PLACE_REG && p < PLACE_FRAME &&
          same_operand(s->code[s->n - 1].to, at_place(s, p))) {
        if (same_operand(s->code[s->n - 1].from, reg(RAX)))
          s->n--;
        else
          s->code[s->n - 1].to = reg(RAX);
        uint32_t bytes = 8 * (s->w->frame - s->w->saved);
        if (bytes)
          two(s, M_ADD, reg(RSP), number(bytes));
        for (unsigned k = s->w->saved; k-- > 0;)
          one(s, M_POP, reg(s->w->pushed[k]));
        one(s, M_RET, reg(RAX));
        return;
      }
    }
    x64_return(s, block);
    return;
  }
  if (block->term == BRANCH && to != other) {
    unsigned cc = CC_NE;
    if (s->w->role[value_of(s->w, block->value)] == ROLE_FLAGS)
      cc = comparison(s, &s->p->ins[block->value]);
    else {
      Operand v = value(s, block->value);
      if (v.kind == NUMBER) {
        to = v.value ? to : other;
        cc = ALWAYS;
      } else
        compare_zero(s, v);
    }
    if (cc != ALWAYS && to == next) {
      jump(s, cc ^ 1, other);
      return;
    }
    if (cc != ALWAYS) {
      jump(s, cc, to);
      to = other;
    }
  }
  if (to != next)
    jump(s, ALWAYS, to);
}
bool x64_select(Selection *s, Work *w) {
  s->w = w;
  s->n = s->traps = 0;
  s->overflow = false;
  const Function *f = w->f;
  x64_start(s);
  for (unsigned n = 0; n < w->blocks; n++) {
    const unsigned b = s->block = w->turn[n];
    const Block *block = &s->p->blocks[f->block + b];
    if (b)
      put(s, (Machine){.op = M_LABEL, .label = b});
    for (unsigned at = block->first; at < block->end; at++)
      /* A comparison that the branch alone reads is made there. */
      if (w->role[value_of(w, at)] != ROLE_FLAGS)
        instruction(s, at);
    for (uint32_t k = 0; k < w->nsteady; k++)
      if (w->steady[k].before == b)
        two(s, M_MOV, reg(w->steady[k].reg), number(w->steady[k].value));
    terminator(s, b, n + 1 < w->blocks ? w->turn[n + 1] : w->blocks);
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
