/* Mappings that are kept for the next request on Linux. A buffer of more than
   1,024 bytes asks for a mapping and gives it back, and each of them enters the
   kernel, which then clears a page for every one that is touched. So the two
   places of a runtime that ask for it become calls of two routines behind it,
   which keep some. The calls take as many bytes as what they replace, so every
   routine keeps its place and its contract.

   The rules are those of darwin.c. A mapping of up to 256 KiB is made as large
   as the next power of two from 4 KiB, its class, and at its release it goes on
   the list of that class, by its first 8 bytes, unless that has 256 KiB
   already: 64 mappings of the first class, 1 of the last, at most 1,792 KiB in
   all. The next request of that class takes the newest and clears what it asked
   for. What is larger goes to the system both ways.

   The lists are in a page behind the arena, which is made and given back with
   it: 7 addresses at 0x410000 and 7 counts of 4 bytes at 0x410040. The runtime
   asks for the arena while the first word of its state is 0, and returns it
   last, by the address in that word. Then everything on the lists goes first,
   and the answer is an error if any of these calls had one.

   A routine takes what the kernel takes where it takes it, and keeps what the
   kernel keeps: all but rax, rcx and r11. It goes down 40 bytes with its return
   address and writes each word of them.

   No witness reads these bytes. They are part of what is trusted, and known by
   the digest of each runtime. */
#include "backend/native/x64/x64.h"
#include <string.h>
static const unsigned char map[] = {
    0x57,                   /* push %rdi */
    0x56,                   /* push %rsi */
    0x41, 0x50,             /* push %r8 */
    0x4d, 0x8b, 0x1f,       /* mov (%r15),%r11 */
    0x4d, 0x85, 0xdb,       /* test %r11,%r11 */
    0x74, 0x53,             /* je 5f <first> */
    0x48, 0x8d, 0x4e, 0xff, /* lea -0x1(%rsi),%rcx */
    0x48, 0xc1, 0xe9, 0x0b, /* shr $0xb,%rcx */
    0x83, 0xc9, 0x01,       /* or $0x1,%ecx */
    0x0f, 0xbd, 0xc9,       /* bsr %ecx,%ecx */
    0x83, 0xf9, 0x06,       /* cmp $0x6,%ecx */
    0x77, 0x45,             /* ja 64 <ask> */
    0x4d, 0x8d, 0x84, 0xcb, 0x00,
    0x00, 0x41, 0x00, /* lea 0x410000(%r11,%rcx,8),%r8 */
    0x49, 0x8b, 0x38, /* mov (%r8),%rdi */
    0x48, 0x85, 0xff, /* test %rdi,%rdi */
    0x74, 0x23,       /* je 52 <new> */
    0x48, 0x8b, 0x07, /* mov (%rdi),%rax */
    0x49, 0x89, 0x00, /* mov %rax,(%r8) */
    0x41, 0xff, 0x8c, 0x8b, 0x40,
    0x00, 0x41, 0x00,             /* decl 0x410040(%r11,%rcx,4) */
    0x49, 0x89, 0xf8,             /* mov %rdi,%r8 */
    0x48, 0x8d, 0x4e, 0x07,       /* lea 0x7(%rsi),%rcx */
    0x48, 0xc1, 0xe9, 0x03,       /* shr $0x3,%rcx */
    0x31, 0xc0,                   /* xor %eax,%eax */
    0xf3, 0x48, 0xab,             /* rep stos %rax,%es:(%rdi) */
    0x4c, 0x89, 0xc0,             /* mov %r8,%rax */
    0xeb, 0x19,                   /* jmp 6b <out> */
    0xbe, 0x00, 0x10, 0x00, 0x00, /* mov $0x1000,%esi */
    0xd3, 0xe6,                   /* shl %cl,%esi */
    0x4c, 0x8b, 0x04, 0x24,       /* mov (%rsp),%r8 */
    0xeb, 0x05,                   /* jmp 64 <ask> */
    0xbe, 0x00, 0x10, 0x41, 0x00, /* mov $0x411000,%esi */
    0xb8, 0x09, 0x00, 0x00, 0x00, /* mov $0x9,%eax */
    0x0f, 0x05,                   /* syscall */
    0x41, 0x58,                   /* pop %r8 */
    0x5e,                         /* pop %rsi */
    0x5f,                         /* pop %rdi */
    0xc3,                         /* ret */
};
static const unsigned char unmap[] = {
    0x57,                         /* push %rdi */
    0x56,                         /* push %rsi */
    0x52,                         /* push %rdx */
    0x41, 0x50,                   /* push %r8 */
    0x4d, 0x8b, 0x1f,             /* mov (%r15),%r11 */
    0x49, 0x39, 0xfb,             /* cmp %rdi,%r11 */
    0x74, 0x51,                   /* je ce <all> */
    0x48, 0x8d, 0x4e, 0xff,       /* lea -0x1(%rsi),%rcx */
    0x48, 0xc1, 0xe9, 0x0b,       /* shr $0xb,%rcx */
    0x83, 0xc9, 0x01,             /* or $0x1,%ecx */
    0x0f, 0xbd, 0xc9,             /* bsr %ecx,%ecx */
    0x83, 0xf9, 0x06,             /* cmp $0x6,%ecx */
    0x77, 0x35,                   /* ja c5 <give> */
    0xb8, 0x40, 0x00, 0x00, 0x00, /* mov $0x40,%eax */
    0xd3, 0xe8,                   /* shr %cl,%eax */
    0x41, 0x39, 0x84, 0x8b, 0x40,
    0x00, 0x41, 0x00, /* cmp %eax,0x410040(%r11,%rcx,4) */
    0x73, 0x1d,       /* jae be <full> */
    0x41, 0xff, 0x84, 0x8b, 0x40,
    0x00, 0x41, 0x00, /* incl 0x410040(%r11,%rcx,4) */
    0x49, 0x8d, 0x94, 0xcb, 0x00,
    0x00, 0x41, 0x00,             /* lea 0x410000(%r11,%rcx,8),%rdx */
    0x48, 0x8b, 0x02,             /* mov (%rdx),%rax */
    0x48, 0x89, 0x07,             /* mov %rax,(%rdi) */
    0x48, 0x89, 0x3a,             /* mov %rdi,(%rdx) */
    0x31, 0xc0,                   /* xor %eax,%eax */
    0xeb, 0x5f,                   /* jmp 11d <done> */
    0xbe, 0x00, 0x10, 0x00, 0x00, /* mov $0x1000,%esi */
    0xd3, 0xe6,                   /* shl %cl,%esi */
    0xb8, 0x0b, 0x00, 0x00, 0x00, /* mov $0xb,%eax */
    0x0f, 0x05,                   /* syscall */
    0xeb, 0x4f,                   /* jmp 11d <done> */
    0x45, 0x31, 0xc0,             /* xor %r8d,%r8d */
    0x31, 0xd2,                   /* xor %edx,%edx */
    0x4d, 0x8b, 0x1f,             /* mov (%r15),%r11 */
    0x4b, 0x8d, 0x8c, 0xc3, 0x00,
    0x00, 0x41, 0x00,             /* lea 0x410000(%r11,%r8,8),%rcx */
    0x48, 0x8b, 0x39,             /* mov (%rcx),%rdi */
    0x48, 0x85, 0xff,             /* test %rdi,%rdi */
    0x74, 0x1c,                   /* je 102 <empty> */
    0x48, 0x8b, 0x07,             /* mov (%rdi),%rax */
    0x48, 0x89, 0x01,             /* mov %rax,(%rcx) */
    0x44, 0x89, 0xc1,             /* mov %r8d,%ecx */
    0xbe, 0x00, 0x10, 0x00, 0x00, /* mov $0x1000,%esi */
    0xd3, 0xe6,                   /* shl %cl,%esi */
    0xb8, 0x0b, 0x00, 0x00, 0x00, /* mov $0xb,%eax */
    0x0f, 0x05,                   /* syscall */
    0x48, 0x09, 0xc2,             /* or %rax,%rdx */
    0xeb, 0xd1,                   /* jmp d3 <next> */
    0x41, 0xff, 0xc0,             /* inc %r8d */
    0x41, 0x83, 0xf8, 0x07,       /* cmp $0x7,%r8d */
    0x72, 0xc8,                   /* jb d3 <next> */
    0x4c, 0x89, 0xdf,             /* mov %r11,%rdi */
    0xbe, 0x00, 0x10, 0x41, 0x00, /* mov $0x411000,%esi */
    0xb8, 0x0b, 0x00, 0x00, 0x00, /* mov $0xb,%eax */
    0x0f, 0x05,                   /* syscall */
    0x48, 0x09, 0xd0,             /* or %rdx,%rax */
    0x41, 0x58,                   /* pop %r8 */
    0x5a,                         /* pop %rdx */
    0x5e,                         /* pop %rsi */
    0x5f,                         /* pop %rdi */
    0xc3,                         /* ret */
};
/* mov $9,%eax and mov $11,%eax with syscall behind it */
static const struct {
  unsigned char bytes[7];
  const unsigned char *routine;
  uint32_t size;
} place[] = {{{0xb8, 0x09, 0, 0, 0, 0x0f, 0x05}, map, sizeof map},
             {{0xb8, 0x0b, 0, 0, 0, 0x0f, 0x05}, unmap, sizeof unmap}};
enum { PLACE = sizeof place[0].bytes, CALLED = 5 };
bool x64_kept(Code *c, uint32_t from) {
  const uint32_t to = c->size;
  if (!code_reserve(c, sizeof map + sizeof unmap, 0))
    return false;
  for (unsigned k = 0; k < sizeof place / sizeof *place; k++) {
    for (uint32_t at = from; to - at >= PLACE; at++) {
      if (memcmp(c->text + at, place[k].bytes, PLACE))
        continue;
      const uint32_t far = c->size - at - CALLED;
      c->text[at] = 0xe8; /* call, and no operation in what is left */
      for (unsigned b = 0; b < 4; b++)
        c->text[at + 1 + b] = (unsigned char)(far >> (8 * b));
      memset(c->text + at + CALLED, 0x90, PLACE - CALLED);
    }
    memcpy(c->text + c->size, place[k].routine, place[k].size);
    c->size += place[k].size;
  }
  return true;
}
