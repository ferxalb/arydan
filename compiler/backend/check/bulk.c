/* The copy of many bytes. It is the one piece of generated code that has a loop
   and instructions the decoder does not know, so nothing follows it: it is
   taken for the operation only if it is these bytes and no others. What they do
   is written here and shown by tests that follow them through every length and
   place with each byte of memory accounted for. This is the witness's own copy.

   Before: rdi and rsi have the address and the length of what is written, rdx
   the place in it, rcx and r8 the address and the length of what is read, and
   the two are apart. After: rax is 1 and the bytes are there, or it is 0, since
   they do not fit, and none is written. No byte outside of either slice is read
   or written, nor any word of the stack. rcx, rdx, rsi, rdi, r8, r9, xmm0 and
   the flags hold nothing known, and every other register what it did.

   The first instruction has a form that the decoder refuses, so nothing else
   that it takes can begin like this. No code can jump into the middle, for
   every jump goes to the start of a block or to a trap, and it is recognized
   only as a whole within one block. */
#include "backend/check/witness.h"
#include <string.h>
static const unsigned char bulk[] = {
    /* eax = 0, and out if the place lies past the end or the room is short */
    0x31, 0xc0, 0x48, 0x29, 0xd6, 0x0f, 0x82, 0x82, 0x00, 0x00, 0x00, 0x4c,
    0x39, 0xc6, 0x72, 0x7d, 0x48, 0x01, 0xd7,
    /* 16 and more: sixteens from the start, and the last sixteen */
    0x49, 0x83, 0xf8, 0x10, 0x72, 0x23, 0x4d, 0x8d, 0x48, 0xf0, 0x31, 0xd2,
    0x0f, 0x10, 0x04, 0x11, 0x0f, 0x11, 0x04, 0x17, 0x48, 0x83, 0xc2, 0x10,
    0x4c, 0x39, 0xca, 0x72, 0xef, 0x42, 0x0f, 0x10, 0x04, 0x09, 0x42, 0x0f,
    0x11, 0x04, 0x0f, 0xeb, 0x4f,
    /* 8 to 15: the first and the last 8 */
    0x41, 0x83, 0xf8, 0x08, 0x72, 0x12, 0x48, 0x8b, 0x11, 0x4a, 0x8b, 0x74,
    0x01, 0xf8, 0x48, 0x89, 0x17, 0x4a, 0x89, 0x74, 0x07, 0xf8, 0xeb, 0x37,
    /* 4 to 7: the first and the last 4 */
    0x41, 0x83, 0xf8, 0x04, 0x72, 0x10, 0x8b, 0x11, 0x42, 0x8b, 0x74, 0x01,
    0xfc, 0x89, 0x17, 0x42, 0x89, 0x74, 0x07, 0xfc, 0xeb, 0x21,
    /* 1 to 3: the first, the last and the one at half */
    0x45, 0x85, 0xc0, 0x74, 0x1c, 0x0f, 0xb6, 0x11, 0x42, 0x0f, 0xb6, 0x74,
    0x01, 0xff, 0x88, 0x17, 0x42, 0x88, 0x74, 0x07, 0xff, 0x41, 0xd1, 0xe8,
    0x42, 0x0f, 0xb6, 0x14, 0x01, 0x42, 0x88, 0x14, 0x07,
    /* eax = 1 */
    0xff, 0xc0};
unsigned bulk_at(const unsigned char *code, size_t n) {
  /* It is asked at every instruction, and few begin like it. */
  return n >= sizeof bulk && *code == *bulk && !memcmp(code, bulk, sizeof bulk)
             ? sizeof bulk
             : 0;
}
bool put_bytes(Witness *w, const Inst *i, unsigned at) {
  enum { ASKED = 5 };
  static const unsigned char into[ASKED] = {R_DI, R_SI, R_DX, R_CX, R_8};
  Term asked[ASKED];
  if (i->type != BOOL || i->n != 3)
    return refuse(w, "a copy of bytes has other operands");
  /* Each call has shown two parameters to be apart, and one is not. */
  if (i->arg[0] == i->arg[2])
    return refuse(w, "bytes are copied over themselves");
  if (i->arg[1] < w->f->first || i->arg[1] >= at ||
      w->p->ins[i->arg[1]].type != U64)
    return refuse(w, "a copy of bytes has no place");
  if (!offered(w, i->arg[0], at, true, asked) ||
      !(asked[2] = known(w, i->arg[1])) ||
      !offered(w, i->arg[2], at, false, asked + 3))
    return false;
  if (next_event(w).kind != E_PUT)
    return refuse(w, "bytes are not copied as they must be");
  for (unsigned k = 0; k < ASKED; k++)
    if (w->reg[into[k]] != asked[k])
      return refuse(w, "a copy is asked for other bytes");
  returned(w, 0);
  changed(w, i->arg[0], 0);
  const uint32_t v = value_at(w, at);
  set_value(w, v, w->reg[R_AX] = t_name(&w->terms, NAME_RESULT, v));
  return true;
}
