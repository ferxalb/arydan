/* What a runtime needs on macOS. The runtimes of this directory are written for
   the kernel of Linux. Here one of them is taken as it stands, and each place
   where it enters the kernel becomes a call of an adapter behind it, which asks
   libSystem instead. The call takes as many bytes as what it replaces, so every
   routine keeps its place and its contract, and there is one text of each.

   An adapter keeps the convention of the calls that it stands for: the
   arguments are where that kernel has them, rdi, rsi, rdx, r8, r9 and r10 are
   kept, rcx and r11 are not, and rax is the result or an error below 0 with the
   number that Linux gives it. One that has no such number is 5. libSystem gets
   a stack at a multiple of 16 and only documented functions are called. What
   differs between the systems is here and nowhere else:

     - read makes the call again after a signal, as the place where the runtime
       does so is taken by the call.
     - A file is opened with the flags of macOS, of which one bit of those that
       the runtime has chooses the set. fstat puts the mode where Linux has it.
     - A socket gets its two flags after it is made. If that fails it is closed.
     - macOS takes a connection from the queue before it looks for a descriptor,
       and drops it without one. So accept first makes one and closes it.
     - macOS says of a second connect that there is a connection where it was
       refused. So for one that has begun, which the place at r8 says, the
       adapter asks for the error of the socket.
     - mmap and munmap set errno. In a library that is the caller's, so both
       put back what it was, whatever they answer.
     - poll counts in milliseconds. The time is rounded up, and one above
       1000000 ends as if by a signal, after which the runtime looks again.

   An adapter uses at most 144 bytes of stack besides what libSystem does. Only
   the ones that a runtime reaches follow it, so a program asks for no function
   of the system that its operations do not need. No witness reads these bytes.
   They are part of what is trusted, and known by their digest. */
#include "backend/native/x64/x64.h"
#include <string.h>
static const unsigned char out_part[] = {
    0x48, 0x8d, 0x65, 0xd0, /* leaq -0x30(%rbp), %rsp */
    0x41, 0x5a,             /* popq %r10 */
    0x41, 0x59,             /* popq %r9 */
    0x41, 0x58,             /* popq %r8 */
    0x5a,                   /* popq %rdx */
    0x5e,                   /* popq %rsi */
    0x5f,                   /* popq %rdi */
    0x5d,                   /* popq %rbp */
    0xc3                    /* retq */
};
static const unsigned char error_part[] = {
    0x50,                                     /* pushq %rax */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* callq ___error */
    0x59,                                     /* popq %rcx */
    0x8b, 0x00,                               /* movl (%rax), %eax */
    0x48, 0x8d, 0x0d, 0x17, 0x00, 0x00, 0x00, /* leaq 0x17(%rip), %rcx */
    0x0f, 0xb6, 0x11,                         /* movzbl (%rcx), %edx */
    0x48, 0x83, 0xc1, 0x02,                   /* addq $0x2, %rcx */
    0x85, 0xd2,                               /* testl %edx, %edx */
    0x74, 0x04,                               /* je 1f */
    0x39, 0xd0,                               /* cmpl %edx, %eax */
    0x75, 0xf1,                               /* jne 10 */
    0x0f, 0xb6, 0x41, 0xff,                   /* movzbl -0x1(%rcx), %eax */
    0x48, 0xf7, 0xd8,                         /* negq %rax */
    0xc3,                                     /* retq */
    /* what macOS calls each error, and Linux. 0 ends it */
    2, 2, 4, 4, 6, 6, 12, 12, 17, 17, 23, 23, 24, 24, 32, 32, 35, 11, 36, 115,
    37, 114, 48, 98, 53, 103, 54, 104, 55, 105, 56, 106, 60, 110, 61, 111, 62,
    40, 0, 5};
static const unsigned char result_part[] = {
    0x48, 0x98,                         /* cltq */
    0x48, 0x83, 0xf8, 0xff,             /* cmpq $-0x1, %rax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00, /* jne out */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq error */
    0xe9, 0x00, 0x00, 0x00, 0x00        /* jmp out */
};
static const unsigned char exit_part[] = {
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq __exit */
    0x0f, 0x0b                    /* ud2 */
};
static const unsigned char write_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _write */
    0xe9, 0x02, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char read_part[] = {
    0x55,                               /* pushq %rbp */
    0x48, 0x89, 0xe5,                   /* movq %rsp, %rbp */
    0x57,                               /* pushq %rdi */
    0x56,                               /* pushq %rsi */
    0x52,                               /* pushq %rdx */
    0x41, 0x50,                         /* pushq %r8 */
    0x41, 0x51,                         /* pushq %r9 */
    0x41, 0x52,                         /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8,       /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,             /* andq $-0x10, %rsp */
    0x48, 0x8b, 0x7d, 0xf8,             /* movq -0x8(%rbp), %rdi */
    0x48, 0x8b, 0x75, 0xf0,             /* movq -0x10(%rbp), %rsi */
    0x48, 0x8b, 0x55, 0xe8,             /* movq -0x18(%rbp), %rdx */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _read */
    0x48, 0x83, 0xf8, 0xff,             /* cmpq $-0x1, %rax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00, /* jne out */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq error */
    0x48, 0x83, 0xf8, 0xfc,             /* cmpq $-0x4, %rax */
    0x74, 0xda,                         /* je 16 */
    0xe9, 0x00, 0x00, 0x00, 0x00        /* jmp out */
};
static const unsigned char signal_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _sigaction */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char map_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq ___error */
    0x48, 0x89, 0x45, 0xc8,       /* movq %rax, -0x38(%rbp) */
    0x8b, 0x00,                   /* movl (%rax), %eax */
    0x89, 0x45, 0xc0,             /* movl %eax, -0x40(%rbp) */
    0x48, 0x8b, 0x7d, 0xf8,       /* movq -0x8(%rbp), %rdi */
    0x48, 0x8b, 0x75, 0xf0,       /* movq -0x10(%rbp), %rsi */
    0x48, 0x8b, 0x55, 0xe8,       /* movq -0x18(%rbp), %rdx */
    0xb9, 0x02, 0x10, 0x00, 0x00, /* movl $0x1002, %ecx */
    0x4c, 0x8b, 0x45, 0xe0,       /* movq -0x20(%rbp), %r8 */
    0x4c, 0x8b, 0x4d, 0xd8,       /* movq -0x28(%rbp), %r9 */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _mmap */
    0x48, 0x8b, 0x4d, 0xc8,       /* movq -0x38(%rbp), %rcx */
    0x8b, 0x55, 0xc0,             /* movl -0x40(%rbp), %edx */
    0x89, 0x11,                   /* movl %edx, (%rcx) */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp out */
};
static const unsigned char unmap_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq ___error */
    0x48, 0x89, 0x45, 0xc8,       /* movq %rax, -0x38(%rbp) */
    0x8b, 0x00,                   /* movl (%rax), %eax */
    0x89, 0x45, 0xc0,             /* movl %eax, -0x40(%rbp) */
    0x48, 0x8b, 0x7d, 0xf8,       /* movq -0x8(%rbp), %rdi */
    0x48, 0x8b, 0x75, 0xf0,       /* movq -0x10(%rbp), %rsi */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _munmap */
    0x48, 0x98,                   /* cltq */
    0x48, 0x8b, 0x4d, 0xc8,       /* movq -0x38(%rbp), %rcx */
    0x8b, 0x55, 0xc0,             /* movl -0x40(%rbp), %edx */
    0x89, 0x11,                   /* movl %edx, (%rcx) */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp out */
};
static const unsigned char close_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _close */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char argument_part[] = {
    0x4d, 0x8b, 0x40, 0x08,       /* movq 0x8(%r8), %r8 */
    0x4d, 0x8b, 0x44, 0xf8, 0x08, /* movq 0x8(%r8,%rdi,8), %r8 */
    0xc3                          /* retq */
};
static const unsigned char open_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xbe, 0x04, 0x01, 0x02, 0x01, /* movl $0x1020104, %esi */
    0xb8, 0x05, 0x0b, 0x02, 0x01, /* movl $0x1020b05, %eax */
    0xf6, 0xc2, 0x01,             /* testb $0x1, %dl */
    0x0f, 0x45, 0xf0,             /* cmovnel %eax, %esi */
    0x89, 0xf2,                   /* movl %esi, %edx */
    0x48, 0x8b, 0x75, 0xf0,       /* movq -0x10(%rbp), %rsi */
    0x44, 0x89, 0xd1,             /* movl %r10d, %ecx */
    0xbf, 0xfe, 0xff, 0xff, 0xff, /* movl $0xfffffffe, %edi */
    0x31, 0xc0,                   /* xorl %eax, %eax */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _openat */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char status_part[] = {
    0x55,                               /* pushq %rbp */
    0x48, 0x89, 0xe5,                   /* movq %rsp, %rbp */
    0x57,                               /* pushq %rdi */
    0x56,                               /* pushq %rsi */
    0x52,                               /* pushq %rdx */
    0x41, 0x50,                         /* pushq %r8 */
    0x41, 0x51,                         /* pushq %r9 */
    0x41, 0x52,                         /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8,       /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,             /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _fstat$INODE64 */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00, /* jne result */
    0x48, 0x8b, 0x75, 0xf0,             /* movq -0x10(%rbp), %rsi */
    0x0f, 0xb7, 0x4e, 0x04,             /* movzwl 0x4(%rsi), %ecx */
    0x89, 0x4e, 0x18,                   /* movl %ecx, 0x18(%rsi) */
    0xe9, 0x00, 0x00, 0x00, 0x00        /* jmp out */
};
static const unsigned char clock_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xbf, 0x06, 0x00, 0x00, 0x00, /* movl $0x6, %edi */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _clock_gettime */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char prepare_part[] = {
    0x48, 0x98,                         /* cltq */
    0x48, 0x89, 0x45, 0xc8,             /* movq %rax, -0x38(%rbp) */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x0f, 0x88, 0x00, 0x00, 0x00, 0x00, /* js result */
    0x89, 0xc7,                         /* movl %eax, %edi */
    0xbe, 0x02, 0x00, 0x00, 0x00,       /* movl $0x2, %esi */
    0xba, 0x01, 0x00, 0x00, 0x00,       /* movl $0x1, %edx */
    0x31, 0xc0,                         /* xorl %eax, %eax */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _fcntl */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x75, 0x21,                         /* jne 46 */
    0x8b, 0x7d, 0xc8,                   /* movl -0x38(%rbp), %edi */
    0xbe, 0x04, 0x00, 0x00, 0x00,       /* movl $0x4, %esi */
    0xba, 0x04, 0x00, 0x00, 0x00,       /* movl $0x4, %edx */
    0x31, 0xc0,                         /* xorl %eax, %eax */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _fcntl */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x75, 0x09,                         /* jne 46 */
    0x48, 0x8b, 0x45, 0xc8,             /* movq -0x38(%rbp), %rax */
    0xe9, 0x00, 0x00, 0x00, 0x00,       /* jmp out */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq error */
    0x8b, 0x7d, 0xc8,                   /* movl -0x38(%rbp), %edi */
    0x48, 0x89, 0x45, 0xc8,             /* movq %rax, -0x38(%rbp) */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _close */
    0x48, 0x8b, 0x45, 0xc8,             /* movq -0x38(%rbp), %rax */
    0xe9, 0x00, 0x00, 0x00, 0x00        /* jmp out */
};
static const unsigned char socket_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xbe, 0x01, 0x00, 0x00, 0x00, /* movl $0x1, %esi */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _socket */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp prepare */
};
static const unsigned char accept_part[] = {
    0x55,                               /* pushq %rbp */
    0x48, 0x89, 0xe5,                   /* movq %rsp, %rbp */
    0x57,                               /* pushq %rdi */
    0x56,                               /* pushq %rsi */
    0x52,                               /* pushq %rdx */
    0x41, 0x50,                         /* pushq %r8 */
    0x41, 0x51,                         /* pushq %r9 */
    0x41, 0x52,                         /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8,       /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,             /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _kqueue */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x0f, 0x88, 0x00, 0x00, 0x00, 0x00, /* js result */
    0x89, 0xc7,                         /* movl %eax, %edi */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _close */
    0x85, 0xc0,                         /* testl %eax, %eax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00, /* jne result */
    0x48, 0x8b, 0x7d, 0xf8,             /* movq -0x8(%rbp), %rdi */
    0x31, 0xf6,                         /* xorl %esi, %esi */
    0x31, 0xd2,                         /* xorl %edx, %edx */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* callq _accept */
    0xe9, 0x00, 0x00, 0x00, 0x00        /* jmp prepare */
};
static const unsigned char option_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xbe, 0xff, 0xff, 0x00, 0x00, /* movl $0xffff, %esi */
    0xba, 0x04, 0x00, 0x00, 0x00, /* movl $0x4, %edx */
    0x4c, 0x89, 0xd1,             /* movq %r10, %rcx */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _setsockopt */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char bind_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0x66, 0xc7, 0x06, 0x10, 0x02, /* movw $0x210, (%rsi) */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _bind */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char listen_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _listen */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char name_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _getsockname */
    0xe9, 0x00, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char connect_part[] = {
    0x55,                                     /* pushq %rbp */
    0x48, 0x89, 0xe5,                         /* movq %rsp, %rbp */
    0x57,                                     /* pushq %rdi */
    0x56,                                     /* pushq %rsi */
    0x52,                                     /* pushq %rdx */
    0x41, 0x50,                               /* pushq %r8 */
    0x41, 0x51,                               /* pushq %r9 */
    0x41, 0x52,                               /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8,             /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,                   /* andq $-0x10, %rsp */
    0x41, 0x83, 0x38, 0x00,                   /* cmpl $0x0, (%r8) */
    0x78, 0x0f,                               /* js 2b */
    0x66, 0xc7, 0x06, 0x10, 0x02,             /* movw $0x210, (%rsi) */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* callq _connect */
    0xe9, 0x00, 0x00, 0x00, 0x00,             /* jmp result */
    0x89, 0x7d, 0xc8,                         /* movl %edi, -0x38(%rbp) */
    0xc7, 0x45, 0xcc, 0x04, 0x00, 0x00, 0x00, /* movl $0x4, -0x34(%rbp) */
    0x48, 0x8d, 0x7d, 0xc8,                   /* leaq -0x38(%rbp), %rdi */
    0xbe, 0x01, 0x00, 0x00, 0x00,             /* movl $0x1, %esi */
    0x31, 0xd2,                               /* xorl %edx, %edx */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* callq _poll */
    0x85, 0xc0,                               /* testl %eax, %eax */
    0x48, 0xc7, 0xc0, 0x8d, 0xff, 0xff, 0xff, /* movq $-0x73, %rax */
    0x0f, 0x8e, 0x00, 0x00, 0x00, 0x00,       /* jle out */
    0x48, 0x8b, 0x7d, 0xf8,                   /* movq -0x8(%rbp), %rdi */
    0xbe, 0xff, 0xff, 0x00, 0x00,             /* movl $0xffff, %esi */
    0xba, 0x07, 0x10, 0x00, 0x00,             /* movl $0x1007, %edx */
    0x48, 0x8d, 0x4d, 0xc8,                   /* leaq -0x38(%rbp), %rcx */
    0x4c, 0x8d, 0x45, 0xc0,                   /* leaq -0x40(%rbp), %r8 */
    0xc7, 0x45, 0xc0, 0x04, 0x00, 0x00, 0x00, /* movl $0x4, -0x40(%rbp) */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* callq _getsockopt */
    0x85, 0xc0,                               /* testl %eax, %eax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00,       /* jne result */
    0x8b, 0x45, 0xc8,                         /* movl -0x38(%rbp), %eax */
    0x85, 0xc0,                               /* testl %eax, %eax */
    0x0f, 0x84, 0x00, 0x00, 0x00, 0x00,       /* je out */
    0xe8, 0x09, 0x00, 0x00, 0x00,             /* callq error */
    0xe9, 0x00, 0x00, 0x00, 0x00              /* jmp out */
};
static const unsigned char move_part[] = {
    0x55,                         /* pushq %rbp */
    0x48, 0x89, 0xe5,             /* movq %rsp, %rbp */
    0x57,                         /* pushq %rdi */
    0x56,                         /* pushq %rsi */
    0x52,                         /* pushq %rdx */
    0x41, 0x50,                   /* pushq %r8 */
    0x41, 0x51,                   /* pushq %r9 */
    0x41, 0x52,                   /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8, /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,       /* andq $-0x10, %rsp */
    0x45, 0x85, 0xd2,             /* testl %r10d, %r10d */
    0x75, 0x0a,                   /* jne 25 */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _read */
    0xe9, 0x02, 0x00, 0x00, 0x00, /* jmp result */
    0xe8, 0x00, 0x00, 0x00, 0x00, /* callq _write */
    0xe9, 0x02, 0x00, 0x00, 0x00  /* jmp result */
};
static const unsigned char wait_part[] = {
    0x55,                                     /* pushq %rbp */
    0x48, 0x89, 0xe5,                         /* movq %rsp, %rbp */
    0x57,                                     /* pushq %rdi */
    0x56,                                     /* pushq %rsi */
    0x52,                                     /* pushq %rdx */
    0x41, 0x50,                               /* pushq %r8 */
    0x41, 0x51,                               /* pushq %r9 */
    0x41, 0x52,                               /* pushq %r10 */
    0x48, 0x8d, 0x64, 0x24, 0xe8,             /* leaq -0x18(%rsp), %rsp */
    0x48, 0x83, 0xe4, 0xf0,                   /* andq $-0x10, %rsp */
    0x48, 0x69, 0x0a, 0xe8, 0x03, 0x00, 0x00, /* imulq $0x3e8, (%rdx), %rcx */
    0x48, 0x8b, 0x42, 0x08,                   /* movq 0x8(%rdx), %rax */
    0x48, 0x05, 0x3f, 0x42, 0x0f, 0x00,       /* addq $0xf423f, %rax */
    0x31, 0xd2,                               /* xorl %edx, %edx */
    0x41, 0xb8, 0x40, 0x42, 0x0f, 0x00,       /* movl $0xf4240, %r8d */
    0x49, 0xf7, 0xf0,                         /* divq %r8 */
    0x48, 0x01, 0xc8,                         /* addq %rcx, %rax */
    0x4c, 0x89, 0xc2,                         /* movq %r8, %rdx */
    0x4c, 0x39, 0xc0,                         /* cmpq %r8, %rax */
    0x48, 0x0f, 0x46, 0xd0,                   /* cmovbeq %rax, %rdx */
    0x48, 0x89, 0x45, 0xc8,                   /* movq %rax, -0x38(%rbp) */
    0xe8, 0x00, 0x00, 0x00, 0x00,             /* callq _poll */
    0x85, 0xc0,                               /* testl %eax, %eax */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00,       /* jne result */
    0x48, 0x81, 0x7d, 0xc8, 0x40, 0x42, 0x0f,
    0x00,                                     /* cmpq $0xf4240, -0x38(%rbp) */
    0x0f, 0x86, 0x00, 0x00, 0x00, 0x00,       /* jbe result */
    0x48, 0xc7, 0xc0, 0xfc, 0xff, 0xff, 0xff, /* movq $-0x4, %rax */
    0xe9, 0x00, 0x00, 0x00, 0x00              /* jmp out */
};
/* An adapter leads only to those before it. */
typedef enum {
  PART_OUT,
  PART_ERROR,
  PART_RESULT,
  PART_EXIT,
  PART_WRITE,
  PART_READ,
  PART_SIGNAL,
  PART_MAP,
  PART_UNMAP,
  PART_CLOSE,
  PART_ARGUMENT,
  PART_OPEN,
  PART_STATUS,
  PART_CLOCK,
  PART_PREPARE,
  PART_SOCKET,
  PART_ACCEPT,
  PART_OPTION,
  PART_BIND,
  PART_LISTEN,
  PART_NAME,
  PART_CONNECT,
  PART_MOVE,
  PART_WAIT,
  PARTS
} PartName;
static const struct {
  const unsigned char *bytes;
  uint32_t size;
} parts[PARTS] = {
    [PART_OUT] = {out_part, sizeof out_part},
    [PART_ERROR] = {error_part, sizeof error_part},
    [PART_RESULT] = {result_part, sizeof result_part},
    [PART_EXIT] = {exit_part, sizeof exit_part},
    [PART_WRITE] = {write_part, sizeof write_part},
    [PART_READ] = {read_part, sizeof read_part},
    [PART_SIGNAL] = {signal_part, sizeof signal_part},
    [PART_MAP] = {map_part, sizeof map_part},
    [PART_UNMAP] = {unmap_part, sizeof unmap_part},
    [PART_CLOSE] = {close_part, sizeof close_part},
    [PART_ARGUMENT] = {argument_part, sizeof argument_part},
    [PART_OPEN] = {open_part, sizeof open_part},
    [PART_STATUS] = {status_part, sizeof status_part},
    [PART_CLOCK] = {clock_part, sizeof clock_part},
    [PART_PREPARE] = {prepare_part, sizeof prepare_part},
    [PART_SOCKET] = {socket_part, sizeof socket_part},
    [PART_ACCEPT] = {accept_part, sizeof accept_part},
    [PART_OPTION] = {option_part, sizeof option_part},
    [PART_BIND] = {bind_part, sizeof bind_part},
    [PART_LISTEN] = {listen_part, sizeof listen_part},
    [PART_NAME] = {name_part, sizeof name_part},
    [PART_CONNECT] = {connect_part, sizeof connect_part},
    [PART_MOVE] = {move_part, sizeof move_part},
    [PART_WAIT] = {wait_part, sizeof wait_part},
};
/* The distances in them that depend on where another is, or on the system. */
enum { SYSTEM = PARTS };
static const struct {
  unsigned char part, at, to;
} joints[] = {
    {PART_ERROR, 2, SYSTEM + EXTERNAL_ERRNO},
    {PART_RESULT, 8, PART_OUT},
    {PART_RESULT, 13, PART_ERROR},
    {PART_RESULT, 18, PART_OUT},
    {PART_EXIT, 5, SYSTEM + EXTERNAL_EXIT},
    {PART_WRITE, 23, SYSTEM + EXTERNAL_WRITE},
    {PART_WRITE, 28, PART_RESULT},
    {PART_READ, 35, SYSTEM + EXTERNAL_READ},
    {PART_READ, 45, PART_OUT},
    {PART_READ, 50, PART_ERROR},
    {PART_READ, 61, PART_OUT},
    {PART_SIGNAL, 23, SYSTEM + EXTERNAL_SIGACTION},
    {PART_SIGNAL, 28, PART_RESULT},
    {PART_MAP, 23, SYSTEM + EXTERNAL_ERRNO},
    {PART_MAP, 62, SYSTEM + EXTERNAL_MMAP},
    {PART_MAP, 76, PART_OUT},
    {PART_UNMAP, 23, SYSTEM + EXTERNAL_ERRNO},
    {PART_UNMAP, 45, SYSTEM + EXTERNAL_MUNMAP},
    {PART_UNMAP, 61, PART_OUT},
    {PART_CLOSE, 23, SYSTEM + EXTERNAL_CLOSE},
    {PART_CLOSE, 28, PART_RESULT},
    {PART_OPEN, 55, SYSTEM + EXTERNAL_OPENAT},
    {PART_OPEN, 60, PART_RESULT},
    {PART_STATUS, 23, SYSTEM + EXTERNAL_FSTAT},
    {PART_STATUS, 31, PART_RESULT},
    {PART_STATUS, 47, PART_OUT},
    {PART_CLOCK, 28, SYSTEM + EXTERNAL_CLOCK},
    {PART_CLOCK, 33, PART_RESULT},
    {PART_PREPARE, 10, PART_RESULT},
    {PART_PREPARE, 29, SYSTEM + EXTERNAL_FCNTL},
    {PART_PREPARE, 53, SYSTEM + EXTERNAL_FCNTL},
    {PART_PREPARE, 66, PART_OUT},
    {PART_PREPARE, 71, PART_ERROR},
    {PART_PREPARE, 83, SYSTEM + EXTERNAL_CLOSE},
    {PART_PREPARE, 92, PART_OUT},
    {PART_SOCKET, 28, SYSTEM + EXTERNAL_SOCKET},
    {PART_SOCKET, 33, PART_PREPARE},
    {PART_ACCEPT, 23, SYSTEM + EXTERNAL_KQUEUE},
    {PART_ACCEPT, 31, PART_RESULT},
    {PART_ACCEPT, 38, SYSTEM + EXTERNAL_CLOSE},
    {PART_ACCEPT, 46, PART_RESULT},
    {PART_ACCEPT, 59, SYSTEM + EXTERNAL_ACCEPT},
    {PART_ACCEPT, 64, PART_PREPARE},
    {PART_OPTION, 36, SYSTEM + EXTERNAL_SETSOCKOPT},
    {PART_OPTION, 41, PART_RESULT},
    {PART_BIND, 28, SYSTEM + EXTERNAL_BIND},
    {PART_BIND, 33, PART_RESULT},
    {PART_LISTEN, 23, SYSTEM + EXTERNAL_LISTEN},
    {PART_LISTEN, 28, PART_RESULT},
    {PART_NAME, 23, SYSTEM + EXTERNAL_GETSOCKNAME},
    {PART_NAME, 28, PART_RESULT},
    {PART_CONNECT, 34, SYSTEM + EXTERNAL_CONNECT},
    {PART_CONNECT, 39, PART_RESULT},
    {PART_CONNECT, 65, SYSTEM + EXTERNAL_POLL},
    {PART_CONNECT, 80, PART_OUT},
    {PART_CONNECT, 114, SYSTEM + EXTERNAL_GETSOCKOPT},
    {PART_CONNECT, 122, PART_RESULT},
    {PART_CONNECT, 133, PART_OUT},
    {PART_CONNECT, 138, PART_ERROR},
    {PART_CONNECT, 143, PART_OUT},
    {PART_MOVE, 28, SYSTEM + EXTERNAL_READ},
    {PART_MOVE, 33, PART_RESULT},
    {PART_MOVE, 38, SYSTEM + EXTERNAL_WRITE},
    {PART_MOVE, 43, PART_RESULT},
    {PART_WAIT, 68, SYSTEM + EXTERNAL_POLL},
    {PART_WAIT, 76, PART_RESULT},
    {PART_WAIT, 90, PART_RESULT},
    {PART_WAIT, 102, PART_OUT},
};
/* What the runtimes have where they enter the kernel, and at the one place
   where the arguments lie elsewhere. */
static const struct {
  unsigned char n, bytes[9], part;
} places[] = {
    {7, {0xb8, 0x01, 0x00, 0, 0, 0x0f, 0x05}, PART_WRITE},
    {7, {0xb8, 0x03, 0x00, 0, 0, 0x0f, 0x05}, PART_CLOSE},
    {7, {0xb8, 0x05, 0x00, 0, 0, 0x0f, 0x05}, PART_STATUS},
    {7, {0xb8, 0x09, 0x00, 0, 0, 0x0f, 0x05}, PART_MAP},
    {7, {0xb8, 0x0b, 0x00, 0, 0, 0x0f, 0x05}, PART_UNMAP},
    {7, {0xb8, 0x0d, 0x00, 0, 0, 0x0f, 0x05}, PART_SIGNAL},
    {7, {0xb8, 0x29, 0x00, 0, 0, 0x0f, 0x05}, PART_SOCKET},
    {7, {0xb8, 0x2a, 0x00, 0, 0, 0x0f, 0x05}, PART_CONNECT},
    {7, {0xb8, 0x31, 0x00, 0, 0, 0x0f, 0x05}, PART_BIND},
    {7, {0xb8, 0x32, 0x00, 0, 0, 0x0f, 0x05}, PART_LISTEN},
    {7, {0xb8, 0x33, 0x00, 0, 0, 0x0f, 0x05}, PART_NAME},
    {7, {0xb8, 0x36, 0x00, 0, 0, 0x0f, 0x05}, PART_OPTION},
    {7, {0xb8, 0xe4, 0x00, 0, 0, 0x0f, 0x05}, PART_CLOCK},
    {7, {0xb8, 0xe7, 0x00, 0, 0, 0x0f, 0x05}, PART_EXIT},
    {7, {0xb8, 0x01, 0x01, 0, 0, 0x0f, 0x05}, PART_OPEN},
    {7, {0xb8, 0x0f, 0x01, 0, 0, 0x0f, 0x05}, PART_WAIT},
    {7, {0xb8, 0x20, 0x01, 0, 0, 0x0f, 0x05}, PART_ACCEPT},
    /* xor %eax,%eax, syscall, cmp $-4,%rax, je: the distance follows */
    {9, {0x31, 0xc0, 0x0f, 0x05, 0x48, 0x83, 0xf8, 0xfc, 0x74}, PART_READ},
    /* mov %r10d,%eax, syscall */
    {5, {0x44, 0x89, 0xd0, 0x0f, 0x05}, PART_MOVE},
    /* mov 0x10(%r8,%rdi,8),%r8 */
    {5, {0x4d, 0x8b, 0x44, 0xf8, 0x10}, PART_ARGUMENT}};
static uint32_t field(const unsigned char *at) {
  return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
         (uint32_t)at[3] << 24;
}
static void set_field(unsigned char *at, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    at[k] = (unsigned char)(v >> (8 * k));
}
/* The process starts with the count in rdi and the address of the arguments in
   rsi, which go where a runtime looks for the count. */
bool x64_darwin_entry(Code *c) {
  static const unsigned char pushes[] = {0x56, 0x57}; /* push %rsi, %rdi */
  if (!code_reserve(c, sizeof pushes, 0))
    return false;
  memcpy(c->text + c->size, pushes, sizeof pushes);
  c->size += sizeof pushes;
  return true;
}
bool x64_darwin(Code *c, uint32_t from) {
  enum { SITES = 32 };
  struct {
    uint32_t at;
    unsigned part;
  } site[SITES];
  const uint32_t to = c->size;
  unsigned sites = 0;
  bool used[PARTS] = {false};
  uint32_t start[PARTS] = {0}, room = 0;
  for (uint32_t at = from; at < to; at++)
    for (unsigned k = 0; k < sizeof places / sizeof *places; k++) {
      const uint32_t n = places[k].n;
      if (to - at < n + 1 || memcmp(c->text + at, places[k].bytes, n))
        continue;
      if (sites == SITES)
        return false;
      site[sites].at = at;
      site[sites++].part = places[k].part;
      used[places[k].part] = true;
      const uint32_t taken = n + (places[k].part == PART_READ);
      c->text[at] = 0xe8; /* call, and no operation in what is left */
      memset(c->text + at + 1, 0, 4);
      memset(c->text + at + 5, 0x90, taken - 5);
      at += taken - 1;
      break;
    }
  const unsigned count = sizeof joints / sizeof *joints;
  for (unsigned k = count; k-- > 0;)
    if (used[joints[k].part] && joints[k].to < SYSTEM)
      used[joints[k].to] = true;
  for (unsigned k = 0; k < PARTS; k++) {
    start[k] = to + room;
    room += used[k] ? parts[k].size : 0;
  }
  if (!code_reserve(c, room, count))
    return false;
  for (unsigned k = 0; k < PARTS; k++)
    if (used[k])
      memcpy(c->text + start[k], parts[k].bytes, parts[k].size);
  c->size = to + room;
  for (unsigned k = 0; k < sites; k++)
    set_field(c->text + site[k].at + 1,
              start[site[k].part] - (site[k].at + 1) - 4);
  for (unsigned k = 0; k < count; k++) {
    if (!used[joints[k].part])
      continue;
    const uint32_t at = start[joints[k].part] + joints[k].at;
    if (joints[k].to >= SYSTEM)
      c->links[c->nlinks++] =
          (Link){at, LINK_EXTERNAL((uint32_t)joints[k].to - SYSTEM)};
    else /* what the field has already is how far into the part it leads */
      set_field(c->text + at,
                start[joints[k].to] + field(c->text + at) - at - 4);
  }
  return true;
}
