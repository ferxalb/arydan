/* The copy of many bytes, as every PUT_BYTES has it. With the address and the
   length of what is written in rdi and rsi, the place in it in rdx, and the
   address and the length of what is read in rcx and r8, it leaves 1 in rax and
   all bytes copied, or 0 and nothing written. It changes no other register
   than these, r9, xmm0 and the flags, all of which a call may change, and no
   word of the stack.

   Sixteen bytes and more go 16 at a time, and the last 16 once more as a whole,
   over what is there already. Fewer go as two halves that overlap: twice 8,
   twice 4, or the first, the last and the middle one of at most 3. So no byte
   outside of either slice is touched, and what is not a multiple of anything
   needs no loop. The two slices must not share a byte. What the witness has to
   compare it with is written down there as well. */
#include "backend/native/x64/x64.h"
const unsigned char x64_bulk[BULK_BYTES] = {
    0x31, 0xc0,                         /*     xor eax, eax */
    0x48, 0x29, 0xd6,                   /*     sub rsi, rdx */
    0x0f, 0x82, 0x82, 0x00, 0x00, 0x00, /*     jb end */
    0x4c, 0x39, 0xc6,                   /*     cmp rsi, r8 */
    0x72, 0x7d,                         /*     jb end */
    0x48, 0x01, 0xd7,                   /*     add rdi, rdx */
    0x49, 0x83, 0xf8, 0x10,             /*     cmp r8, 16 */
    0x72, 0x23,                         /*     jb below 16 */
    0x4d, 0x8d, 0x48, 0xf0,             /*     lea r9, [r8 - 16] */
    0x31, 0xd2,                         /*     xor edx, edx */
    0x0f, 0x10, 0x04, 0x11,             /* 1:  movups xmm0, [rcx + rdx] */
    0x0f, 0x11, 0x04, 0x17,             /*     movups [rdi + rdx], xmm0 */
    0x48, 0x83, 0xc2, 0x10,             /*     add rdx, 16 */
    0x4c, 0x39, 0xca,                   /*     cmp rdx, r9 */
    0x72, 0xef,                         /*     jb 1b */
    0x42, 0x0f, 0x10, 0x04, 0x09,       /*     movups xmm0, [rcx + r9] */
    0x42, 0x0f, 0x11, 0x04, 0x0f,       /*     movups [rdi + r9], xmm0 */
    0xeb, 0x4f,                         /*     jmp done */
    0x41, 0x83, 0xf8, 0x08,             /* below 16: cmp r8d, 8 */
    0x72, 0x12,                         /*     jb below 8 */
    0x48, 0x8b, 0x11,                   /*     mov rdx, [rcx] */
    0x4a, 0x8b, 0x74, 0x01, 0xf8,       /*     mov rsi, [rcx + r8 - 8] */
    0x48, 0x89, 0x17,                   /*     mov [rdi], rdx */
    0x4a, 0x89, 0x74, 0x07, 0xf8,       /*     mov [rdi + r8 - 8], rsi */
    0xeb, 0x37,                         /*     jmp done */
    0x41, 0x83, 0xf8, 0x04,             /* below 8: cmp r8d, 4 */
    0x72, 0x10,                         /*     jb below 4 */
    0x8b, 0x11,                         /*     mov edx, [rcx] */
    0x42, 0x8b, 0x74, 0x01, 0xfc,       /*     mov esi, [rcx + r8 - 4] */
    0x89, 0x17,                         /*     mov [rdi], edx */
    0x42, 0x89, 0x74, 0x07, 0xfc,       /*     mov [rdi + r8 - 4], esi */
    0xeb, 0x21,                         /*     jmp done */
    0x45, 0x85, 0xc0,                   /* below 4: test r8d, r8d */
    0x74, 0x1c,                         /*     je done */
    0x0f, 0xb6, 0x11,                   /*     movzx edx, byte [rcx] */
    0x42, 0x0f, 0xb6, 0x74, 0x01, 0xff, /*     movzx esi, byte [rcx + r8 - 1] */
    0x88, 0x17,                         /*     mov [rdi], dl */
    0x42, 0x88, 0x74, 0x07, 0xff,       /*     mov [rdi + r8 - 1], sil */
    0x41, 0xd1, 0xe8,                   /*     shr r8d, 1 */
    0x42, 0x0f, 0xb6, 0x14, 0x01,       /*     movzx edx, byte [rcx + r8] */
    0x42, 0x88, 0x14, 0x07,             /*     mov [rdi + r8], dl */
    0xff, 0xc0,                         /* done: inc eax */
};
