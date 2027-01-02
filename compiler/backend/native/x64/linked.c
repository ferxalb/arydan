/* What a program for Linux begins with if it has the runtime of std::netx. That
   one is C, in the archive libery_netx.a, and stands on the C library, which
   has to be ready before anything calls it. So the process starts here, and the
   library is asked by its documented way, __libc_start_main, to prepare itself
   and to call `main`. That puts the two arguments of main where a runtime of
   this directory looks for the count, and the runtime follows at once.

   The runtime is the same as in every other program for Linux: it enters the
   kernel itself and ends the process by exit_group, so nothing that the C
   library would do at the end is done. Only one place differs. The arguments
   are no longer behind their count but behind an address, as they are on macOS,
   so the one instruction that reads that address becomes a call of a routine
   at the end that follows it. It changes r8 as that instruction does, and
   nothing else.

   `start` gives the library what the kernel and the loader gave it: in rdx what
   has to run when the process ends, and on the stack the count and the
   arguments. It takes no object of the C compiler, so a program has no code but
   this, that of the program and that of the archive.

   No witness reads these bytes. They are part of what is trusted, and known by
   their digest. */
#include "backend/native/x64/x64.h"
#include <string.h>
static const unsigned char start[] = {
    0x31, 0xed,                               /* xor %ebp,%ebp */
    0x49, 0x89, 0xd1,                         /* mov %rdx,%r9 */
    0x5e,                                     /* pop %rsi */
    0x48, 0x89, 0xe2,                         /* mov %rsp,%rdx */
    0x48, 0x83, 0xe4, 0xf0,                   /* and $-0x10,%rsp */
    0x50,                                     /* push %rax */
    0x54,                                     /* push %rsp */
    0x45, 0x31, 0xc0,                         /* xor %r8d,%r8d */
    0x31, 0xc9,                               /* xor %ecx,%ecx */
    0x48, 0x8d, 0x3d, 0x07, 0x00, 0x00, 0x00, /* lea 0x7(%rip),%rdi: main */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* call __libc_start_main */
    0x0f, 0x0b,                               /* ud2 */
    /* main: */
    0x56, /* push %rsi */
    0x57  /* push %rdi */
};
enum { STARTS_AT = 28 };
/* mov 0x10(%r8,%rdi,8),%r8, and what stands for it */
static const unsigned char place[] = {0x4d, 0x8b, 0x44, 0xf8, 0x10};
static const unsigned char argument[] = {
    0x4d, 0x8b, 0x40, 0x08,       /* mov 0x8(%r8),%r8 */
    0x4d, 0x8b, 0x44, 0xf8, 0x08, /* mov 0x8(%r8,%rdi,8),%r8 */
    0xc3                          /* ret */
};
bool x64_linked_entry(Code *c) {
  if (!code_reserve(c, sizeof start, 1))
    return false;
  memcpy(c->text + c->size, start, sizeof start);
  c->links[c->nlinks++] =
      (Link){c->size + STARTS_AT, LINK_EXTERNAL(EXTERNAL_START)};
  c->size += sizeof start;
  return true;
}
bool x64_linked(Code *c, uint32_t from) {
  for (uint32_t at = from; c->size - at >= sizeof place; at++) {
    if (memcmp(c->text + at, place, sizeof place))
      continue;
    if (!code_reserve(c, sizeof argument, 0))
      return false;
    const uint32_t to = c->size - at - (uint32_t)sizeof place;
    c->text[at] = 0xe8; /* call */
    for (unsigned k = 0; k < 4; k++)
      c->text[at + 1 + k] = (unsigned char)(to >> (8 * k));
    memcpy(c->text + c->size, argument, sizeof argument);
    c->size += sizeof argument;
    return true; /* no runtime has two */
  }
  return true;
}
