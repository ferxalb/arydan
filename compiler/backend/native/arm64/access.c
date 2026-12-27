/* What the runtime for macOS on ARM64 has for arguments and files, behind the
   streams. What a caller may rely on is what x64/access.c says, with the slices
   and numbers in x0 to x3 and the result in x8. The entry that comes with them
   keeps the count and the address of the arguments, as the loader gave them, at
   0x140 and 0x148 of the state.

   `quiet` stands in for `ignore` of runtime.c in a program with files. The mode
   that `openat` takes behind the dots goes on the stack in this system. These
   routines use at most 368 bytes of stack besides what libSystem does.

   The words come from host_source.c, which no build compiles. The name of each
   routine there stands before its first word.
   No witness reads these words. They are part of what is trusted, and the check
   of the object knows them by their digest. */
#include "backend/native/arm64/arm64.h"
static const uint32_t arguments[] = {
    /* count */
    0xa9bf7bfd, /* 0: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 4: bl 0x18 */
    0xaa0003e8, /* 8: mov x8, x0 */
    0xa8c17bfd, /* c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 10: ret */
    0xd4200020, /* 14: brk #0x1 */
    /* count_body */
    0xb9414308, /* 18: ldr w8, [x24, #0x140] */
    0x71000508, /* 1c: subs w8, w8, #0x1 */
    0x1a8833e0, /* 20: csel w0, wzr, w8, lo */
    0xd65f03c0, /* 24: ret */
    /* argument */
    0xa9bf7bfd, /* 28: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 2c: bl 0x40 */
    0xaa0003e8, /* 30: mov x8, x0 */
    0xa8c17bfd, /* 34: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 38: ret */
    0xd4200020, /* 3c: brk #0x1 */
    /* argument_body */
    0xb9414309, /* 40: ldr w9, [x24, #0x140] */
    0x71000529, /* 44: subs w9, w9, #0x1 */
    0x1a8933e9, /* 48: csel w9, wzr, w9, lo */
    0xeb00013f, /* 4c: cmp x9, x0 */
    0x540001c9, /* 50: b.ls 0x88 */
    0xaa0003e8, /* 54: mov x8, x0 */
    0xd2800000, /* 58: mov x0, #0x0 */
    0xf940a709, /* 5c: ldr x9, [x24, #0x148] */
    0x8b080d28, /* 60: add x8, x9, x8, lsl #3 */
    0xf9400508, /* 64: ldr x8, [x8, #0x8] */
    0x320083e9, /* 68: mov w9, #0x10001 */
    0x3860690a, /* 6c: ldrb w10, [x8, x0] */
    0x3400010a, /* 70: cbz w10, 0x90 */
    0x91000400, /* 74: add x0, x0, #0x1 */
    0x6b09001f, /* 78: cmp w0, w9 */
    0x54ffff81, /* 7c: b.ne 0x6c */
    0xd2c00060, /* 80: mov x0, #0x300000000 */
    0xd65f03c0, /* 84: ret */
    0xd2c00020, /* 88: mov x0, #0x100000000 */
    0xd65f03c0, /* 8c: ret */
    0xeb02001f, /* 90: cmp x0, x2 */
    0x54000089, /* 94: b.ls 0xa4 */
    0xd2c00048, /* 98: mov x8, #0x200000000 */
    0x8b080000, /* 9c: add x0, x0, x8 */
    0xd65f03c0, /* a0: ret */
    0x340000e0, /* a4: cbz w0, 0xc0 */
    0xaa0003e9, /* a8: mov x9, x0 */
    0x3840150a, /* ac: ldrb w10, [x8], #0x1 */
    0x3800142a, /* b0: strb w10, [x1], #0x1 */
    0xf1000529, /* b4: subs x9, x9, #0x1 */
    0x54ffffa1, /* b8: b.ne 0xac */
    0xd65f03c0, /* bc: ret */
    0xd2800000, /* c0: mov x0, #0x0 */
    0xd65f03c0, /* c4: ret */
};
const ArmPart arm64_arguments = {arguments, sizeof arguments / 4, 0, 0};
static const uint32_t files[] = {
    /* quiet */
    0xd10083ff, /* 0: sub sp, sp, #0x20 */
    0xa9017bfd, /* 4: stp x29, x30, [sp, #0x10] */
    0x910043fd, /* 8: add x29, sp, #0x10 */
    0x52800028, /* c: mov w8, #0x1 */
    0xf90003e8, /* 10: str x8, [sp] */
    0xf90007ff, /* 14: str xzr, [sp, #0x8] */
    0x910003e1, /* 18: mov x1, sp */
    0x528001a0, /* 1c: mov w0, #0xd */
    0xd2800002, /* 20: mov x2, #0x0 */
    0x94000000, /* 24: bl _sigaction */
    0x910003e1, /* 28: mov x1, sp */
    0x52800320, /* 2c: mov w0, #0x19 */
    0xd2800002, /* 30: mov x2, #0x0 */
    0x94000000, /* 34: bl _sigaction */
    0xa9417bfd, /* 38: ldp x29, x30, [sp, #0x10] */
    0x910083ff, /* 3c: add sp, sp, #0x20 */
    0xd65f03c0, /* 40: ret */
    /* read_file */
    0xa9bf7bfd, /* 44: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 48: bl 0x5c */
    0xaa0003e8, /* 4c: mov x8, x0 */
    0xa8c17bfd, /* 50: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 54: ret */
    0xd4200020, /* 58: brk #0x1 */
    /* read_file_body */
    0xd10583ff, /* 5c: sub sp, sp, #0x160 */
    0xa91167fa, /* 60: stp x26, x25, [sp, #0x110] */
    0xa9125ff8, /* 64: stp x24, x23, [sp, #0x120] */
    0xa91357f6, /* 68: stp x22, x21, [sp, #0x130] */
    0xa9144ff4, /* 6c: stp x20, x19, [sp, #0x140] */
    0xa9157bfd, /* 70: stp x29, x30, [sp, #0x150] */
    0x910543fd, /* 74: add x29, sp, #0x150 */
    0xd1040028, /* 78: sub x8, x1, #0x100 */
    0xb103fd1f, /* 7c: cmn x8, #0xff */
    0x54000122, /* 80: b.hs 0xa4 */
    0xd2c00080, /* 84: mov x0, #0x400000000 */
    0xa9557bfd, /* 88: ldp x29, x30, [sp, #0x150] */
    0xa9544ff4, /* 8c: ldp x20, x19, [sp, #0x140] */
    0xa95357f6, /* 90: ldp x22, x21, [sp, #0x130] */
    0xa9525ff8, /* 94: ldp x24, x23, [sp, #0x120] */
    0xa95167fa, /* 98: ldp x26, x25, [sp, #0x110] */
    0x910583ff, /* 9c: add sp, sp, #0x160 */
    0xd65f03c0, /* a0: ret */
    0xaa0303f3, /* a4: mov x19, x3 */
    0xaa0203f4, /* a8: mov x20, x2 */
    0xd2800008, /* ac: mov x8, #0x0 */
    0x910043e9, /* b0: add x9, sp, #0x10 */
    0x3868680a, /* b4: ldrb w10, [x0, x8] */
    0x34fffe6a, /* b8: cbz w10, 0x84 */
    0x7100bd5f, /* bc: cmp w10, #0x2f */
    0x54fffe20, /* c0: b.eq 0x84 */
    0x3828692a, /* c4: strb w10, [x9, x8] */
    0x91000508, /* c8: add x8, x8, #0x1 */
    0xeb08003f, /* cc: cmp x1, x8 */
    0x54ffff21, /* d0: b.ne 0xb4 */
    0x910043e8, /* d4: add x8, sp, #0x10 */
    0x3821691f, /* d8: strb wzr, [x8, x1] */
    0x394043e8, /* dc: ldrb w8, [sp, #0x10] */
    0x7100b91f, /* e0: cmp w8, #0x2e */
    0x54000101, /* e4: b.ne 0x104 */
    0xf100043f, /* e8: cmp x1, #0x1 */
    0x54fffcc0, /* ec: b.eq 0x84 */
    0xf100083f, /* f0: cmp x1, #0x2 */
    0x54000081, /* f4: b.ne 0x104 */
    0x394047e8, /* f8: ldrb w8, [sp, #0x11] */
    0x7100b91f, /* fc: cmp w8, #0x2e */
    0x54fffc20, /* 100: b.eq 0x84 */
    0x528036d6, /* 104: mov w22, #0x1b6 */
    0xf90003f6, /* 108: str x22, [sp] */
    0x910043e1, /* 10c: add x1, sp, #0x10 */
    0x12800020, /* 110: mov w0, #-0x2 */
    0x52802082, /* 114: mov w2, #0x104 */
    0x72a02042, /* 118: movk w2, #0x102, lsl #16 */
    0x94000000, /* 11c: bl _openat */
    0x36f80220, /* 120: tbz w0, #0x1f, 0x164 */
    0x94000000, /* 124: bl ___error */
    0xb9400008, /* 128: ldr w8, [x0] */
    0x7100111f, /* 12c: cmp w8, #0x4 */
    0x54fffec0, /* 130: b.eq 0x108 */
    0x7100091f, /* 134: cmp w8, #0x2 */
    0x54000620, /* 138: b.eq 0x1fc */
    0xd2c000a9, /* 13c: mov x9, #0x500000000 */
    0x7100191f, /* 140: cmp w8, #0x6 */
    0x528007ca, /* 144: mov w10, #0x3e */
    0x7a4a1104, /* 148: ccmp w8, w10, #0x4, ne */
    0xd2c000ea, /* 14c: mov x10, #0x700000000 */
    0xd2c000cb, /* 150: mov x11, #0x600000000 */
    0x9a8a016a, /* 154: csel x10, x11, x10, eq */
    0x7100451f, /* 158: cmp w8, #0x11 */
    0x9a8a0120, /* 15c: csel x0, x9, x10, eq */
    0x17ffffca, /* 160: b 0x88 */
    0xaa0003f5, /* 164: mov x21, x0 */
    0x910043e1, /* 168: add x1, sp, #0x10 */
    0x94000000, /* 16c: bl _fstat */
    0xd2800016, /* 170: mov x22, #0x0 */
    0x79402be8, /* 174: ldrh w8, [sp, #0x14] */
    0x12140d09, /* 178: and w9, w8, #0xf000 */
    0x7140213f, /* 17c: cmp w9, #0x8, lsl #12 */
    0x528000c8, /* 180: mov w8, #0x6 */
    0x9a8803e8, /* 184: csel x8, xzr, x8, eq */
    0x7100001f, /* 188: cmp w0, #0x0 */
    0x528000ea, /* 18c: mov w10, #0x7 */
    0x9a8a0108, /* 190: csel x8, x8, x10, eq */
    0x35000380, /* 194: cbnz w0, 0x204 */
    0x7140213f, /* 198: cmp w9, #0x8, lsl #12 */
    0x54000341, /* 19c: b.ne 0x204 */
    0xd2800016, /* 1a0: mov x22, #0x0 */
    0x91003ff9, /* 1a4: add x25, sp, #0xf */
    0xaa0803f7, /* 1a8: mov x23, x8 */
    0xeb160268, /* 1ac: subs x8, x19, x22 */
    0x8b160289, /* 1b0: add x9, x20, x22 */
    0x9a890321, /* 1b4: csel x1, x25, x9, eq */
    0x9a9f1502, /* 1b8: csinc x2, x8, xzr, ne */
    0xaa1503e0, /* 1bc: mov x0, x21 */
    0x94000000, /* 1c0: bl _read */
    0xb4000220, /* 1c4: cbz x0, 0x208 */
    0xb7f800c0, /* 1c8: tbnz x0, #0x3f, 0x1e0 */
    0xeb16027f, /* 1cc: cmp x19, x22 */
    0x9a8003e8, /* 1d0: csel x8, xzr, x0, eq */
    0x8b160116, /* 1d4: add x22, x8, x22 */
    0x540000c1, /* 1d8: b.ne 0x1f0 */
    0x14000014, /* 1dc: b 0x22c */
    0x94000000, /* 1e0: bl ___error */
    0xb9400008, /* 1e4: ldr w8, [x0] */
    0x7100111f, /* 1e8: cmp w8, #0x4 */
    0x54000241, /* 1ec: b.ne 0x234 */
    0xd2800008, /* 1f0: mov x8, #0x0 */
    0xb4fffdb7, /* 1f4: cbz x23, 0x1a8 */
    0x14000004, /* 1f8: b 0x208 */
    0xd2c00020, /* 1fc: mov x0, #0x100000000 */
    0x17ffffa2, /* 200: b 0x88 */
    0xaa0803f7, /* 204: mov x23, x8 */
    0xaa1503e0, /* 208: mov x0, x21 */
    0x94000000, /* 20c: bl _close */
    0x7100001f, /* 210: cmp w0, #0x0 */
    0xfa401ae0, /* 214: ccmp x23, #0x0, #0x0, ne */
    0xd3607ee8, /* 218: lsl x8, x23, #32 */
    0xd2c00109, /* 21c: mov x9, #0x800000000 */
    0x9a891108, /* 220: csel x8, x8, x9, ne */
    0xaa160100, /* 224: orr x0, x8, x22 */
    0x17ffff98, /* 228: b 0x88 */
    0x52800057, /* 22c: mov w23, #0x2 */
    0x17fffff6, /* 230: b 0x208 */
    0x528000f7, /* 234: mov w23, #0x7 */
    0x17fffff4, /* 238: b 0x208 */
    /* create_file */
    0xa9bf7bfd, /* 23c: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 240: bl 0x254 */
    0xaa0003e8, /* 244: mov x8, x0 */
    0xa8c17bfd, /* 248: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 24c: ret */
    0xd4200020, /* 250: brk #0x1 */
    /* create_file_body */
    0xd10543ff, /* 254: sub sp, sp, #0x150 */
    0xa9116ffc, /* 258: stp x28, x27, [sp, #0x110] */
    0xa91257f6, /* 25c: stp x22, x21, [sp, #0x120] */
    0xa9134ff4, /* 260: stp x20, x19, [sp, #0x130] */
    0xa9147bfd, /* 264: stp x29, x30, [sp, #0x140] */
    0x910503fd, /* 268: add x29, sp, #0x140 */
    0xd1040028, /* 26c: sub x8, x1, #0x100 */
    0xb103fd1f, /* 270: cmn x8, #0xff */
    0x54000102, /* 274: b.hs 0x294 */
    0xd2c00080, /* 278: mov x0, #0x400000000 */
    0xa9547bfd, /* 27c: ldp x29, x30, [sp, #0x140] */
    0xa9534ff4, /* 280: ldp x20, x19, [sp, #0x130] */
    0xa95257f6, /* 284: ldp x22, x21, [sp, #0x120] */
    0xa9516ffc, /* 288: ldp x28, x27, [sp, #0x110] */
    0x910543ff, /* 28c: add sp, sp, #0x150 */
    0xd65f03c0, /* 290: ret */
    0xaa0303f3, /* 294: mov x19, x3 */
    0xaa0203f4, /* 298: mov x20, x2 */
    0xd2800008, /* 29c: mov x8, #0x0 */
    0x910043e9, /* 2a0: add x9, sp, #0x10 */
    0x3868680a, /* 2a4: ldrb w10, [x0, x8] */
    0x34fffe8a, /* 2a8: cbz w10, 0x278 */
    0x7100bd5f, /* 2ac: cmp w10, #0x2f */
    0x54fffe40, /* 2b0: b.eq 0x278 */
    0x3828692a, /* 2b4: strb w10, [x9, x8] */
    0x91000508, /* 2b8: add x8, x8, #0x1 */
    0xeb08003f, /* 2bc: cmp x1, x8 */
    0x54ffff21, /* 2c0: b.ne 0x2a4 */
    0x910043e8, /* 2c4: add x8, sp, #0x10 */
    0x3821691f, /* 2c8: strb wzr, [x8, x1] */
    0x394043e8, /* 2cc: ldrb w8, [sp, #0x10] */
    0x7100b91f, /* 2d0: cmp w8, #0x2e */
    0x54000101, /* 2d4: b.ne 0x2f4 */
    0xf100043f, /* 2d8: cmp x1, #0x1 */
    0x54fffce0, /* 2dc: b.eq 0x278 */
    0xf100083f, /* 2e0: cmp x1, #0x2 */
    0x54000081, /* 2e4: b.ne 0x2f4 */
    0x394047e8, /* 2e8: ldrb w8, [sp, #0x11] */
    0x7100b91f, /* 2ec: cmp w8, #0x2e */
    0x54fffc40, /* 2f0: b.eq 0x278 */
    0x528036d6, /* 2f4: mov w22, #0x1b6 */
    0xf90003f6, /* 2f8: str x22, [sp] */
    0x910043e1, /* 2fc: add x1, sp, #0x10 */
    0x12800020, /* 300: mov w0, #-0x2 */
    0x528160a2, /* 304: mov w2, #0xb05 */
    0x72a02042, /* 308: movk w2, #0x102, lsl #16 */
    0x94000000, /* 30c: bl _openat */
    0x36f80220, /* 310: tbz w0, #0x1f, 0x354 */
    0x94000000, /* 314: bl ___error */
    0xb9400008, /* 318: ldr w8, [x0] */
    0x7100111f, /* 31c: cmp w8, #0x4 */
    0x54fffec0, /* 320: b.eq 0x2f8 */
    0x7100091f, /* 324: cmp w8, #0x2 */
    0x54000400, /* 328: b.eq 0x3a8 */
    0xd2c000a9, /* 32c: mov x9, #0x500000000 */
    0x7100191f, /* 330: cmp w8, #0x6 */
    0x528007ca, /* 334: mov w10, #0x3e */
    0x7a4a1104, /* 338: ccmp w8, w10, #0x4, ne */
    0xd2c000ea, /* 33c: mov x10, #0x700000000 */
    0xd2c000cb, /* 340: mov x11, #0x600000000 */
    0x9a8a016a, /* 344: csel x10, x11, x10, eq */
    0x7100451f, /* 348: cmp w8, #0x11 */
    0x9a8a0120, /* 34c: csel x0, x9, x10, eq */
    0x17ffffcb, /* 350: b 0x27c */
    0xaa0003f5, /* 354: mov x21, x0 */
    0xb40002d3, /* 358: cbz x19, 0x3b0 */
    0xd2800016, /* 35c: mov x22, #0x0 */
    0xcb160262, /* 360: sub x2, x19, x22 */
    0x8b160281, /* 364: add x1, x20, x22 */
    0xaa1503e0, /* 368: mov x0, x21 */
    0x94000000, /* 36c: bl _write */
    0xf100041f, /* 370: cmp x0, #0x1 */
    0x5400006b, /* 374: b.lt 0x380 */
    0x8b160016, /* 378: add x22, x0, x22 */
    0x14000006, /* 37c: b 0x394 */
    0xb40001e0, /* 380: cbz x0, 0x3bc */
    0x94000000, /* 384: bl ___error */
    0xb9400008, /* 388: ldr w8, [x0] */
    0x7100111f, /* 38c: cmp w8, #0x4 */
    0x54000161, /* 390: b.ne 0x3bc */
    0xeb1302df, /* 394: cmp x22, x19 */
    0x54fffe43, /* 398: b.lo 0x360 */
    0x52800014, /* 39c: mov w20, #0x0 */
    0xd2800013, /* 3a0: mov x19, #0x0 */
    0x14000008, /* 3a4: b 0x3c4 */
    0xd2c00020, /* 3a8: mov x0, #0x100000000 */
    0x17ffffb4, /* 3ac: b 0x27c */
    0x52800014, /* 3b0: mov w20, #0x0 */
    0xd2800016, /* 3b4: mov x22, #0x0 */
    0x14000003, /* 3b8: b 0x3c4 */
    0xd2c000f3, /* 3bc: mov x19, #0x700000000 */
    0x52800034, /* 3c0: mov w20, #0x1 */
    0xaa1503e0, /* 3c4: mov x0, x21 */
    0x94000000, /* 3c8: bl _close */
    0x7100001f, /* 3cc: cmp w0, #0x0 */
    0x1a9f1688, /* 3d0: csinc w8, w20, wzr, ne */
    0x7100011f, /* 3d4: cmp w8, #0x0 */
    0xd2c00108, /* 3d8: mov x8, #0x800000000 */
    0x9a881268, /* 3dc: csel x8, x19, x8, ne */
    0xaa160100, /* 3e0: orr x0, x8, x22 */
    0x17ffffa6, /* 3e4: b 0x27c */
};
static const ArmJoint files_joint[] = {
    {0x24, EXTERNAL_SIGACTION}, {0x34, EXTERNAL_SIGACTION},
    {0x11c, EXTERNAL_OPENAT},   {0x124, EXTERNAL_ERRNO},
    {0x16c, EXTERNAL_FSTAT},    {0x1c0, EXTERNAL_READ},
    {0x1e0, EXTERNAL_ERRNO},    {0x20c, EXTERNAL_CLOSE},
    {0x30c, EXTERNAL_OPENAT},   {0x314, EXTERNAL_ERRNO},
    {0x36c, EXTERNAL_WRITE},    {0x384, EXTERNAL_ERRNO},
    {0x3c8, EXTERNAL_CLOSE},
};
const ArmPart arm64_files = {files, sizeof files / 4, files_joint,
                             sizeof files_joint / sizeof *files_joint};
