/* Bytes to instructions. Nothing here knows the encoder: the two agree because
   both follow the architecture, and tests run what it accepts. */
#include "backend/check/decode.h"
typedef struct {
  const unsigned char *code;
  size_t n, at;
  bool bad;
  unsigned rex; /* 0 without the prefix */
} Bytes;
static unsigned byte(Bytes *b) {
  if (b->at >= b->n) {
    b->bad = true;
    return 0;
  }
  return b->code[b->at++];
}
static uint64_t wide(Bytes *b, unsigned count) {
  uint64_t v = 0;
  for (unsigned k = 0; k < count; k++)
    v |= (uint64_t)byte(b) << (8 * k);
  return v;
}
static uint64_t extended(uint64_t v, unsigned bytes) {
  uint64_t sign = UINT64_C(1) << (8 * bytes - 1);
  return (v ^ sign) - sign;
}
/* A signed number of 32 bits as an int32_t, without converting out of range. */
static int32_t signed32(uint64_t v) {
  uint64_t low = v & UINT32_MAX;
  return low >> 31 ? -(int32_t)(UINT32_MAX - low) - 1 : (int32_t)low;
}
static bool small(uint64_t v) { return v + 128 < 256; }
static Where reg(unsigned r) {
  return (Where){.at = AT_REG, .reg = (unsigned char)r};
}
static Where value(uint64_t v) { return (Where){.at = AT_VALUE, .value = v}; }
/* The prefix must say exactly what the operands need: `need` holds its W bit,
   `rm` the bits of the other operand, and `low` tells that a byte register
   below 8 is named. */
static bool prefixed(const Bytes *b, unsigned need, unsigned field, unsigned rm,
                     bool low) {
  need |= (field >> 3) << 2 | rm;
  if (need || low)
    need |= 0x40;
  return b->rex == need;
}
/* What an operand takes in the prefix. */
static unsigned bits_of(const Where *w) {
  if (w->at != AT_REG && w->at != AT_MEMORY)
    return 0;
  unsigned base = w->reg, index = w->scale ? w->index : 0u;
  return base >> 3 | (w->at == AT_MEMORY ? index >> 3 << 1 : 0u);
}
static bool low_byte(const Where *w) {
  return w->at == AT_REG && w->reg >= 4 && w->reg < 8;
}
/* ModRM and what follows it. The register field is `field`, the other operand
   a register, the stack or memory through a register. Never an absolute address
   or one relative to the instruction, and always in the shortest form. */
static Where operand(Bytes *b, unsigned *field) {
  unsigned m = byte(b), mode = m >> 6, base = m & 7, index = 4, shift = 0;
  *field = (m >> 3 & 7) | (b->rex & 4) << 1;
  if (mode == 3)
    return reg(base | (b->rex & 1) << 3);
  if (base == 4) {
    unsigned s = byte(b);
    shift = s >> 6;
    index = (s >> 3 & 7) | (b->rex & 2) << 2;
    base = s & 7;
    /* The second byte is for an index, or for rsp and r12 without one. */
    if (index == 4 && (shift || base != 4))
      b->bad = true;
  }
  if (!mode && base == 5)
    b->bad = true;
  Where w = {.at = AT_MEMORY, .reg = (unsigned char)(base | (b->rex & 1) << 3)};
  if (index != 4) {
    w.index = (unsigned char)index;
    w.scale = (unsigned char)(1u << shift);
  }
  if (w.reg == 4 && !w.scale)
    w = (Where){.at = AT_STACK};
  if (mode) {
    uint64_t v = extended(wide(b, mode == 1 ? 1 : 4), mode == 1 ? 1 : 4);
    if (mode == 1 ? !v && base != 5 : small(v))
      b->bad = true;
    w.offset = signed32(v);
  }
  return w;
}
/* The other forms of a store: a register or a constant into 1, 2 or 4 bytes. */
static void narrow(Bytes *b, unsigned op, bool half, Decoded *d) {
  unsigned field;
  d->op = D_STORE;
  d->a = operand(b, &field);
  d->bytes = op & 1 ? half ? 2 : 4 : 1;
  if (op >= 0xc6) {
    d->b = value(extended(wide(b, d->bytes), d->bytes));
    b->bad |= field || !prefixed(b, 0, 0, bits_of(&d->a), false);
  } else {
    d->b = reg(field);
    b->bad |= !prefixed(b, 0, field, bits_of(&d->a),
                        d->bytes == 1 && low_byte(&d->b));
  }
  b->bad |= d->a.at == AT_REG;
}
/* 0F xx */
static void second(Bytes *b, Decoded *d) {
  unsigned op = byte(b), field;
  if (op >= 0x80 && op < 0x90) {
    d->op = D_JCC;
    d->cc = op & 15;
    d->distance = signed32(wide(b, 4));
    b->bad |= b->rex != 0;
    return;
  }
  Where rm = operand(b, &field);
  if (op >= 0x90 && op < 0xa0) {
    d->op = D_SETCC;
    d->cc = op & 15;
    d->a = rm;
    b->bad |= rm.at != AT_REG || field & 7 ||
              !prefixed(b, 0, 0, bits_of(&rm), rm.reg >= 4 && rm.reg < 8);
    return;
  }
  d->a = reg(field);
  switch (op) {
  case 0xaf:
    d->op = D_IMUL;
    d->b = d->a;
    d->c = rm;
    b->bad |= !prefixed(b, 8, field, bits_of(&rm), false);
    return;
  case 0xb6:
  case 0xb7:
  case 0xbe:
  case 0xbf:
    d->op = D_EXT;
    d->b = rm;
    d->bytes = op & 1 ? 2 : 1;
    d->sign = op >= 0xbe;
    b->bad |= !prefixed(b, d->sign ? 8 : 0, field, bits_of(&rm),
                        d->bytes == 1 && rm.at == AT_REG && rm.reg >= 4 &&
                            rm.reg < 8);
    return;
  default:
    b->bad = true;
  }
}
static void arithmetic(Decoded *d, unsigned op) {
  static const unsigned char ops[8] = {D_ADD, D_OR,  0,     0,
                                       D_AND, D_SUB, D_XOR, D_CMP};
  d->op = (DecodedOp)ops[op & 7];
}
static void first(Bytes *b, unsigned op, Decoded *d) {
  unsigned field;
  if (op < 0x40 && (op & 7) == 3) {
    d->b = operand(b, &field);
    d->a = reg(field);
    arithmetic(d, op >> 3);
    /* The 32-bit form is known only as the way to clear a register. */
    bool clears = op == 0x33 && d->b.at == AT_REG && d->b.reg == field;
    b->bad |=
        !d->op || !prefixed(b, clears ? 0 : 8, field, bits_of(&d->b), false);
    return;
  }
  if (op >= 0x50 && op < 0x60) {
    d->op = op < 0x58 ? D_PUSH : D_POP;
    d->a = reg((op & 7) | (b->rex & 1) << 3);
    b->bad |= !prefixed(b, 0, 0, d->a.reg >> 3, false);
    return;
  }
  if (op >= 0x70 && op < 0x80) {
    d->op = D_JCC;
    d->cc = op & 15;
    d->distance = signed32(extended(wide(b, 1), 1));
    b->bad |= b->rex != 0;
    return;
  }
  if (op >= 0xb8 && op < 0xc0) {
    bool full = b->rex & 8;
    d->op = D_MOV;
    d->a = reg((op & 7) | (b->rex & 1) << 3);
    uint64_t v = wide(b, full ? 8 : 4);
    d->b = value(v);
    /* The shortest form that yields the constant, and xor for 0. */
    b->bad |= !prefixed(b, full ? 8 : 0, 0, d->a.reg >> 3, false) || !v ||
              (full && (v <= UINT32_MAX || v >= UINT64_MAX - INT32_MAX));
    return;
  }
  switch (op) {
  case 0x0f:
    second(b, d);
    return;
  case 0x63:
    d->op = D_EXT;
    d->b = operand(b, &field);
    d->a = reg(field);
    d->bytes = 4;
    d->sign = true;
    b->bad |= !prefixed(b, 8, field, bits_of(&d->b), false);
    return;
  case 0x69:
  case 0x6b: {
    d->op = D_IMUL;
    d->b = operand(b, &field);
    d->a = reg(field);
    unsigned bytes = op == 0x6b ? 1 : 4;
    d->c = value(extended(wide(b, bytes), bytes));
    b->bad |= !prefixed(b, 8, field, bits_of(&d->b), false) ||
              (bytes == 4 && small(d->c.value));
    return;
  }
  case 0x81:
  case 0x83: {
    d->a = operand(b, &field);
    arithmetic(d, field);
    unsigned bytes = op == 0x83 ? 1 : 4;
    d->b = value(extended(wide(b, bytes), bytes));
    /* Memory is compared with a constant and never changed in place. */
    b->bad |= !d->op || !prefixed(b, 8, field, bits_of(&d->a), false) ||
              field > 7 || (d->a.at == AT_STACK && d->op != D_CMP) ||
              (bytes == 4 && small(d->b.value));
    return;
  }
  case 0x85:
    d->op = D_TEST;
    d->b = operand(b, &field);
    d->a = reg(field);
    b->bad |= d->b.at != AT_REG || d->b.reg != field ||
              !prefixed(b, 8, field, field >> 3, false);
    return;
  case 0x88:
  case 0xc6:
    narrow(b, op, false, d);
    return;
  case 0x8d:
    d->op = D_LEA;
    d->b = operand(b, &field);
    d->a = reg(field);
    b->bad |=
        d->b.at == AT_REG || !prefixed(b, 8, field, bits_of(&d->b), false);
    return;
  case 0x89:
    if (!(b->rex & 8)) {
      narrow(b, op, false, d);
      return;
    }
    d->op = D_MOV;
    d->a = operand(b, &field);
    d->b = reg(field);
    b->bad |=
        d->a.at == AT_REG || !prefixed(b, 8, field, bits_of(&d->a), false);
    return;
  case 0x8b:
    d->b = operand(b, &field);
    d->a = reg(field);
    d->op = b->rex & 8 ? D_MOV : D_EXT;
    d->bytes = 4;
    b->bad |= !prefixed(b, b->rex & 8, field, bits_of(&d->b), false);
    return;
  case 0x99:
    d->op = D_CQO;
    b->bad |= b->rex != 0x48;
    return;
  case 0xc1:
  case 0xd3:
    d->a = operand(b, &field);
    d->op = field == 4 ? D_SHL : field == 5 ? D_SHR : D_SAR;
    d->b = op == 0xc1 ? value(wide(b, 1)) : reg(1);
    b->bad |= d->a.at != AT_REG || (field != 4 && field != 5 && field != 7) ||
              !prefixed(b, 8, field, d->a.reg >> 3, false) ||
              (op == 0xc1 && d->b.value > 63);
    return;
  case 0xc3:
    d->op = D_RET;
    b->bad |= b->rex != 0;
    return;
  case 0xc7:
    if (!(b->rex & 8)) {
      narrow(b, op, false, d);
      return;
    }
    d->op = D_MOV;
    d->a = operand(b, &field);
    d->b = value(extended(wide(b, 4), 4));
    b->bad |= field || !prefixed(b, 8, 0, bits_of(&d->a), false) ||
              (d->a.at == AT_REG && d->b.value <= INT32_MAX);
    return;
  case 0xcc:
    d->op = D_INT3;
    b->bad |= b->rex != 0;
    return;
  case 0xe8:
  case 0xe9:
  case 0xeb:
    d->op = op == 0xe8 ? D_CALL : D_JMP;
    d->distance =
        op == 0xeb ? signed32(extended(wide(b, 1), 1)) : signed32(wide(b, 4));
    b->bad |= b->rex != 0;
    return;
  case 0xf7:
    d->a = operand(b, &field);
    b->bad |= !prefixed(b, 8, field, bits_of(&d->a), false);
    switch (field) {
    case 2:
    case 3:
      d->op = field == 2 ? D_NOT : D_NEG;
      b->bad |= d->a.at != AT_REG;
      return;
    case 4:
      d->op = D_MUL;
      return;
    case 6:
      d->op = D_DIV;
      return;
    case 7:
      d->op = D_IDIV;
      return;
    default:
      b->bad = true;
    }
    return;
  default:
    b->bad = true;
  }
}
/* Only these reach memory through a register. All others work on registers and
   words of the frame. */
static bool reaches_memory(const Decoded *d) {
  return d->op == D_MOV || d->op == D_EXT || d->op == D_STORE || d->op == D_LEA;
}
unsigned decode(const unsigned char *code, size_t n, Decoded *d) {
  Bytes b = {.code = code, .n = n < 15 ? n : 15};
  *d = (Decoded){0};
  unsigned op = byte(&b);
  bool half = op == 0x66;
  if (op == 0xf3) {
    b.bad = byte(&b) != 0x48;
    op = byte(&b);
    d->op = op == 0xab ? D_FILL : D_COPY;
    return b.bad || (op != 0xab && op != 0xa5) ? 0 : (unsigned)b.at;
  }
  if (half)
    op = byte(&b);
  if (op >= 0x40 && op < 0x50) {
    b.rex = op;
    op = byte(&b);
  }
  if (half) {
    narrow(&b, op, true, d);
    b.bad |= op != 0x89 && op != 0xc7;
  } else if (!b.bad)
    first(&b, op, d);
  b.bad |= !reaches_memory(d) && (d->a.at == AT_MEMORY ||
                                  d->b.at == AT_MEMORY || d->c.at == AT_MEMORY);
  return b.bad ? 0 : (unsigned)b.at;
}
