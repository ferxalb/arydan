/* Machine instructions to bytes, always in the shortest form, and the distances
   between them. Calls keep a distance of 0 and a link. */
#include "backend/native/x64/x64.h"
#include <string.h>
typedef struct {
  unsigned char *at;
  uint32_t n;
} Bytes;
static void byte(Bytes *b, unsigned v) { b->at[b->n++] = (unsigned char)v; }
static void wide(Bytes *b, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    byte(b, (unsigned)(v >> (8 * k)) & 0xff);
}
static bool small(uint64_t v) { return v + 128 < 256; }
/* Prefix, opcode, and the operands: a register or an opcode extension in
   `field`, and a register or memory. */
enum { WIDE = 8, LOW_BYTE = 0x40 };
static void form(Bytes *b, unsigned prefix, unsigned opcode, unsigned field,
                 Operand rm) {
  bool frame = rm.kind == STACK;
  unsigned r = rm.kind == REGISTER ? rm.reg
               : frame             ? RSP
                                   : rm.memory.base,
           scale = rm.kind == MEMORY ? rm.memory.scale : 0,
           index = scale ? rm.memory.index : RSP,
           rex = (prefix & WIDE) | (field >> 3) << 2 |
                 (scale ? index >> 3 << 1 : 0) | r >> 3;
  if (rex || prefix & LOW_BYTE)
    byte(b, 0x40 | rex);
  if (opcode > 0xff)
    byte(b, opcode >> 8);
  byte(b, opcode & 0xff);
  unsigned low = (field & 7) << 3;
  if (rm.kind == REGISTER) {
    byte(b, 0xc0 | low | (r & 7));
    return;
  }
  uint64_t distance = frame ? rm.offset : (uint64_t)(int64_t)rm.memory.distance;
  /* Without a distance rbp and r13 would mean something else. */
  bool none = !distance && (r & 7) != RBP, near = small(distance),
       second = scale || (r & 7) == RSP;
  byte(b, (none ? 0u : near ? 0x40u : 0x80u) | low | (second ? 4 : (r & 7)));
  if (second) {
    unsigned shift = 0;
    while (scale >> shift > 1)
      shift++;
    byte(b, shift << 6 | (index & 7) << 3 | (r & 7));
  }
  if (!none)
    wide(b, distance, near ? 1 : 4);
}
/* Whether naming the low byte of a register takes a prefix of its own. */
static unsigned low_byte(Operand o) {
  return o.kind == REGISTER && o.reg >= RSP && o.reg <= RDI ? LOW_BYTE : 0;
}
static void constant(Bytes *b, Operand to, uint64_t v) {
  if (to.kind == STACK || v >= UINT64_MAX - INT32_MAX) {
    form(b, WIDE, 0xc7, 0, to);
    wide(b, v, 4);
  } else if (!v)
    form(b, 0, 0x33, to.reg, to);
  else {
    bool full = v > UINT32_MAX;
    if (full || to.reg > 7)
      byte(b, 0x40 | (full ? 8u : 0u) | to.reg >> 3);
    byte(b, 0xb8 | (to.reg & 7));
    wide(b, v, full ? 8 : 4);
  }
}
/* A division in 64 bits takes several times as long as one in 32 on many
   processors, whatever the operands are, and most of them are small. */
static const unsigned char shortest[SHORTEST_BYTES] = {
    0x48, 0x89, 0xc2,       /* mov rdx, rax */
    0x48, 0x09, 0xca,       /* or rdx, rcx */
    0x48, 0xc1, 0xea, 0x20, /* shr rdx, 32 */
    0x75, 0x04,             /* jne to the long one. Otherwise rdx is 0 */
    0xf7, 0xf1,             /* div ecx */
    0xeb, 0x05,             /* jmp past the long one */
    0x31, 0xd2,             /* xor edx, edx */
    0x48, 0xf7, 0xf1};      /* div rcx */
static void encode(Bytes *b, const Machine *m) {
  static const unsigned char group[] = {
      [M_ADD] = 0, [M_OR] = 1,  [M_AND] = 4, [M_SUB] = 5, [M_XOR] = 6,
      [M_CMP] = 7, [M_NOT] = 2, [M_NEG] = 3, [M_MUL] = 4, [M_IDIV] = 7,
      [M_SHL] = 4, [M_SHR] = 5, [M_SAR] = 7};
  switch ((MachineOp)m->op) {
  case M_MOV:
    if (m->from.kind == NUMBER)
      constant(b, m->to, m->from.value);
    else if (m->to.kind == STACK)
      form(b, WIDE, 0x89, m->from.reg, m->to);
    else
      form(b, WIDE, 0x8b, m->to.reg, m->from);
    return;
  case M_ADD:
  case M_OR:
  case M_AND:
  case M_SUB:
  case M_XOR:
  case M_CMP:
    if (m->from.kind == NUMBER) {
      bool near = small(m->from.value);
      form(b, WIDE, near ? 0x83 : 0x81, group[m->op], m->to);
      wide(b, m->from.value, near ? 1 : 4);
    } else
      form(b, WIDE, (unsigned)group[m->op] << 3 | 3, m->to.reg, m->from);
    return;
  case M_TEST:
    form(b, WIDE, 0x85, m->to.reg, m->to);
    return;
  case M_IMUL:
    form(b, WIDE, 0x0faf, m->to.reg, m->from);
    return;
  case M_IMUL3: {
    bool near = small(m->value);
    form(b, WIDE, near ? 0x6b : 0x69, m->to.reg, m->from);
    wide(b, m->value, near ? 1 : 4);
    return;
  }
  case M_MUL:
  case M_IDIV:
  case M_NEG:
  case M_NOT:
    form(b, WIDE, 0xf7, group[m->op], m->to);
    return;
  case M_CQO:
    byte(b, 0x48);
    byte(b, 0x99);
    return;
  case M_SHL:
  case M_SHR:
  case M_SAR:
    if (m->from.kind == NUMBER) {
      form(b, WIDE, 0xc1, group[m->op], m->to);
      wide(b, m->from.value, 1);
    } else
      form(b, WIDE, 0xd3, group[m->op], m->to);
    return;
  case M_SET:
    form(b, low_byte(m->to), 0x0f90 | m->cc, 0, m->to);
    return;
  case M_EXTEND:
    if (m->bytes == 4)
      form(b, m->sign ? WIDE : 0, m->sign ? 0x63 : 0x8b, m->to.reg, m->from);
    else
      form(b, (m->sign ? WIDE : 0) | (m->bytes == 1 ? low_byte(m->from) : 0),
           (m->sign ? 0x0fbeu : 0x0fb6u) | (m->bytes == 2), m->to.reg, m->from);
    return;
  case M_LEA:
    form(b, WIDE, 0x8d, m->to.reg, m->from);
    return;
  case M_STORE: {
    bool byte_wide = m->bytes == 1, constant = m->from.kind == NUMBER;
    unsigned prefix = m->bytes == 8 ? WIDE : 0;
    if (m->bytes == 2)
      byte(b, 0x66);
    if (constant) {
      form(b, prefix, byte_wide ? 0xc6 : 0xc7, 0, m->to);
      wide(b, m->from.value, m->bytes < 4 ? m->bytes : 4);
    } else
      form(b, prefix | (byte_wide ? low_byte(m->from) : 0),
           byte_wide ? 0x88 : 0x89, m->from.reg, m->to);
    return;
  }
  case M_FILL:
  case M_COPY:
    byte(b, 0xf3);
    byte(b, 0x48);
    byte(b, m->op == M_FILL ? 0xab : 0xa5);
    return;
  case M_SHORTEST:
    memcpy(b->at + b->n, shortest, SHORTEST_BYTES);
    b->n += SHORTEST_BYTES;
    return;
  case M_PUT:
    memcpy(b->at + b->n, x64_bulk, BULK_BYTES);
    b->n += BULK_BYTES;
    return;
  case M_FIND:
    memcpy(b->at + b->n, x64_find, BULK_FIND_BYTES);
    b->n += BULK_FIND_BYTES;
    return;
  case M_COUNT:
    memcpy(b->at + b->n, x64_count, BULK_COUNT_BYTES);
    b->n += BULK_COUNT_BYTES;
    return;
  case M_EQ:
    memcpy(b->at + b->n, x64_eq, BULK_EQ_BYTES);
    b->n += BULK_EQ_BYTES;
    return;
  case M_PREFIX:
    memcpy(b->at + b->n, x64_prefix, BULK_PREFIX_BYTES);
    b->n += BULK_PREFIX_BYTES;
    return;
  case M_CALL:
    byte(b, 0xe8);
    wide(b, 0, 4);
    return;
  case M_RET:
    byte(b, 0xc3);
    return;
  case M_PUSH:
  case M_POP:
    if (m->to.reg > 7)
      byte(b, 0x41);
    byte(b, (m->op == M_PUSH ? 0x50 : 0x58) | (m->to.reg & 7));
    return;
  case M_STOP:
    byte(b, 0xcc);
    return;
  case M_ENTER:
  case M_LEAVE:
  case M_JUMP:
  case M_LABEL:
    return;
  }
}
enum { SHORT = 2, ROUNDS = 8 };
static uint32_t far_length(const Machine *m) { return m->cc == ALWAYS ? 5 : 6; }
/* Offsets of every label for the lengths there are. Returns the whole size. */
static uint32_t settle(const Selection *s) {
  uint32_t at = 0;
  for (uint32_t k = 0; k < s->n; k++)
    if (s->code[k].op == M_LABEL)
      s->label[s->code[k].label] = at;
    else
      at += s->code[k].length;
  return at;
}
/* Every jump starts short and grows if it must. A longer one can only push
   others apart, so none ever shrinks. After a few rounds the rest are made long
   at once, which bounds the work and is always right. */
static uint32_t relax(const Selection *s) {
  uint32_t size = settle(s);
  for (unsigned round = 0;; round++) {
    bool grown = false;
    uint32_t at = 0;
    for (uint32_t k = 0; k < s->n; k++) {
      Machine *m = &s->code[k];
      if (m->op == M_LABEL)
        continue;
      at += m->length;
      if (m->op != M_JUMP || m->length != SHORT)
        continue;
      if (small((uint64_t)s->label[m->label] - at) && round < ROUNDS)
        continue;
      m->length = (unsigned char)far_length(m);
      grown = true;
    }
    if (!grown)
      return size;
    size = settle(s);
  }
}
bool x64_encode(const Selection *s, Work *w, Code *c) {
  Bytes b = {s->draft, 0};
  uint32_t calls = 0;
  for (uint32_t k = 0; k < s->n; k++) {
    Machine *m = &s->code[k];
    uint32_t before = b.n;
    if (m->op != M_JUMP)
      encode(&b, m);
    m->length = (uint16_t)(m->op == M_JUMP ? SHORT : b.n - before);
    calls += m->op == M_CALL;
  }
  uint32_t size = relax(s), end = 0;
  if (!code_reserve(c, size, calls))
    return false;
  /* The draft again, with the jumps in their places. */
  const unsigned char *from = s->draft;
  uint32_t copied = 0;
  b.at = c->text + c->size;
  for (uint32_t k = 0; k < s->n; k++) {
    const Machine *m = &s->code[k];
    if (m->op == M_LABEL)
      continue;
    end += m->length;
    if (m->op == M_JUMP) {
      uint64_t distance = (uint64_t)s->label[m->label] - end;
      b.n = end - m->length;
      memcpy(b.at + copied, from, b.n - copied);
      from += b.n - copied;
      copied = end;
      if (m->length == SHORT)
        byte(&b, m->cc == ALWAYS ? 0xebu : 0x70u | m->cc);
      else if (m->cc == ALWAYS)
        byte(&b, 0xe9);
      else {
        byte(&b, 0x0f);
        byte(&b, 0x80 | m->cc);
      }
      wide(&b, distance, m->length == SHORT ? 1 : 4);
    }
    if (m->op == M_CALL)
      c->links[c->nlinks++] = (Link){c->size + end - 4, m->label};
  }
  memcpy(b.at + copied, from, end - copied);
  c->size += size;
  for (uint32_t k = 0; k < w->blocks; k++)
    w->offset[k] = s->label[w->turn[k]];
  w->offset[w->blocks] = s->label[w->blocks + s->trap_room];
  return true;
}
