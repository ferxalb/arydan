/* The runtimes of a native program that is given arguments, or arguments with
   files, sockets or both: that of host.c with the memory of regions and owners,
   behind an entry of its own and before routines of its own. What lies between
   is not written again, as none of its instructions depends on where it starts,
   and it always comes with the memory, since the arguments are found through
   its state. The routines for sockets are those of network.c. They follow it at
   once, since they lead back into it, and make the state longer.

   The entry does what that of host.c does and three things more. It clears the
   whole state at once, keeps the first stack pointer in the last word of it,
   which nothing else uses, and asks the system to ignore the signal of a file
   that would pass its limit as well, so that such a write gives an answer.

   What a caller may rely on. Slices are of u8, each as an address and a length,
   and a result is an AccessOutcome above OUTCOME_SHIFT and a count below it.
     - count: rax is how many arguments follow the name of the program.
     - argument, with an index in rdi and a slice in rsi and rdx: one argument
       up to its null goes to the slice, whole or not at all.
     - read_file, with a name in rdi and rsi and a slice in rdx and rcx, and
       create_file with the same registers: the name is checked before any
       system call, and then no call is made but openat in the working
       directory, fstat, read or write, and close. Every descriptor that was
       opened is closed once, on every path. No link is followed, and nothing
       that exists is written to.
     - Only the slices that are written change, up to their length, and only the
       registers that any call may change.
   They use at most 272 bytes of stack below the caller's.

   No witness reads these bytes. They are part of what is trusted, and the suite
   `runtime` follows them against what is said here. */
#include "backend/native/x64/x64.h"
#include <string.h>
static const unsigned char begins[] = {
    /* the stack pointer is at the argument count */
    0x31, 0xed,                               /* xor %ebp,%ebp */
    0x48, 0x89, 0xe2,                         /* mov %rsp,%rdx */
    0x48, 0x83, 0xe4, 0xf0,                   /* and $0xfffffffffffffff0,%rsp */
    0x48, 0x81, 0xec, 0x30, 0x01, 0x00, 0x00, /* sub $0x130,%rsp */
    0x49, 0x89, 0xe7,                         /* mov %rsp,%r15 */
    0x48, 0x89, 0xe7,                         /* mov %rsp,%rdi */
    0xb9, 0x26, 0x00, 0x00, 0x00,             /* mov $0x26,%ecx */
    0x31, 0xc0,                               /* xor %eax,%eax */
    0xf3, 0x48, 0xab,                         /* rep stos %rax,%es:(%rdi) */
    0x49, 0x89, 0x97, 0x28, 0x01, 0x00, 0x00, /* mov %rdx,0x128(%r15) */
    0x6a, 0x00,                               /* push $0x0 */
    0x6a, 0x00,                               /* push $0x0 */
    0x6a, 0x00,                               /* push $0x0 */
    0x6a, 0x01,                               /* push $0x1 */
    0x48, 0x89, 0xe6,                         /* mov %rsp,%rsi */
    0x31, 0xd2,                               /* xor %edx,%edx */
    0x41, 0xba, 0x08, 0x00, 0x00, 0x00,       /* mov $0x8,%r10d */
    0xbf, 0x0d, 0x00, 0x00, 0x00,             /* mov $0xd,%edi */
    0xb8, 0x0d, 0x00, 0x00, 0x00,             /* mov $0xd,%eax */
    0x0f, 0x05,                               /* syscall */
    0x83, 0xff, 0x19,                         /* cmp $0x19,%edi */
    0xbf, 0x19, 0x00, 0x00, 0x00,             /* mov $0x19,%edi */
    0x75, 0xef,                               /* jne 3f <_start+0x3f> */
    0x48, 0x83, 0xc4, 0x20,                   /* add $0x20,%rsp */
};
static const unsigned char given[] = {
    /* count */
    0x49, 0x8b, 0x87, 0x28, 0x01, 0x00, 0x00, /* mov 0x128(%r15),%rax */
    0x8b, 0x00,                               /* mov (%rax),%eax */
    0x83, 0xe8, 0x01,                         /* sub $0x1,%eax */
    0x83, 0xd0, 0x00,                         /* adc $0x0,%eax */
    0xc3,                                     /* ret */
    /* argument */
    0x4d, 0x8b, 0x87, 0x28, 0x01, 0x00, 0x00, /* mov 0x128(%r15),%r8 */
    0x41, 0x8b, 0x00,                         /* mov (%r8),%eax */
    0x83, 0xe8, 0x01,                         /* sub $0x1,%eax */
    0x83, 0xd0, 0x00,                         /* adc $0x0,%eax */
    0x48, 0x39, 0xc7,                         /* cmp %rax,%rdi */
    0x73, 0x42,                               /* jae 67 <argument+0x57> */
    0x4d, 0x8b, 0x44, 0xf8, 0x10,             /* mov 0x10(%r8,%rdi,8),%r8 */
    0x31, 0xc0,                               /* xor %eax,%eax */
    0x41, 0x80, 0x3c, 0x00, 0x00,             /* cmpb $0x0,(%r8,%rax,1) */
    0x74, 0x13,                               /* je 46 <argument+0x36> */
    0xff, 0xc0,                               /* inc %eax */
    0x3d, 0x00, 0x00, 0x01, 0x00,             /* cmp $0x10000,%eax */
    0x76, 0xf0,                               /* jbe 2c <argument+0x1c> */
    0xb8, 0x03, 0x00, 0x00, 0x00,             /* mov $0x3,%eax */
    0x48, 0xc1, 0xe0, 0x20,                   /* shl $0x20,%rax */
    0xc3,                                     /* ret */
    0x48, 0x39, 0xd0,                         /* cmp %rdx,%rax */
    0x77, 0x0f,                               /* ja 5a <argument+0x4a> */
    0x89, 0xc1,                               /* mov %eax,%ecx */
    0xff, 0xc9,                               /* dec %ecx */
    0x78, 0x1f,                               /* js 70 <argument+0x60> */
    0x41, 0x8a, 0x14, 0x08,                   /* mov (%r8,%rcx,1),%dl */
    0x88, 0x14, 0x0e,                         /* mov %dl,(%rsi,%rcx,1) */
    0xeb, 0xf3,                               /* jmp 4d <argument+0x3d> */
    0xb9, 0x02, 0x00, 0x00, 0x00,             /* mov $0x2,%ecx */
    0x48, 0xc1, 0xe1, 0x20,                   /* shl $0x20,%rcx */
    0x48, 0x09, 0xc8,                         /* or %rcx,%rax */
    0xc3,                                     /* ret */
    0xb8, 0x01, 0x00, 0x00, 0x00,             /* mov $0x1,%eax */
    0x48, 0xc1, 0xe0, 0x20,                   /* shl $0x20,%rax */
    0xc3,                                     /* ret */
};
static const unsigned char files[] = {
    /* read_file: one of the flags of openat, in r10, tells the two apart */
    0x41, 0xba, 0x00, 0x09, 0x0a, 0x00, /* mov $0xa0900,%r10d */
    0xeb, 0x06,                         /* jmp e <createfile+0x6> */
    /* create_file */
    0x41, 0xba, 0xc1, 0x09, 0x0a, 0x00,       /* mov $0xa09c1,%r10d */
    0x49, 0x89, 0xd0,                         /* mov %rdx,%r8 */
    0x49, 0x89, 0xc9,                         /* mov %rcx,%r9 */
    0x48, 0x81, 0xec, 0x08, 0x01, 0x00, 0x00, /* sub $0x108,%rsp */
    0x48, 0x8d, 0x4e, 0xff,                   /* lea -0x1(%rsi),%rcx */
    0x48, 0x81, 0xf9, 0xfe, 0x00, 0x00, 0x00, /* cmp $0xfe,%rcx */
    0x0f, 0x87, 0x47, 0x01, 0x00, 0x00,       /* ja 173 <invalid> */
    0x31, 0xc9,                               /* xor %ecx,%ecx */
    0x8a, 0x04, 0x0f,                         /* mov (%rdi,%rcx,1),%al */
    0x84, 0xc0,                               /* test %al,%al */
    0x0f, 0x84, 0x3a, 0x01, 0x00, 0x00,       /* je 173 <invalid> */
    0x3c, 0x2f,                               /* cmp $0x2f,%al */
    0x0f, 0x84, 0x32, 0x01, 0x00, 0x00,       /* je 173 <invalid> */
    0x88, 0x04, 0x0c,                         /* mov %al,(%rsp,%rcx,1) */
    0xff, 0xc1,                               /* inc %ecx */
    0x39, 0xf1,                               /* cmp %esi,%ecx */
    0x75, 0xe4,                               /* jne 2e <createfile+0x26> */
    0xc6, 0x04, 0x0c, 0x00,                   /* movb $0x0,(%rsp,%rcx,1) */
    0x80, 0x3c, 0x24, 0x2e,                   /* cmpb $0x2e,(%rsp) */
    0x75, 0x1d,                               /* jne 71 <createfile+0x69> */
    0x80, 0x7c, 0x24, 0x01, 0x00,             /* cmpb $0x0,0x1(%rsp) */
    0x0f, 0x84, 0x14, 0x01, 0x00, 0x00,       /* je 173 <invalid> */
    0x80, 0x7c, 0x24, 0x01, 0x2e,             /* cmpb $0x2e,0x1(%rsp) */
    0x75, 0x0b,                               /* jne 71 <createfile+0x69> */
    0x80, 0x7c, 0x24, 0x02, 0x00,             /* cmpb $0x0,0x2(%rsp) */
    0x0f, 0x84, 0x02, 0x01, 0x00, 0x00,       /* je 173 <invalid> */
    0x44, 0x89, 0xd2,                         /* mov %r10d,%edx */
    0xbf, 0x9c, 0xff, 0xff, 0xff,             /* mov $0xffffff9c,%edi */
    0x48, 0x89, 0xe6,                         /* mov %rsp,%rsi */
    0x41, 0xba, 0xb6, 0x01, 0x00, 0x00,       /* mov $0x1b6,%r10d */
    0xb8, 0x01, 0x01, 0x00, 0x00,             /* mov $0x101,%eax */
    0x0f, 0x05,                               /* syscall */
    0x48, 0x83, 0xf8, 0xfc,                   /* cmp $0xfffffffffffffffc,%rax */
    0x74, 0xf3,                               /* je 82 <createfile+0x7a> */
    0x89, 0xc7,                               /* mov %eax,%edi */
    0x85, 0xc0,                               /* test %eax,%eax */
    0x0f, 0x88, 0xaf, 0x00, 0x00, 0x00,       /* js 148 <unopened> */
    0x45, 0x31, 0xd2,                         /* xor %r10d,%r10d */
    0xf6, 0xc2, 0x01,                         /* test $0x1,%dl */
    0x75, 0x47,                               /* jne e8 <write> */
    0xb8, 0x05, 0x00, 0x00, 0x00,             /* mov $0x5,%eax */
    0x0f, 0x05,                               /* syscall */
    0x85, 0xc0,                               /* test %eax,%eax */
    0x75, 0x74,                               /* jne 120 <failed> */
    0x8b, 0x44, 0x24, 0x18,                   /* mov 0x18(%rsp),%eax */
    0x25, 0x00, 0xf0, 0x00, 0x00,             /* and $0xf000,%eax */
    0x3d, 0x00, 0x80, 0x00, 0x00,             /* cmp $0x8000,%eax */
    0x75, 0x5c,                               /* jne 118 <refused> */
    0x4b, 0x8d, 0x34, 0x10,                   /* lea (%r8,%r10,1),%rsi */
    0x4c, 0x89, 0xca,                         /* mov %r9,%rdx */
    0x4c, 0x29, 0xd2,                         /* sub %r10,%rdx */
    0x75, 0x05,                               /* jne cd <read+0x11> */
    0x48, 0x89, 0xe6,                         /* mov %rsp,%rsi */
    0xff, 0xc2,                               /* inc %edx */
    0x31, 0xc0,                               /* xor %eax,%eax */
    0x0f, 0x05,                               /* syscall */
    0x48, 0x83, 0xf8, 0xfc,                   /* cmp $0xfffffffffffffffc,%rax */
    0x74, 0xf6,                               /* je cd <read+0x11> */
    0x48, 0x85, 0xc0,                         /* test %rax,%rax */
    0x78, 0x44,                               /* js 120 <failed> */
    0x74, 0x2d,                               /* je 10b <done> */
    0x4d, 0x39, 0xca,                         /* cmp %r9,%r10 */
    0x74, 0x2d,                               /* je 110 <small> */
    0x49, 0x01, 0xc2,                         /* add %rax,%r10 */
    0xeb, 0xd4,                               /* jmp bc <read> */
    0x4b, 0x8d, 0x34, 0x10,                   /* lea (%r8,%r10,1),%rsi */
    0x4c, 0x89, 0xca,                         /* mov %r9,%rdx */
    0x4c, 0x29, 0xd2,                         /* sub %r10,%rdx */
    0x74, 0x17,                               /* je 10b <done> */
    0xb8, 0x01, 0x00, 0x00, 0x00,             /* mov $0x1,%eax */
    0x0f, 0x05,                               /* syscall */
    0x48, 0x83, 0xf8, 0xfc,                   /* cmp $0xfffffffffffffffc,%rax */
    0x74, 0xf3,                               /* je f4 <write+0xc> */
    0x48, 0x85, 0xc0,                         /* test %rax,%rax */
    0x7e, 0x1a,                               /* jle 120 <failed> */
    0x49, 0x01, 0xc2,                         /* add %rax,%r10 */
    0xeb, 0xdd,                               /* jmp e8 <write> */
    0x45, 0x31, 0xc0,                         /* xor %r8d,%r8d */
    0xeb, 0x16,                               /* jmp 126 <close> */
    0x41, 0xb8, 0x02, 0x00, 0x00, 0x00,       /* mov $0x2,%r8d */
    0xeb, 0x0e,                               /* jmp 126 <close> */
    0x41, 0xb8, 0x06, 0x00, 0x00, 0x00,       /* mov $0x6,%r8d */
    0xeb, 0x06,                               /* jmp 126 <close> */
    0x41, 0xb8, 0x07, 0x00, 0x00, 0x00,       /* mov $0x7,%r8d */
    0xb8, 0x03, 0x00, 0x00, 0x00,             /* mov $0x3,%eax */
    0x0f, 0x05,                               /* syscall */
    0x85, 0xc0,                               /* test %eax,%eax */
    0x74, 0x0b,                               /* je 13c <close+0x16> */
    0x45, 0x85, 0xc0,                         /* test %r8d,%r8d */
    0x75, 0x06,                               /* jne 13c <close+0x16> */
    0x41, 0xb8, 0x08, 0x00, 0x00, 0x00,       /* mov $0x8,%r8d */
    0x4c, 0x89, 0xc0,                         /* mov %r8,%rax */
    0x48, 0xc1, 0xe0, 0x20,                   /* shl $0x20,%rax */
    0x4c, 0x09, 0xd0,                         /* or %r10,%rax */
    0xeb, 0x34,                               /* jmp 17c <out> */
    0x45, 0x31, 0xd2,                         /* xor %r10d,%r10d */
    0x41, 0xb8, 0x01, 0x00, 0x00, 0x00,       /* mov $0x1,%r8d */
    0x83, 0xf8, 0xfe,                         /* cmp $0xfffffffe,%eax */
    0x74, 0xe6,                               /* je 13c <close+0x16> */
    0x41, 0xb8, 0x05, 0x00, 0x00, 0x00,       /* mov $0x5,%r8d */
    0x83, 0xf8, 0xef,                         /* cmp $0xffffffef,%eax */
    0x74, 0xdb,                               /* je 13c <close+0x16> */
    0x41, 0xff, 0xc0,                         /* inc %r8d */
    0x83, 0xf8, 0xd8,                         /* cmp $0xffffffd8,%eax */
    0x74, 0xd3,                               /* je 13c <close+0x16> */
    0x83, 0xf8, 0xfa,                         /* cmp $0xfffffffa,%eax */
    0x74, 0xce,                               /* je 13c <close+0x16> */
    0x41, 0xff, 0xc0,                         /* inc %r8d */
    0xeb, 0xc9,                               /* jmp 13c <close+0x16> */
    0xb8, 0x04, 0x00, 0x00, 0x00,             /* mov $0x4,%eax */
    0x48, 0xc1, 0xe0, 0x20,                   /* shl $0x20,%rax */
    0x48, 0x81, 0xc4, 0x08, 0x01, 0x00, 0x00, /* add $0x108,%rsp */
    0xc3,                                     /* ret */
};
/* Where the part of the runtime in host.c that is used begins: at its call of
   main. */
enum { SKIPPED = 0x40, MOVED = sizeof begins - SKIPPED };
/* The two constants of the entry that are the length of the state, in bytes and
   in words, and what they are with sockets. */
enum { STATE_BYTES = 12, STATE_WORDS = 23, LONG_STATE = 304 + 8 * SOCKETS };
_Static_assert(LONG_STATE == 0x330, "the state that network.c knows");
void x64_access_runtime(bool with_files, bool with_network, Runtime64 *r,
                        unsigned char to[ACCESS_RUNTIME]) {
  const Runtime64 *host = &x64_memory_host_runtime;
  uint32_t n = sizeof begins;
  memcpy(to, begins, n);
  memcpy(to + n, host->bytes + SKIPPED, host->size - SKIPPED);
  n += host->size - SKIPPED;
  *r = *host;
  r->bytes = to;
  r->main += MOVED;
  r->mode += MOVED;
  r->status += MOVED;
  r->stream += MOVED;
  for (unsigned k = 0; k < ROUTINES; k++)
    r->routine[k] += r->routine[k] ? MOVED : 0;
  if (with_network) {
    const Runtime64 *part = &x64_network_part;
    to[STATE_BYTES] = LONG_STATE & 0xff;
    to[STATE_BYTES + 1] = LONG_STATE >> 8;
    to[STATE_WORDS] = LONG_STATE / 8;
    memcpy(to + n, part->bytes, part->size);
    for (unsigned k = 0; k < ROUTINES; k++)
      if (part->routine[k] || k == ROUTINE_LEAVE)
        r->routine[k] = n + part->routine[k];
    n += part->size;
  }
  memcpy(to + n, given, sizeof given);
  r->routine[ROUTINE_COUNT] = n;
  r->routine[ROUTINE_ARGUMENT] = n + 0x10;
  n += sizeof given;
  if (with_files) {
    memcpy(to + n, files, sizeof files);
    r->routine[ROUTINE_READ_FILE] = n;
    r->routine[ROUTINE_CREATE_FILE] = n + 0x08;
    n += sizeof files;
  }
  r->size = n;
}
_Static_assert(sizeof begins + 1082 - SKIPPED + NETWORK_PART + sizeof given +
                       sizeof files ==
                   ACCESS_RUNTIME,
               "the room for a runtime");
