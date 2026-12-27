/* The mappings that a program for macOS on ARM64 keeps for its next request,
   and those of a library: what `map` and `unmap` of runtime.c lead to.

   A mapping of up to 256 KiB is made as large as its class, a power of two from
   16 KiB, the page of the system, of which there are five. At its release it
   goes on the list of its class, by its first 8 bytes, unless that has 256 KiB
   already: 16 mappings of the first class and one of the last, at most 1,280
   KiB in all. The next request of that class takes the newest one and clears
   what it asked for. What is larger goes to the system both ways.

   The lists are in a page behind the arena, which is made and given back with
   it: 5 addresses at 0x410000 of the arena and 5 counts of 4 bytes at 0x410040.
   The runtime asks for the arena while the first word of its state is 0, and
   returns it last. Then everything on the lists goes first.

   In a library a mapping that the system does not take back is left, and errno
   stays that of the caller. A program stops there at an undefined instruction.

   The words come from host_source.c, which no build compiles. The name of each
   routine there stands before its first word.
   No witness reads these words. They are part of what is trusted, and the check
   of the object knows them by their digest. */
#include "backend/native/arm64/arm64.h"
static const uint32_t kept[] = {
    /* map */
    0xa9bf7bfd, /* 0: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* 4: mov x29, sp */
    0xf9400309, /* 8: ldr x9, [x24] */
    0xb4000389, /* c: cbz x9, 0x7c */
    0xd1000428, /* 10: sub x8, x1, #0x1 */
    0xd352fd0a, /* 14: lsr x10, x8, #18 */
    0xb50003ca, /* 18: cbnz x10, 0x90 */
    0xd34efd08, /* 1c: lsr x8, x8, #14 */
    0xdac01108, /* 20: clz x8, x8 */
    0x5280080a, /* 24: mov w10, #0x40 */
    0xcb080148, /* 28: sub x8, x10, x8 */
    0x91504129, /* 2c: add x9, x9, #0x410, lsl #12 */
    0xf8687920, /* 30: ldr x0, [x9, x8, lsl #3] */
    0xb40002a0, /* 34: cbz x0, 0x88 */
    0xf940000a, /* 38: ldr x10, [x0] */
    0xf828792a, /* 3c: str x10, [x9, x8, lsl #3] */
    0xf9400309, /* 40: ldr x9, [x24] */
    0x8b080928, /* 44: add x8, x9, x8, lsl #2 */
    0x52800809, /* 48: mov w9, #0x40 */
    0x72a00829, /* 4c: movk w9, #0x41, lsl #16 */
    0xb869690a, /* 50: ldr w10, [x8, x9] */
    0x5100054a, /* 54: sub w10, w10, #0x1 */
    0xb829690a, /* 58: str w10, [x8, x9] */
    0x8b010008, /* 5c: add x8, x0, x1 */
    0xaa0003e9, /* 60: mov x9, x0 */
    0xa9007d3f, /* 64: stp xzr, xzr, [x9] */
    0xa9017d3f, /* 68: stp xzr, xzr, [x9, #0x10] */
    0x91008129, /* 6c: add x9, x9, #0x20 */
    0xeb08013f, /* 70: cmp x9, x8 */
    0x54ffff83, /* 74: b.lo 0x64 */
    0x1400000c, /* 78: b 0xa8 */
    0x52880001, /* 7c: mov w1, #0x4000 */
    0x72a00821, /* 80: movk w1, #0x41, lsl #16 */
    0x14000003, /* 84: b 0x90 */
    0x52880009, /* 88: mov w9, #0x4000 */
    0x9ac82121, /* 8c: lsl x1, x9, x8 */
    0xd2800000, /* 90: mov x0, #0x0 */
    0x52800062, /* 94: mov w2, #0x3 */
    0x52820043, /* 98: mov w3, #0x1002 */
    0x12800004, /* 9c: mov w4, #-0x1 */
    0xd2800005, /* a0: mov x5, #0x0 */
    0x94000000, /* a4: bl _mmap */
    0xa8c17bfd, /* a8: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* ac: ret */
    /* unmap */
    0xa9bb67fa, /* b0: stp x26, x25, [sp, #-0x50]! */
    0xa9015ff8, /* b4: stp x24, x23, [sp, #0x10] */
    0xa90257f6, /* b8: stp x22, x21, [sp, #0x20] */
    0xa9034ff4, /* bc: stp x20, x19, [sp, #0x30] */
    0xa9047bfd, /* c0: stp x29, x30, [sp, #0x40] */
    0x910103fd, /* c4: add x29, sp, #0x40 */
    0xaa0003f3, /* c8: mov x19, x0 */
    0xf9400309, /* cc: ldr x9, [x24] */
    0xeb00013f, /* d0: cmp x9, x0 */
    0x540003a0, /* d4: b.eq 0x148 */
    0xaa0103f4, /* d8: mov x20, x1 */
    0xd1000428, /* dc: sub x8, x1, #0x1 */
    0xd34efd08, /* e0: lsr x8, x8, #14 */
    0xdac0110a, /* e4: clz x10, x8 */
    0x7100f15f, /* e8: cmp w10, #0x3c */
    0x540005c3, /* ec: b.lo 0x1a4 */
    0x52800808, /* f0: mov w8, #0x40 */
    0x4b0a0108, /* f4: sub w8, w8, w10 */
    0x8b284929, /* f8: add x9, x9, w8, uxtw #2 */
    0x5280080b, /* fc: mov w11, #0x40 */
    0x72a0082b, /* 100: movk w11, #0x41, lsl #16 */
    0xb86b692c, /* 104: ldr w12, [x9, x11] */
    0x4b0a03ea, /* 108: neg w10, w10 */
    0x5280020d, /* 10c: mov w13, #0x10 */
    0x1aca25aa, /* 110: lsr w10, w13, w10 */
    0x6b0a019f, /* 114: cmp w12, w10 */
    0x54000422, /* 118: b.hs 0x19c */
    0x1100058a, /* 11c: add w10, w12, #0x1 */
    0xb82b692a, /* 120: str w10, [x9, x11] */
    0xf9400309, /* 124: ldr x9, [x24] */
    0x8b080d29, /* 128: add x9, x9, x8, lsl #3 */
    0x52a0082a, /* 12c: mov w10, #0x410000 */
    0xf86a6929, /* 130: ldr x9, [x9, x10] */
    0xf9000269, /* 134: str x9, [x19] */
    0xf9400309, /* 138: ldr x9, [x24] */
    0x8b080d28, /* 13c: add x8, x9, x8, lsl #3 */
    0xf82a6913, /* 140: str x19, [x8, x10] */
    0x1400001d, /* 144: b 0x1b8 */
    0xd2800016, /* 148: mov x22, #0x0 */
    0x52a00837, /* 14c: mov w23, #0x410000 */
    0x52880014, /* 150: mov w20, #0x4000 */
    0x72a00834, /* 154: movk w20, #0x41, lsl #16 */
    0x52880019, /* 158: mov w25, #0x4000 */
    0xf9400308, /* 15c: ldr x8, [x24] */
    0x8b160d08, /* 160: add x8, x8, x22, lsl #3 */
    0xf8776900, /* 164: ldr x0, [x8, x23] */
    0xb4000120, /* 168: cbz x0, 0x18c */
    0x9ad62335, /* 16c: lsl x21, x25, x22 */
    0xf940001a, /* 170: ldr x26, [x0] */
    0xaa1503e1, /* 174: mov x1, x21 */
    0x94000000, /* 178: bl _munmap */
    0x34000040, /* 17c: cbz w0, 0x184 */
    0x00000000, /* 180: udf #0x0 */
    0xaa1a03e0, /* 184: mov x0, x26 */
    0xb5ffff5a, /* 188: cbnz x26, 0x170 */
    0x910006d6, /* 18c: add x22, x22, #0x1 */
    0xf10016df, /* 190: cmp x22, #0x5 */
    0x54fffe41, /* 194: b.ne 0x15c */
    0x14000003, /* 198: b 0x1a4 */
    0x52880009, /* 19c: mov w9, #0x4000 */
    0x9ac82134, /* 1a0: lsl x20, x9, x8 */
    0xaa1303e0, /* 1a4: mov x0, x19 */
    0xaa1403e1, /* 1a8: mov x1, x20 */
    0x94000000, /* 1ac: bl _munmap */
    0x34000040, /* 1b0: cbz w0, 0x1b8 */
    0x00000000, /* 1b4: udf #0x0 */
    0xa9447bfd, /* 1b8: ldp x29, x30, [sp, #0x40] */
    0xa9434ff4, /* 1bc: ldp x20, x19, [sp, #0x30] */
    0xa94257f6, /* 1c0: ldp x22, x21, [sp, #0x20] */
    0xa9415ff8, /* 1c4: ldp x24, x23, [sp, #0x10] */
    0xa8c567fa, /* 1c8: ldp x26, x25, [sp], #0x50 */
    0xd65f03c0, /* 1cc: ret */
};
static const ArmJoint kept_joint[] = {
    {0xa4, EXTERNAL_MMAP},
    {0x178, EXTERNAL_MUNMAP},
    {0x1ac, EXTERNAL_MUNMAP},
};
const ArmPart arm64_kept = {kept, sizeof kept / 4, kept_joint,
                            sizeof kept_joint / sizeof *kept_joint};
static const uint32_t kept_library[] = {
    /* map */
    0xa9bd57f6, /* 0: stp x22, x21, [sp, #-0x30]! */
    0xa9014ff4, /* 4: stp x20, x19, [sp, #0x10] */
    0xa9027bfd, /* 8: stp x29, x30, [sp, #0x20] */
    0x910083fd, /* c: add x29, sp, #0x20 */
    0xf9400309, /* 10: ldr x9, [x24] */
    0xb40003a9, /* 14: cbz x9, 0x88 */
    0xaa0103f3, /* 18: mov x19, x1 */
    0xd1000428, /* 1c: sub x8, x1, #0x1 */
    0xd352fd0a, /* 20: lsr x10, x8, #18 */
    0xb50003ca, /* 24: cbnz x10, 0x9c */
    0xd34efd08, /* 28: lsr x8, x8, #14 */
    0xdac01108, /* 2c: clz x8, x8 */
    0x5280080a, /* 30: mov w10, #0x40 */
    0xcb080148, /* 34: sub x8, x10, x8 */
    0x91504129, /* 38: add x9, x9, #0x410, lsl #12 */
    0xf8687920, /* 3c: ldr x0, [x9, x8, lsl #3] */
    0xb40002a0, /* 40: cbz x0, 0x94 */
    0xf940000a, /* 44: ldr x10, [x0] */
    0xf828792a, /* 48: str x10, [x9, x8, lsl #3] */
    0xf9400309, /* 4c: ldr x9, [x24] */
    0x8b080928, /* 50: add x8, x9, x8, lsl #2 */
    0x52800809, /* 54: mov w9, #0x40 */
    0x72a00829, /* 58: movk w9, #0x41, lsl #16 */
    0xb869690a, /* 5c: ldr w10, [x8, x9] */
    0x5100054a, /* 60: sub w10, w10, #0x1 */
    0xb829690a, /* 64: str w10, [x8, x9] */
    0x8b130008, /* 68: add x8, x0, x19 */
    0xaa0003e9, /* 6c: mov x9, x0 */
    0xa9007d3f, /* 70: stp xzr, xzr, [x9] */
    0xa9017d3f, /* 74: stp xzr, xzr, [x9, #0x10] */
    0x91008129, /* 78: add x9, x9, #0x20 */
    0xeb08013f, /* 7c: cmp x9, x8 */
    0x54ffff83, /* 80: b.lo 0x70 */
    0x14000011, /* 84: b 0xc8 */
    0x52880013, /* 88: mov w19, #0x4000 */
    0x72a00833, /* 8c: movk w19, #0x41, lsl #16 */
    0x14000003, /* 90: b 0x9c */
    0x52880009, /* 94: mov w9, #0x4000 */
    0x9ac82133, /* 98: lsl x19, x9, x8 */
    0x94000000, /* 9c: bl ___error */
    0xaa0003f4, /* a0: mov x20, x0 */
    0xb9400015, /* a4: ldr w21, [x0] */
    0xd2800000, /* a8: mov x0, #0x0 */
    0xaa1303e1, /* ac: mov x1, x19 */
    0x52800062, /* b0: mov w2, #0x3 */
    0x52820043, /* b4: mov w3, #0x1002 */
    0x12800004, /* b8: mov w4, #-0x1 */
    0xd2800005, /* bc: mov x5, #0x0 */
    0x94000000, /* c0: bl _mmap */
    0xb9000295, /* c4: str w21, [x20] */
    0xa9427bfd, /* c8: ldp x29, x30, [sp, #0x20] */
    0xa9414ff4, /* cc: ldp x20, x19, [sp, #0x10] */
    0xa8c357f6, /* d0: ldp x22, x21, [sp], #0x30 */
    0xd65f03c0, /* d4: ret */
    /* unmap */
    0xa9ba6ffc, /* d8: stp x28, x27, [sp, #-0x60]! */
    0xa90167fa, /* dc: stp x26, x25, [sp, #0x10] */
    0xa9025ff8, /* e0: stp x24, x23, [sp, #0x20] */
    0xa90357f6, /* e4: stp x22, x21, [sp, #0x30] */
    0xa9044ff4, /* e8: stp x20, x19, [sp, #0x40] */
    0xa9057bfd, /* ec: stp x29, x30, [sp, #0x50] */
    0x910143fd, /* f0: add x29, sp, #0x50 */
    0xaa0103f5, /* f4: mov x21, x1 */
    0xaa0003f4, /* f8: mov x20, x0 */
    0x94000000, /* fc: bl ___error */
    0xaa0003f3, /* 100: mov x19, x0 */
    0xb9400017, /* 104: ldr w23, [x0] */
    0xf9400309, /* 108: ldr x9, [x24] */
    0xeb14013f, /* 10c: cmp x9, x20 */
    0x54000380, /* 110: b.eq 0x180 */
    0xd10006a8, /* 114: sub x8, x21, #0x1 */
    0xd34efd08, /* 118: lsr x8, x8, #14 */
    0xdac0110a, /* 11c: clz x10, x8 */
    0x7100f15f, /* 120: cmp w10, #0x3c */
    0x54000583, /* 124: b.lo 0x1d4 */
    0x52800808, /* 128: mov w8, #0x40 */
    0x4b0a0108, /* 12c: sub w8, w8, w10 */
    0x8b284929, /* 130: add x9, x9, w8, uxtw #2 */
    0x5280080b, /* 134: mov w11, #0x40 */
    0x72a0082b, /* 138: movk w11, #0x41, lsl #16 */
    0xb86b692c, /* 13c: ldr w12, [x9, x11] */
    0x4b0a03ea, /* 140: neg w10, w10 */
    0x5280020d, /* 144: mov w13, #0x10 */
    0x1aca25aa, /* 148: lsr w10, w13, w10 */
    0x6b0a019f, /* 14c: cmp w12, w10 */
    0x540003e2, /* 150: b.hs 0x1cc */
    0x1100058a, /* 154: add w10, w12, #0x1 */
    0xb82b692a, /* 158: str w10, [x9, x11] */
    0xf9400309, /* 15c: ldr x9, [x24] */
    0x8b080d29, /* 160: add x9, x9, x8, lsl #3 */
    0x52a0082a, /* 164: mov w10, #0x410000 */
    0xf86a6929, /* 168: ldr x9, [x9, x10] */
    0xf9000289, /* 16c: str x9, [x20] */
    0xf9400309, /* 170: ldr x9, [x24] */
    0x8b080d28, /* 174: add x8, x9, x8, lsl #3 */
    0xf82a6914, /* 178: str x20, [x8, x10] */
    0x14000019, /* 17c: b 0x1e0 */
    0xd2800019, /* 180: mov x25, #0x0 */
    0x52a0083a, /* 184: mov w26, #0x410000 */
    0x52880015, /* 188: mov w21, #0x4000 */
    0x72a00835, /* 18c: movk w21, #0x41, lsl #16 */
    0x5288001b, /* 190: mov w27, #0x4000 */
    0xf9400308, /* 194: ldr x8, [x24] */
    0x8b190d08, /* 198: add x8, x8, x25, lsl #3 */
    0xf87a6900, /* 19c: ldr x0, [x8, x26] */
    0xb40000e0, /* 1a0: cbz x0, 0x1bc */
    0x9ad92376, /* 1a4: lsl x22, x27, x25 */
    0xf940001c, /* 1a8: ldr x28, [x0] */
    0xaa1603e1, /* 1ac: mov x1, x22 */
    0x94000000, /* 1b0: bl _munmap */
    0xaa1c03e0, /* 1b4: mov x0, x28 */
    0xb5ffff9c, /* 1b8: cbnz x28, 0x1a8 */
    0x91000739, /* 1bc: add x25, x25, #0x1 */
    0xf100173f, /* 1c0: cmp x25, #0x5 */
    0x54fffe81, /* 1c4: b.ne 0x194 */
    0x14000003, /* 1c8: b 0x1d4 */
    0x52880009, /* 1cc: mov w9, #0x4000 */
    0x9ac82135, /* 1d0: lsl x21, x9, x8 */
    0xaa1403e0, /* 1d4: mov x0, x20 */
    0xaa1503e1, /* 1d8: mov x1, x21 */
    0x94000000, /* 1dc: bl _munmap */
    0xb9000277, /* 1e0: str w23, [x19] */
    0xa9457bfd, /* 1e4: ldp x29, x30, [sp, #0x50] */
    0xa9444ff4, /* 1e8: ldp x20, x19, [sp, #0x40] */
    0xa94357f6, /* 1ec: ldp x22, x21, [sp, #0x30] */
    0xa9425ff8, /* 1f0: ldp x24, x23, [sp, #0x20] */
    0xa94167fa, /* 1f4: ldp x26, x25, [sp, #0x10] */
    0xa8c66ffc, /* 1f8: ldp x28, x27, [sp], #0x60 */
    0xd65f03c0, /* 1fc: ret */
};
static const ArmJoint kept_library_joint[] = {
    {0x9c, EXTERNAL_ERRNO},   {0xc0, EXTERNAL_MMAP},    {0xfc, EXTERNAL_ERRNO},
    {0x1b0, EXTERNAL_MUNMAP}, {0x1dc, EXTERNAL_MUNMAP},
};
const ArmPart arm64_kept_library = {
    kept_library, sizeof kept_library / 4, kept_library_joint,
    sizeof kept_library_joint / sizeof *kept_library_joint};
