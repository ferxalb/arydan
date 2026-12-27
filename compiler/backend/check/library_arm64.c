/* The entry of one exported function on ARM64, read back as library.c does it
   for x86-64: what it has to be follows from the types of the function alone
   and is said here once more, instruction by instruction. The code that makes
   it is not consulted, and docs/internals/native.md states what both follow. */
#include "backend/check/check.h"
typedef struct {
  const Text *t;
  uint32_t at, end;
  bool ok;
} Reader;
static uint32_t here(const Text *t, uint32_t at) {
  return t->text[at] | (uint32_t)t->text[at + 1] << 8 |
         (uint32_t)t->text[at + 2] << 16 | (uint32_t)t->text[at + 3] << 24;
}
/* The next instruction is this one. */
static void is(Reader *r, uint32_t want) {
  r->ok = r->ok && r->end - r->at >= 4 && here(r->t, r->at) == want;
  r->at += r->ok ? 4 : 0;
}
/* A call that a link fills in, the next one there is. */
static void is_link(Reader *r, uint32_t *link, uint32_t target) {
  const Text *t = r->t;
  r->ok = r->ok && *link < t->nlinks && t->links[*link].target == target &&
          t->links[*link].at == r->at;
  is(r, 0x94000000);
  ++*link;
}
/* An integer of C: how many bytes it has, and whether the highest bit of them
   is its sign. */
typedef struct {
  unsigned char bytes;
  bool sign, truth;
} Kind;
static Kind kind_of(unsigned type) {
  switch (type) {
  case BOOL:
    return (Kind){1, false, true};
  case U8:
    return (Kind){1, false, false};
  case I8:
    return (Kind){1, true, false};
  case U16:
    return (Kind){2, false, false};
  case I16:
    return (Kind){2, true, false};
  case U32:
    return (Kind){4, false, false};
  case I32:
    return (Kind){4, true, false};
  default:
    return (Kind){8, false, false};
  }
}
/* Which of the four widths a load or a store has, in its highest bits. */
static uint32_t width(unsigned bytes) {
  return (bytes == 8 ? 3u : bytes / 2) << 30;
}
/* What makes a register whole, where only a part of it counts. */
static void whole(Reader *r, unsigned reg, Kind k) {
  if (k.truth)
    is(r, 0x12000000 | reg << 5 | reg);
  else if (k.sign)
    is(r, 0x93400000 | (8u * k.bytes - 1) << 10 | reg << 5 | reg);
  else if (k.bytes == 4)
    is(r, 0x2a0003e0 | reg << 16 | reg);
  else if (k.bytes < 4)
    is(r, 0x53000000 | (8u * k.bytes - 1) << 10 | reg << 5 | reg);
}
bool witness_entry_arm64(const Text *t, uint32_t k, uint32_t *link) {
  /* C hands over eight in registers and the functions of a program six. The
     frame has 320 bytes for the state and the result and 96 for registers. */
  enum { BY_C = 8, TAKEN = 6, ABOVE = 320 + 96, RESULT = 304, LAST = 16 };
  const IR *p = t->p;
  const Function *f = &p->f[t->exported[k]];
  Reader r = {t, t->start[t->nf + k], t->end[t->nf + k], true};
  if (r.at > r.end || r.end > t->entry || r.at % 4)
    return false;
  static const uint32_t first[] = {
      0xa9ba53f3, 0xa9015bf5, 0xa90263f7,
      0xa9036bf9, 0xa90473fb, 0xa9057bfd, /* x19 to x30 */
      0x910143fd, 0xd10503ff, 0x910003f8, /* x29, sp -= 320, x24 = sp */
      0xa9007f1f, 0xa9017f1f, 0xf900131f, /* five words of the state */
  };
  for (unsigned j = 0; j < sizeof first / sizeof *first; j++)
    is(&r, first[j]);
  /* Each word that C hands over, and how far above x24 those of the stack are,
     each at a multiple of its size. */
  Kind word[2 * ARGS + 1];
  uint32_t above[2 * ARGS + 1], next = ABOVE, check[ARGS];
  bool length[2 * ARGS + 1] = {false};
  unsigned words = 0, checks = 0;
  for (unsigned x = 0; x < f->arity; x++) {
    const unsigned type = p->ins[f->first + x].type;
    const bool slice = type == VIEW || type == LOAN;
    if (slice) {
      word[words++] = kind_of(U64);
      length[words] = true;
    }
    word[words++] = kind_of(slice ? U64 : type);
  }
  const unsigned own = words;
  const bool result = f->returns != UNIT;
  if (result)
    word[words++] = kind_of(U64);
  for (unsigned x = BY_C; x < words; x++) {
    while (next % word[x].bytes)
      next++;
    above[x] = next;
    next += word[x].bytes;
  }
#define FROM_STACK(x)                                                          \
  is(&r, 0x39400300 | width(word[x].bytes) | above[x] / word[x].bytes << 10 |  \
             LAST)
  for (unsigned x = 0; x < own; x++) {
    if (!length[x])
      continue;
    if (x >= BY_C)
      FROM_STACK(x);
    is(&r, 0xf144001f | (x < BY_C ? x : LAST) << 5); /* with 1048576 */
    check[checks++] = r.at;
    if (r.ok && r.end - r.at >= 4)
      r.at += 4;
    else
      r.ok = false;
  }
  if (result) {
    if (own >= BY_C)
      FROM_STACK(own);
    is(&r, 0xf9000300 | RESULT / 8 << 10 | (own < BY_C ? own : LAST));
  }
  if (own > TAKEN)
    is(&r, 0xd10003ff | ((own - TAKEN) * 8 + 15) / 16 * 16 << 10);
  for (unsigned x = TAKEN; x < own; x++) {
    const unsigned reg = x < BY_C ? x : LAST;
    if (x >= BY_C)
      FROM_STACK(x);
    whole(&r, reg, word[x]);
    is(&r, 0xf90003e0 | (x - TAKEN) << 10 | reg);
  }
#undef FROM_STACK
  for (unsigned x = 0; x < own && x < TAKEN; x++)
    whole(&r, x, word[x]);
  is_link(&r, link, t->exported[k]);
  if (own > TAKEN)
    is(&r, 0x9100031f); /* sp = x24 */
  if (result) {
    is(&r, 0xf9400300 | RESULT / 8 << 10 | LAST);
    is(&r, 0x39000000 | width(kind_of(f->returns).bytes) | LAST << 5 | 8);
  }
  is_link(&r, link, LINK_ROUTINE(ROUTINE_RETURN));
  if (checks) {
    /* Where the length is above, without a sign. */
    for (unsigned x = 0; x < checks && r.ok; x++)
      r.ok = here(t, check[x]) == (0x54000008 | (r.at - check[x]) / 4 << 5);
    is(&r, 0x52a00000 | (410u << 20 >> 16) << 5);
    is(&r, 0x52800001);
    is_link(&r, link, LINK_TRAP);
  }
  return r.ok && r.at == r.end;
}
