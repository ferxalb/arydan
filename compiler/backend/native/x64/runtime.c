/* The runtime of a native program that does not allocate: the entry of the
   process and the routine that a trap calls. It is written once, as bytes, and
   is the same in every such program but for the call of `main`. The kernel of
   Linux is all it needs, and for macOS darwin.c puts calls of the system in its
   place. With std::netx, linked.c has what comes before it on Linux. A program
   that allocates has the runtime in memory.c instead,
   one that uses the standard streams or is an application one of those in
   host.c, and one that uses arguments, files or sockets one of those in
   access.c.

   It uses 64 bytes of stack for text of at most 22 characters, two system
   calls (write and exit_group) and no other memory. Its loops are one for each
   digit and one for each part of the text that the system accepts. A write that
   fails ends a successful program with status 2 and leaves a trap at 1.

   No witness reads these bytes. They are part of what is trusted, the check of
   the object knows them by their digest, and tests run all their paths. The
   suite `runtime` follows each instruction by itself. */
#include "backend/native/x64/x64.h"
#include <string.h>
static const unsigned char runtime[] = {
    /* entry: the stack pointer is at the argument count */
    0x31, 0xed,                   /* xor %ebp,%ebp */
    0x48, 0x83, 0xe4, 0xf0,       /* and $0xfffffffffffffff0,%rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* call main */
    0x49, 0x89, 0xe0,             /* mov %rsp,%r8 */
    0x48, 0x83, 0xec, 0x40,       /* sub $0x40,%rsp */
    0x49, 0x8d, 0x70, 0xff,       /* lea -0x1(%r8),%rsi */
    0xc6, 0x06, 0x0a,             /* movb $0xa,(%rsi) */
    0xe8, 0xa9, 0x00, 0x00, 0x00, /* call c7 <digits> */
    0x45, 0x31, 0xc9,             /* xor %r9d,%r9d */
    0xeb, 0x69,                   /* jmp 8c <out> */
    /* trap: edi = start | code << 20, esi = end | (module + 1) << 20 */
    0x49, 0x89, 0xe0,                   /* mov %rsp,%r8 */
    0x48, 0x83, 0xec, 0x40,             /* sub $0x40,%rsp */
    0x41, 0x89, 0xfa,                   /* mov %edi,%r10d */
    0x41, 0x89, 0xf1,                   /* mov %esi,%r9d */
    0x49, 0x8d, 0x70, 0xff,             /* lea -0x1(%r8),%rsi */
    0xc6, 0x06, 0x0a,                   /* movb $0xa,(%rsi) */
    0x44, 0x89, 0xc8,                   /* mov %r9d,%eax */
    0xc1, 0xe8, 0x14,                   /* shr $0x14,%eax */
    0x74, 0x10,                         /* je 4f <trap+0x2c> */
    0xff, 0xc8,                         /* dec %eax */
    0xe8, 0x81, 0x00, 0x00, 0x00,       /* call c7 <digits> */
    0x48, 0x83, 0xee, 0x02,             /* sub $0x2,%rsi */
    0x66, 0xc7, 0x06, 0x20, 0x6d,       /* movw $0x6d20,(%rsi) */
    0x44, 0x89, 0xc8,                   /* mov %r9d,%eax */
    0x25, 0xff, 0xff, 0x0f, 0x00,       /* and $0xfffff,%eax */
    0xe8, 0x6b, 0x00, 0x00, 0x00,       /* call c7 <digits> */
    0x48, 0xff, 0xce,                   /* dec %rsi */
    0xc6, 0x06, 0x20,                   /* movb $0x20,(%rsi) */
    0x44, 0x89, 0xd0,                   /* mov %r10d,%eax */
    0x25, 0xff, 0xff, 0x0f, 0x00,       /* and $0xfffff,%eax */
    0xe8, 0x58, 0x00, 0x00, 0x00,       /* call c7 <digits> */
    0x48, 0xff, 0xce,                   /* dec %rsi */
    0xc6, 0x06, 0x20,                   /* movb $0x20,(%rsi) */
    0x44, 0x89, 0xd0,                   /* mov %r10d,%eax */
    0xc1, 0xe8, 0x14,                   /* shr $0x14,%eax */
    0xe8, 0x47, 0x00, 0x00, 0x00,       /* call c7 <digits> */
    0x48, 0xff, 0xce,                   /* dec %rsi */
    0xc6, 0x06, 0x45,                   /* movb $0x45,(%rsi) */
    0x41, 0xb9, 0x01, 0x00, 0x00, 0x00, /* mov $0x1,%r9d */
    /* out: writes from rsi up to r8, then exits with r9d */
    0x4c, 0x89, 0xc2,                   /* mov %r8,%rdx */
    0x48, 0x29, 0xf2,                   /* sub %rsi,%rdx */
    0x74, 0x27,                         /* je bb <out+0x2f> */
    0xbf, 0x01, 0x00, 0x00, 0x00,       /* mov $0x1,%edi */
    0xb8, 0x01, 0x00, 0x00, 0x00,       /* mov $0x1,%eax */
    0x0f, 0x05,                         /* syscall */
    0x48, 0x83, 0xf8, 0xfc,             /* cmp $0xfffffffffffffffc,%rax */
    0x74, 0xe6,                         /* je 8c <out> */
    0x48, 0x85, 0xc0,                   /* test %rax,%rax */
    0x7e, 0x05,                         /* jle b0 <out+0x24> */
    0x48, 0x01, 0xc6,                   /* add %rax,%rsi */
    0xeb, 0xdc,                         /* jmp 8c <out> */
    0x45, 0x85, 0xc9,                   /* test %r9d,%r9d */
    0x75, 0x06,                         /* jne bb <out+0x2f> */
    0x41, 0xb9, 0x02, 0x00, 0x00, 0x00, /* mov $0x2,%r9d */
    0x44, 0x89, 0xcf,                   /* mov %r9d,%edi */
    0xb8, 0xe7, 0x00, 0x00, 0x00,       /* mov $0xe7,%eax */
    0x0f, 0x05,                         /* syscall */
    0x0f, 0x0b,                         /* ud2 */
    /* digits: rax in decimal, downwards from rsi */
    0xb9, 0x0a, 0x00, 0x00, 0x00, /* mov $0xa,%ecx */
    0x31, 0xd2,                   /* xor %edx,%edx */
    0x48, 0xf7, 0xf1,             /* div %rcx */
    0x80, 0xc2, 0x30,             /* add $0x30,%dl */
    0x48, 0xff, 0xce,             /* dec %rsi */
    0x88, 0x16,                   /* mov %dl,(%rsi) */
    0x48, 0x85, 0xc0,             /* test %rax,%rax */
    0x75, 0xee,                   /* jne cc <digits+0x5> */
    0xc3,                         /* ret */
};
/* The routine, and the call's distance. */
static const Runtime64 plain_runtime = {.bytes = runtime,
                                        .size = sizeof runtime,
                                        .main = 0x07,
                                        .routine = {[ROUTINE_TRAP] = 0x23}};
bool x64_runtime(Code *c, Needs needs, System system, uint32_t main_id,
                 uint32_t *entry, uint32_t routine[ROUTINES]) {
  const bool application = needs.mode == MODE_APPLICATION;
  const Runtime64 *r =
      needs.streams || application
          ? needs.memory ? &x64_memory_host_runtime : &x64_plain_host_runtime
      : needs.memory ? &x64_memory_runtime
                     : &plain_runtime;
  Runtime64 composed;
  unsigned char bytes[ACCESS_RUNTIME];
  if (needs.arguments || needs.files || needs.network) {
    x64_access_runtime(needs.files, needs.network, &composed, bytes);
    r = &composed;
  }
  *entry = c->size;
  if (system == OS_MACOS && !x64_darwin_entry(c, needs.network))
    return false;
  if (needs.linked && !x64_linked_entry(c))
    return false;
  if (!code_reserve(c, r->size, 1))
    return false;
  memcpy(c->text + c->size, r->bytes, r->size);
  if (application) {
    c->text[c->size + r->mode] = MODE_APPLICATION;
    c->text[c->size + r->status] = STATUS_TRAP;
    c->text[c->size + r->stream] = 2;
  }
  c->links[c->nlinks++] = (Link){c->size + r->main, main_id};
  for (unsigned k = 0; k < ROUTINES; k++)
    routine[k] = r->routine[k] ? c->size + r->routine[k] : 0;
  c->size += r->size;
  if (system == OS_LINUX && r->routine[ROUTINE_NEW] && !x64_kept(c, *entry))
    return false;
  if (needs.linked)
    return x64_linked(c, *entry);
  return system != OS_MACOS || x64_darwin(c, *entry);
}
