#include "emulate.h"
#include <string.h>
enum { LONGEST = 15 };
/* One instruction taken apart. */
typedef struct {
  unsigned op;     /* 0x100 + the second byte for those behind 0f */
  unsigned opcode; /* where that byte is */
  unsigned rex;    /* 0 without one */
  bool wide16, repeat;
  bool modrm, memory; /* whether it has an operand like that, and in memory */
  unsigned reg, rm;   /* registers, or an extension of the opcode in `reg` */
  int base, index;    /* below 0 for none, SP + 16 for rip */
  unsigned scale;
  int64_t offset;
  uint64_t value; /* the constant, with its sign */
  Form form;
} Instruction;
typedef struct {
  const unsigned char *at;
  size_t left;
  unsigned n;
  bool short_of;
} Bytes;
static unsigned take(Bytes *b) {
  if (b->n == LONGEST || b->n == b->left) {
    b->short_of = true;
    return 0;
  }
  return b->at[b->n++];
}
static uint64_t number(Bytes *b, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)take(b) << 8 * k;
  if (bytes < 8 && v >> (8 * bytes - 1))
    v |= UINT64_MAX << 8 * bytes;
  return v;
}
/* How many bytes of constant an opcode has, -1 if it is not known here. */
static int constant_bytes(unsigned op, unsigned extension, unsigned word,
                          bool long_word) {
  int z = word == 2 ? 2 : 4;
  if (op < 0x40) {
    static const signed char of[8] = {0, 0, 0, 0, 1, 0, -1, -1};
    return (op & 7) == 5 ? z : of[op & 7];
  }
  if ((op >= 0x50 && op < 0x60) || op == 0x63 || (op >= 0x84 && op <= 0x8b) ||
      op == 0x8d || (op >= 0x90 && op <= 0x99) || op == 0xa4 || op == 0xaa ||
      op == 0xab ||
      op == 0xc3 || (op >= 0xd0 && op <= 0xd3))
    return 0;
  if ((op >= 0x70 && op < 0x80) || op == 0x80 || op == 0x83 || op == 0xa8 ||
      (op >= 0xb0 && op < 0xb8) || op == 0xc0 || op == 0xc1 || op == 0xc6 ||
      op == 0xeb || op == 0x6a || op == 0x6b)
    return op == 0xc6 && extension ? -1 : 1;
  if (op == 0x81 || op == 0xa9 || op == 0x68 || op == 0x69)
    return z;
  if (op == 0xc7)
    return extension ? -1 : z;
  if (op >= 0xb8 && op < 0xc0)
    return long_word ? 8 : z;
  if (op == 0xe8 || op == 0xe9 || (op >= 0x180 && op < 0x190))
    return 4;
  if (op == 0xf6 || op == 0xf7)
    return extension > 1 ? 0 : op == 0xf6 ? 1 : z;
  if (op == 0xfe || op == 0xff)
    return extension < 2 || (op == 0xff && extension == 6) ? 0 : -1;
  if (op == 0x105 || op == 0x10b || op == 0x110 || op == 0x111 || op == 0x11f ||
      (op >= 0x140 && op < 0x150) || (op >= 0x1c8 && op < 0x1d0) ||
      (op >= 0x190 && op < 0x1a0) || op == 0x1af || op == 0x1b6 ||
      op == 0x1b7 || op == 0x1bd || op == 0x1be || op == 0x1bf)
    return 0;
  return -1;
}
static bool has_operand(unsigned op) {
  if (op < 0x40)
    return (op & 7) < 4;
  return op == 0x63 || op == 0x69 || op == 0x6b || (op >= 0x80 && op < 0x90) ||
         op == 0xc0 || op == 0xc1 || op == 0xc6 || op == 0xc7 ||
         (op >= 0xd0 && op <= 0xd3) || op == 0xf6 || op == 0xf7 || op == 0xfe ||
         op == 0xff || op == 0x110 || op == 0x111 ||
         (op >= 0x11f && op < 0x150) || (op >= 0x190 && op < 0x1c8);
}
static void operand(Instruction *i, Bytes *b) {
  unsigned byte = take(b), mode = byte >> 6, low = byte & 7;
  i->modrm = true;
  i->reg = (byte >> 3 & 7) | (i->rex & 4) << 1;
  i->rm = low | (i->rex & 1) << 3;
  if (mode == 3)
    return;
  i->memory = true;
  i->base = (int)i->rm;
  if (low == 4) {
    unsigned sib = take(b);
    unsigned index = (sib >> 3 & 7) | (i->rex & 2) << 2;
    i->index = index == SP ? -1 : (int)index;
    i->scale = sib >> 6;
    i->base = (int)((sib & 7) | (i->rex & 1) << 3);
    if (!mode && (sib & 7) == 5)
      i->base = -1;
  } else if (!mode && low == 5)
    i->base = SP + 16;
  unsigned bytes = mode == 1                          ? 1
                   : mode == 2                        ? 4
                   : i->base < 0 || i->base > SP + 15 ? 4
                                                      : 0;
  i->form.displacement = b->n;
  i->form.displacements = bytes;
  if (bytes)
    i->offset = (int64_t)number(b, bytes);
}
static bool take_apart(Instruction *i, const unsigned char *code, size_t left) {
  Bytes b = {code, left, 0, false};
  *i = (Instruction){.base = -1, .index = -1};
  unsigned byte = take(&b);
  for (;; byte = take(&b)) {
    if (byte == 0x66)
      i->wide16 = true;
    else if (byte == 0xf3)
      i->repeat = true;
    else if (byte != 0x2e && byte != 0x36 && byte != 0x3e && byte != 0x26)
      break;
    if (b.short_of)
      return false;
  }
  if (byte >= 0x40 && byte < 0x50) {
    i->rex = byte;
    byte = take(&b);
  }
  if (byte == 0x0f)
    byte = 0x100 | take(&b);
  i->op = byte;
  i->opcode = i->form.opcode = b.n - 1;
  i->form.conditional =
      (byte >= 0x70 && byte < 0x80) || (byte >= 0x180 && byte < 0x190);
  if (byte >= 0x40 && byte < 0x50) /* a second REX */
    return false;
  if (has_operand(byte))
    operand(i, &b);
  bool long_word = i->rex & 8;
  int bytes = constant_bytes(byte, i->reg & 7, i->wide16 && !long_word ? 2 : 4,
                             long_word);
  if (bytes < 0)
    return false;
  if (bytes) {
    i->form.immediate = b.n;
    i->form.immediates = (unsigned)bytes;
    i->value = number(&b, (unsigned)bytes);
  }
  i->form.length = b.n;
  return !b.short_of;
}
Form form_at(const unsigned char *code, size_t size, size_t at) {
  Instruction i;
  if (at >= size || !take_apart(&i, code + at, size - at))
    return (Form){0};
  return i.form;
}

/* What says nothing is 0. */
static void plain_form(Instruction *i) {
  unsigned op = i->op;
  bool jump = i->form.conditional || op == 0xe8 || op == 0xe9 || op == 0xeb,
       stack =
           op == 0xc3 || (op >= 0x50 && op < 0x60) || op == 0x68 || op == 0x6a,
       bare = jump || op == 0xc3 || op == 0x105 || op == 0x10b,
       number_only = op == 0x80 || op == 0x81 || op == 0x83 ||
                     (op >= 0xc0 && op < 0xc8 && op != 0xc3) ||
                     (op >= 0xd0 && op < 0xd4) || op == 0xf6 || op == 0xf7 ||
                     op == 0xfe || op == 0xff,
       bytes = op == 0x80 || op == 0xc6 || op == 0xf6 || op == 0xfe ||
               op == 0x88 || op == 0x8a || op == 0xc0 || op == 0xd0 ||
               op == 0xd2 || (op < 0x40 && !(op & 1));
  if (number_only)
    i->reg &= 7;
  if ((op == 0xf6 || op == 0xf7) && i->reg == 1)
    i->reg = 0; /* one test with two numbers */
  if (!i->memory && i->modrm && (op < 0x40 || (op >= 0x88 && op < 0x8c)) &&
      op & 2) {
    unsigned r = i->reg;
    i->reg = i->rm;
    i->rm = r;
    i->op &= ~2u;
  }
  if (i->index < 0)
    i->scale = 0;
  if (i->memory)
    i->rm = 0;
  /* The size of the operand, the register that an opcode names, and whether a
     register of 8 bits is one of the later ones. */
  unsigned wide = stack || bare || bytes ? 0 : i->rex & 8;
  if (wide || stack || bare || bytes)
    i->wide16 = i->wide16 && op >= 0x50 && op < 0x60;
  bool named = (op >= 0x50 && op < 0x60) || (op >= 0x90 && op < 0x98) ||
               (op >= 0x1c8 && op < 0x1d0) || (op >= 0xb0 && op < 0xc0);
  unsigned low = named ? i->rex & 1 : 0;
  i->rex = wide | low | (bytes && i->rex ? 16u : 0u);
  if (op != 0xa4 && op != 0xaa && op != 0xab)
    i->repeat = false;
  if (op == 0xc0 || op == 0xc1) /* the bits of a count that are looked at */
    i->value &= wide ? 63 : 31;
  if (op >= 0xc0 && op < 0xd4 && number_only && i->reg == 6 && op != 0xc6 &&
      op != 0xc7)
    i->reg = 4; /* one shift with two numbers */
}
bool same_instruction(const unsigned char *a, const unsigned char *b,
                      size_t size) {
  Instruction x, y;
  if (!take_apart(&x, a, size) || !take_apart(&y, b, size) ||
      x.form.length != y.form.length)
    return false;
  plain_form(&x);
  plain_form(&y);
  return x.op == y.op && x.rex == y.rex && x.wide16 == y.wide16 &&
         x.repeat == y.repeat && x.modrm == y.modrm && x.memory == y.memory &&
         x.reg == y.reg && x.rm == y.rm && x.base == y.base &&
         x.index == y.index && x.scale == y.scale && x.offset == y.offset &&
         x.value == y.value;
}

/* The operands. Everything goes through `bytes` bytes, 1, 2, 4 or 8. */
static uint64_t mask(unsigned bytes) { return UINT64_MAX >> (64 - 8 * bytes); }
static bool top(uint64_t v, unsigned bytes) { return v >> (8 * bytes - 1) & 1; }
static uint64_t get(const Emulated *m, const Instruction *i, unsigned reg,
                    unsigned bytes) {
  if (bytes == 1 && !i->rex && reg >= 4 && reg < 8)
    return m->reg[reg - 4] >> 8 & 0xff;
  return m->reg[reg] & mask(bytes);
}
static void put(Emulated *m, const Instruction *i, unsigned reg, unsigned bytes,
                uint64_t v) {
  v &= mask(bytes);
  if (bytes == 1 && !i->rex && reg >= 4 && reg < 8)
    m->reg[reg - 4] = (m->reg[reg - 4] & ~UINT64_C(0xff00)) | v << 8;
  else if (bytes < 4)
    m->reg[reg] = (m->reg[reg] & ~mask(bytes)) | v;
  else
    m->reg[reg] = v; /* 32 bits clear the rest */
}
static bool load(Emulated *m, uint64_t at, unsigned bytes, uint64_t *v) {
  *v = 0;
  for (unsigned k = 0; k < bytes; k++) {
    const unsigned char *p = m->reach(m->context, at + k, false);
    if (!p)
      return false;
    *v |= (uint64_t)*p << 8 * k;
  }
  return true;
}
static bool store(Emulated *m, uint64_t at, unsigned bytes, uint64_t v) {
  unsigned char *p[8];
  for (unsigned k = 0; k < bytes; k++)
    if (!(p[k] = m->reach(m->context, at + k, true)))
      return false;
  for (unsigned k = 0; k < bytes; k++)
    *p[k] = (unsigned char)(v >> 8 * k);
  return true;
}
static uint64_t address(const Emulated *m, const Instruction *i) {
  uint64_t at = (uint64_t)i->offset;
  if (i->base > SP + 15)
    at += m->rip;
  else if (i->base >= 0)
    at += m->reg[i->base];
  if (i->index >= 0)
    at += m->reg[i->index] << i->scale;
  return at;
}
static bool read_operand(Emulated *m, const Instruction *i, unsigned bytes,
                         uint64_t *v) {
  if (i->memory)
    return load(m, address(m, i), bytes, v);
  *v = get(m, i, i->rm, bytes);
  return true;
}
static bool write_operand(Emulated *m, const Instruction *i, unsigned bytes,
                          uint64_t v) {
  if (i->memory)
    return store(m, address(m, i), bytes, v);
  put(m, i, i->rm, bytes, v);
  return true;
}
static void set_flags(Emulated *m, unsigned which, unsigned values) {
  m->flags = (m->flags & ~which) | (values & which);
  m->valid |= which;
}
static unsigned of_result(uint64_t v, unsigned bytes) {
  return (v ? 0u : FLAG_Z) | (top(v, bytes) ? FLAG_S : 0u);
}
/* The eight operations of 00 to 3f and of 80 to 83. */
static uint64_t calculate(Emulated *m, unsigned kind, uint64_t a, uint64_t b,
                          unsigned bytes, bool *bad) {
  uint64_t r, carry = 0;
  unsigned flags;
  if (kind == 2 || kind == 3) {
    *bad |= !(m->valid & FLAG_C);
    carry = m->flags & FLAG_C;
  }
  switch (kind) {
  case 0:
  case 2:
    r = (a + b + carry) & mask(bytes);
    flags = r < a || (carry && r == a) ? FLAG_C : 0u;
    flags |= top((a ^ r) & (b ^ r), bytes) ? FLAG_O : 0u;
    break;
  case 1:
    r = a | b;
    flags = 0;
    break;
  case 4:
    r = a & b;
    flags = 0;
    break;
  case 6:
    r = a ^ b;
    flags = 0;
    break;
  default: /* 3, 5 and 7 */
    r = (a - b - carry) & mask(bytes);
    flags = a < b || (carry && a == b) ? FLAG_C : 0u;
    flags |= top((a ^ b) & (a ^ r), bytes) ? FLAG_O : 0u;
  }
  set_flags(m, FLAG_ALL, flags | of_result(r, bytes));
  return r;
}
static bool holds(const Emulated *m, unsigned cc, bool *bad) {
  static const unsigned needs[8] = {
      FLAG_O, FLAG_C, FLAG_Z,          FLAG_C | FLAG_Z,
      FLAG_S, 0,      FLAG_S | FLAG_O, FLAG_S | FLAG_O | FLAG_Z};
  unsigned kind = cc >> 1 & 7, f = m->flags;
  if (kind == 5 || (m->valid & needs[kind]) != needs[kind]) {
    *bad = true; /* parity is not kept */
    return false;
  }
  bool less = !(f & FLAG_S) != !(f & FLAG_O);
  bool is = kind < 6 ? (f & needs[kind]) != 0
                     : less || (kind == 7 && (f & FLAG_Z) != 0);
  return is != (cc & 1);
}
/* Rotations are not known. */
static Ran shift(Emulated *m, const Instruction *i, unsigned bytes,
                 uint64_t by) {
  unsigned kind = i->reg & 7;
  uint64_t a, r;
  by &= bytes == 8 ? 63 : 31;
  if (kind < 4)
    return UNKNOWN;
  if (!read_operand(m, i, bytes, &a))
    return BAD_MEMORY;
  unsigned bits = 8 * bytes;
  if (!by)
    return write_operand(m, i, bytes, a) ? RAN : BAD_MEMORY;
  if (kind == 4 || kind == 6)
    r = by < bits ? a << by & mask(bytes) : 0;
  else if (kind == 5 || !top(a, bytes))
    r = by < bits ? a >> by : 0;
  else
    r = by < bits ? (a >> by | ~(mask(bytes) >> by)) & mask(bytes)
                  : mask(bytes);
  set_flags(m, FLAG_Z | FLAG_S, of_result(r, bytes));
  m->valid &= ~(unsigned)(FLAG_C | FLAG_O); /* no one asks for these */
  return write_operand(m, i, bytes, r) ? RAN : BAD_MEMORY;
}
static bool push(Emulated *m, uint64_t v) {
  m->reg[SP] -= 8;
  return store(m, m->reg[SP], 8, v);
}
static bool pop(Emulated *m, uint64_t *v) {
  if (!load(m, m->reg[SP], 8, v))
    return false;
  m->reg[SP] += 8;
  return true;
}
/* f6 and f7. */
static Ran unary(Emulated *m, const Instruction *i, unsigned bytes) {
  uint64_t a;
  bool bad = false;
  if (!read_operand(m, i, bytes, &a))
    return BAD_MEMORY;
  switch (i->reg & 7) {
  case 0:
  case 1:
    calculate(m, 4, a, i->value & mask(bytes), bytes, &bad);
    return RAN;
  case 2:
    return write_operand(m, i, bytes, ~a) ? RAN : BAD_MEMORY;
  case 3:
    a = calculate(m, 5, 0, a, bytes, &bad);
    return write_operand(m, i, bytes, a) ? RAN : BAD_MEMORY;
  case 4: { /* no more than 32 bits by 32, or both halves by hand */
    if (bytes < 4)
      return UNKNOWN;
    uint64_t x = m->reg[AX] & mask(bytes), low = x * a, high;
    if (bytes == 4)
      high = low >> 32;
    else {
      uint64_t p = (x >> 32) * (a & UINT32_MAX),
               q = (x & UINT32_MAX) * (a >> 32),
               r = (x & UINT32_MAX) * (a & UINT32_MAX);
      uint64_t middle = (r >> 32) + (p & UINT32_MAX) + (q & UINT32_MAX);
      high = (x >> 32) * (a >> 32) + (p >> 32) + (q >> 32) + (middle >> 32);
    }
    m->reg[AX] = low & mask(bytes);
    m->reg[DX] = high;
    m->valid &= ~(unsigned)FLAG_ALL;
    set_flags(m, FLAG_C | FLAG_O, high ? FLAG_C | FLAG_O : 0);
    return RAN;
  }
  case 6: {
    if (bytes < 4)
      return UNKNOWN;
    uint64_t rest = m->reg[DX] & mask(bytes), x = m->reg[AX] & mask(bytes),
             q = 0;
    if (rest >= a) /* a divisor of 0 as well */
      return BAD_DIVIDE;
    for (unsigned k = 8 * bytes; k-- > 0;) {
      bool over = top(rest, bytes);
      rest = (rest << 1 | (x >> k & 1)) & mask(bytes);
      q <<= 1;
      if (over || rest >= a) {
        rest = (rest - a) & mask(bytes);
        q |= 1;
      }
    }
    m->reg[AX] = q;
    m->reg[DX] = rest;
    m->valid &= ~(unsigned)FLAG_ALL;
    return RAN;
  }
  default:
    return UNKNOWN; /* with a sign */
  }
}
static Ran fill(Emulated *m, const Instruction *i, unsigned bytes) {
  uint64_t n = i->repeat ? m->reg[CX] : 1;
  for (; n; n--) {
    if (!store(m, m->reg[DI], bytes, m->reg[AX] & mask(bytes)))
      return BAD_MEMORY;
    m->reg[DI] += bytes;
    if (i->repeat)
      m->reg[CX]--;
  }
  return RAN;
}
/* movsb. */
static Ran carry_bytes(Emulated *m, const Instruction *i) {
  uint64_t n = i->repeat ? m->reg[CX] : 1;
  for (; n; n--) {
    const unsigned char *from = m->reach(m->context, m->reg[SI], false);
    if (!from || !store(m, m->reg[DI], 1, *from))
      return BAD_MEMORY;
    m->reg[SI]++, m->reg[DI]++;
    if (i->repeat)
      m->reg[CX]--;
  }
  return RAN;
}
/* movups, either way. */
static Ran sixteen(Emulated *m, const Instruction *i) {
  if (i->wide16 || i->repeat || !m->vector)
    return UNKNOWN;
  unsigned char *v = m->vector[i->reg], *p[16], *other = m->vector[i->rm];
  for (unsigned k = 0; k < 16; k++) {
    p[k] = i->memory ? m->reach(m->context, address(m, i) + k, i->op & 1)
                     : &other[k];
    if (!p[k])
      return BAD_MEMORY;
  }
  for (unsigned k = 0; k < 16; k++)
    if (i->op & 1)
      *p[k] = v[k];
    else
      v[k] = *p[k];
  return RAN;
}
/* What is behind 0f. */
static Ran second(Emulated *m, const Instruction *i, unsigned bytes) {
  bool bad = false;
  uint64_t a;
  switch (i->op & 0xf0) {
  case 0x00:
    return i->op == 0x105 ? STOP_SYSTEM : STOP_TRAP;
  case 0x10: /* 1f does nothing */
    return i->op == 0x11f ? RAN : sixteen(m, i);
  case 0x40:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    if (holds(m, i->op & 15, &bad))
      put(m, i, i->reg, bytes, a);
    else
      put(m, i, i->reg, bytes, get(m, i, i->reg, bytes));
    return bad ? BAD_FLAGS : RAN;
  case 0x80:
    if (holds(m, i->op & 15, &bad))
      m->rip += i->value;
    return bad ? BAD_FLAGS : RAN;
  case 0x90:
    if (!write_operand(m, i, 1, holds(m, i->op & 15, &bad)))
      return BAD_MEMORY;
    return bad ? BAD_FLAGS : RAN;
  case 0xc0: { /* bswap */
    const unsigned r = (i->op & 7) | (i->rex & 1) << 3;
    if (bytes < 4)
      return UNKNOWN;
    a = 0;
    for (unsigned k = 0; k < bytes; k++)
      a = a << 8 | (m->reg[r] >> 8 * k & 0xff);
    m->reg[r] = a;
    return RAN;
  }
  case 0xa0:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    put(m, i, i->reg, bytes, a * get(m, i, i->reg, bytes));
    m->valid &= ~(unsigned)FLAG_ALL;
    return RAN;
  case 0xb0:
    if (i->op == 0x1bd) { /* bsr, which says nothing of 0 */
      if (!read_operand(m, i, bytes, &a))
        return BAD_MEMORY;
      if (!a)
        return UNKNOWN;
      uint64_t highest = 0;
      while (a >>= 1)
        highest++;
      put(m, i, i->reg, bytes, highest);
      m->valid &= ~(unsigned)FLAG_ALL;
      return RAN;
    }
    /* fall through */
  default: { /* b6, b7, be and bf */
    unsigned from = i->op & 1 ? 2 : 1;
    if (!read_operand(m, i, from, &a))
      return BAD_MEMORY;
    if (i->op & 8 && top(a, from))
      a |= ~mask(from);
    put(m, i, i->reg, bytes, a);
    return RAN;
  }
  }
}
static Ran follow(Emulated *m, const Instruction *i) {
  unsigned op = i->op,
           word = i->rex & 8  ? 8
                  : i->wide16 ? 2
                              : 4,
           bytes = op & 1 ? word : 1, low = (op & 7) | (i->rex & 1) << 3;
  uint64_t a, b;
  bool bad = false;
  if (op >= 0x100)
    return second(m, i, word);
  if (op < 0x40) {
    unsigned kind = op >> 3;
    if ((op & 7) > 3) {
      a = calculate(m, kind, get(m, i, AX, bytes), i->value & mask(bytes),
                    bytes, &bad);
      if (kind != 7)
        put(m, i, AX, bytes, a);
      return bad ? BAD_FLAGS : RAN;
    }
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    b = get(m, i, i->reg, bytes);
    a = op & 2 ? calculate(m, kind, b, a, bytes, &bad)
               : calculate(m, kind, a, b, bytes, &bad);
    if (kind != 7 && op & 2)
      put(m, i, i->reg, bytes, a);
    else if (kind != 7 && !write_operand(m, i, bytes, a))
      return BAD_MEMORY;
    return bad ? BAD_FLAGS : RAN;
  }
  if (op >= 0x70 && op < 0x80) {
    if (holds(m, op & 15, &bad))
      m->rip += i->value;
    return bad ? BAD_FLAGS : RAN;
  }
  if (op >= 0xb0 && op < 0xc0) {
    put(m, i, low, op < 0xb8 ? 1 : word, i->value);
    return RAN;
  }
  if (op >= 0x90 && op < 0x98) {
    if (low) { /* with rax */
      a = get(m, i, low, word);
      put(m, i, low, word, m->reg[AX]);
      put(m, i, AX, word, a);
    }
    return RAN;
  }
  if (op >= 0x50 && op < 0x60) {
    if (i->wide16)
      return UNKNOWN;
    if (op < 0x58)
      return push(m, m->reg[low]) ? RAN : BAD_MEMORY;
    if (!pop(m, &a))
      return BAD_MEMORY;
    m->reg[low] = a;
    return RAN;
  }
  switch (op) {
  case 0x63:
    if (!read_operand(m, i, 4, &a))
      return BAD_MEMORY;
    put(m, i, i->reg, word, top(a, 4) ? a | ~mask(4) : a);
    return RAN;
  case 0x68:
  case 0x6a:
    return push(m, i->value) ? RAN : BAD_MEMORY;
  case 0x69:
  case 0x6b:
    if (!read_operand(m, i, word, &a))
      return BAD_MEMORY;
    put(m, i, i->reg, word, a * i->value);
    m->valid &= ~(unsigned)FLAG_ALL;
    return RAN;
  case 0x80:
  case 0x81:
  case 0x83:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    a = calculate(m, i->reg & 7, a, i->value & mask(bytes), bytes, &bad);
    if ((i->reg & 7) != 7 && !write_operand(m, i, bytes, a))
      return BAD_MEMORY;
    return bad ? BAD_FLAGS : RAN;
  case 0x84:
  case 0x85:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    calculate(m, 4, a, get(m, i, i->reg, bytes), bytes, &bad);
    return RAN;
  case 0x86:
  case 0x87:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    b = get(m, i, i->reg, bytes);
    if (!write_operand(m, i, bytes, b))
      return BAD_MEMORY;
    put(m, i, i->reg, bytes, a);
    return RAN;
  case 0x88:
  case 0x89:
    return write_operand(m, i, bytes, get(m, i, i->reg, bytes)) ? RAN
                                                                : BAD_MEMORY;
  case 0x8a:
  case 0x8b:
    if (!read_operand(m, i, bytes, &a))
      return BAD_MEMORY;
    put(m, i, i->reg, bytes, a);
    return RAN;
  case 0x8d:
    if (!i->memory)
      return UNKNOWN;
    put(m, i, i->reg, word, address(m, i));
    return RAN;
  case 0x98:
    a = get(m, i, AX, word / 2);
    put(m, i, AX, word, top(a, word / 2) ? a | ~mask(word / 2) : a);
    return RAN;
  case 0x99:
    put(m, i, DX, word, top(get(m, i, AX, word), word) ? UINT64_MAX : 0);
    return RAN;
  case 0xa8:
  case 0xa9:
    calculate(m, 4, get(m, i, AX, bytes), i->value & mask(bytes), bytes, &bad);
    return RAN;
  case 0xa4:
    return i->wide16 ? UNKNOWN : carry_bytes(m, i);
  case 0xaa:
  case 0xab:
    return fill(m, i, bytes);
  case 0xc0:
  case 0xc1:
    return shift(m, i, bytes, i->value);
  case 0xd0:
  case 0xd1:
    return shift(m, i, bytes, 1);
  case 0xd2:
  case 0xd3:
    return shift(m, i, bytes, m->reg[CX]);
  case 0xc3:
    if (!pop(m, &a))
      return BAD_MEMORY;
    m->rip = a;
    return RAN;
  case 0xc6:
  case 0xc7:
    return write_operand(m, i, bytes, i->value) ? RAN : BAD_MEMORY;
  case 0xe8:
    if (!push(m, m->rip))
      return BAD_MEMORY;
    m->rip += i->value;
    return RAN;
  case 0xe9:
  case 0xeb:
    m->rip += i->value;
    return RAN;
  case 0xf6:
  case 0xf7:
    return unary(m, i, bytes);
  case 0xfe:
  case 0xff:
    if (!read_operand(m, i, (i->reg & 7) == 6 ? 8 : bytes, &a))
      return BAD_MEMORY;
    if ((i->reg & 7) == 6)
      return push(m, a) ? RAN : BAD_MEMORY;
    unsigned carry = m->flags & FLAG_C, known = m->valid & FLAG_C;
    a = calculate(m, i->reg & 1 ? 5 : 0, a, 1, bytes, &bad);
    m->flags = (m->flags & ~(unsigned)FLAG_C) | carry; /* which it keeps */
    m->valid = (m->valid & ~(unsigned)FLAG_C) | known;
    return write_operand(m, i, bytes, a) ? RAN : BAD_MEMORY;
  default:
    return UNKNOWN;
  }
}
/* The bytes at an offset taken apart before. What take_apart says depends on
   nothing but these bytes and how many there are, so an entry holds as long as
   both are the same, whoever changed the code in between. */
typedef struct {
  unsigned char bytes[LONGEST];
  unsigned count; /* 0 for none */
  bool known;
  Instruction instruction;
} Taken;
Ran emulate(Emulated *m) {
  static Taken cache[2048];
  if (m->rip >= m->size)
    return STOP_CODE;
  const unsigned char *at = m->code + m->rip;
  size_t left = m->size - (size_t)m->rip;
  unsigned count = left < LONGEST ? (unsigned)left : LONGEST;
  Taken *t = &cache[m->rip % (sizeof cache / sizeof *cache)];
  if (t->count != count || memcmp(t->bytes, at, count)) {
    memcpy(t->bytes, at, count);
    t->count = count;
    t->known = take_apart(&t->instruction, at, left);
  }
  if (!t->known)
    return UNKNOWN;
  m->rip += t->instruction.form.length;
  return follow(m, &t->instruction);
}
