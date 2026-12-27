/* What a library for macOS on ARM64 has besides its functions and its runtime:
   for each function that it exports an entry with the convention of C there.
   The entry does what that of x64/library.c does, and hands over to the two
   routines that end a call in runtime.c.

   Its frame is, from x24 upwards: the 304 bytes of the state, the address for
   the result and a word that nothing uses, and the registers x19 to x30 of the
   caller. The first eight integers of C come in x0 to x7, and each further one
   lies above that at a multiple of its own size, as this system has it. The
   functions of the program take six in registers, and the others as words of 8
   bytes. */
#include "backend/native/arm64/arm64.h"
enum {
  RESULT_AT = 0x130,
  FRAME = 0x140,
  STACKED = FRAME + 96, /* the first argument that no register has */
  BY_C = 8,
  TAKEN = 6,
  SPARE = 16, /* x16, for what one step needs */
  STATE = 24
};
typedef struct {
  Code *c;
} Entry;
static void word(const Entry *e, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    e->c->text[e->c->size++] = (unsigned char)(v >> (8 * k));
}
static void linked(const Entry *e, uint32_t target) {
  e->c->links[e->c->nlinks++] = (Link){e->c->size, target};
  word(e, ARM64_CALL);
}
static unsigned bytes_of(unsigned type) {
  return type == BOOL ? 1 : type_bytes(type);
}
/* A whole register from the part of another that a type has. */
static void extends(const Entry *e, unsigned type, unsigned to, unsigned from) {
  const uint32_t both = from << 5 | to;
  switch (type) {
  case BOOL:
    word(e, 0x12000000 | both); /* and w, w, #1 */
    return;
  case U8:
    word(e, 0x53001c00 | both); /* uxtb */
    return;
  case U16:
    word(e, 0x53003c00 | both); /* uxth */
    return;
  case U32:
    word(e, 0x2a0003e0 | from << 16 | to); /* mov w, w */
    return;
  case I8:
    word(e, 0x93401c00 | both); /* sxtb */
    return;
  case I16:
    word(e, 0x93403c00 | both); /* sxth */
    return;
  case I32:
    word(e, 0x93407c00 | both); /* sxtw */
    return;
  default:
    return;
  }
}
/* ldrb, ldrh or ldr of what lies at x24 + at, without a sign. */
static void load(const Entry *e, unsigned bytes, uint32_t at) {
  const uint32_t size = bytes == 1 ? 0 : bytes == 2 ? 1 : bytes == 4 ? 2 : 3;
  word(e, 0x39400000 | size << 30 | at / bytes << 10 | STATE << 5 | SPARE);
}
bool arm64_export(Code *c, const IR *p, uint32_t function) {
  enum { MOST = 1024, LINKS = 3 }; /* far above four words for each of 17 */
  const Function *f = &p->f[function];
  if (!code_reserve(c, MOST, LINKS))
    return false;
  const Entry e = {c};
  unsigned char type[2 * ARGS + 1];
  uint32_t at[2 * ARGS + 1], length[ARGS], refusal[ARGS];
  unsigned words = 0, slices = 0;
  for (unsigned k = 0; k < f->arity; k++) {
    const Inst *i = &p->ins[f->first + k];
    const bool slice = i->type == VIEW || i->type == LOAN;
    type[words++] = slice ? U64 : i->type;
    if (slice) {
      length[slices++] = words;
      type[words++] = U64;
    }
  }
  const unsigned given = words;
  const bool result = f->returns != UNIT;
  if (result)
    type[words++] = U64;
  for (uint32_t k = BY_C, next = STACKED; k < words; k++) {
    const uint32_t n = bytes_of(type[k]);
    at[k] = (next + n - 1) / n * n;
    next = at[k] + n;
  }
  word(&e, 0xa9ba53f3); /* stp x19, x20, [sp, #-96]! */
  word(&e, 0xa9015bf5); /* stp x21, x22, [sp, #16] */
  word(&e, 0xa90263f7); /* stp x23, x24, [sp, #32] */
  word(&e, 0xa9036bf9); /* stp x25, x26, [sp, #48] */
  word(&e, 0xa90473fb); /* stp x27, x28, [sp, #64] */
  word(&e, 0xa9057bfd); /* stp x29, x30, [sp, #80] */
  word(&e, 0x910143fd); /* add x29, sp, #80 */
  word(&e, 0xd10503ff); /* sub sp, sp, #320 */
  word(&e, 0x910003f8); /* mov x24, sp */
  word(&e, 0xa9007f1f); /* stp xzr, xzr, [x24] */
  word(&e, 0xa9017f1f); /* stp xzr, xzr, [x24, #16] */
  word(&e, 0xf900131f); /* str xzr, [x24, #32] */
  for (unsigned k = 0; k < slices; k++) {
    unsigned r = length[k];
    if (r >= BY_C) {
      load(&e, 8, at[r]);
      r = SPARE;
    }
    word(&e, 0xf144001f | r << 5); /* cmp x, #256, lsl #12 */
    refusal[k] = c->size;
    word(&e, 0);
  }
  if (result) {
    unsigned r = given;
    if (r >= BY_C) {
      load(&e, 8, at[r]);
      r = SPARE;
    }
    word(&e, 0xf9000000 | RESULT_AT / 8 << 10 | STATE << 5 | r); /* str */
  }
  if (given > TAKEN)
    word(&e, 0xd10003ff | (given - TAKEN + 1) / 2 * 16 << 10); /* sub sp */
  for (unsigned k = TAKEN; k < given; k++) {
    unsigned r = k;
    if (k >= BY_C) {
      load(&e, bytes_of(type[k]), at[k]);
      r = SPARE;
    }
    extends(&e, type[k], r, r);
    word(&e, 0xf90003e0 | (k - TAKEN) << 10 | r); /* str x, [sp, ...] */
  }
  for (unsigned k = 0; k < given && k < TAKEN; k++)
    extends(&e, type[k], k, k);
  linked(&e, function);
  if (given > TAKEN)
    word(&e, 0x9100031f); /* mov sp, x24 */
  if (result) {
    load(&e, 8, RESULT_AT);
    const unsigned n = type_bytes(f->returns);
    const uint32_t size = n == 1 ? 0 : n == 2 ? 1 : n == 4 ? 2 : 3;
    word(&e, 0x39000208 | size << 30); /* str of x8 or a part, [x16] */
  }
  linked(&e, LINK_ROUTINE(ROUTINE_RETURN));
  if (slices) {
    for (unsigned k = 0; k < slices; k++) {
      const uint32_t here = c->size;
      c->size = refusal[k];
      word(&e, 0x54000008 | (here - refusal[k]) / 4 << 5); /* b.hi */
      c->size = here;
    }
    word(&e, 0x52a33400); /* mov w0, #410 << 20 */
    word(&e, 0x52800001); /* mov w1, #0 */
    linked(&e, LINK_TRAP);
  }
  return true;
}
