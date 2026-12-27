/* The runtime of a native program for macOS on ARM64: the entry of the process,
   the routine that a trap calls, the buffers of regions and owners, and the
   standard streams. Written once, as instructions, and put together from three
   parts: one of the first two, for a program that allocates or does not, and
   behind it the third for one that uses the streams or is an application. It
   follows the convention of the system throughout. The functions of the program
   hand over in x0 to x5, and a routine gives its result in x8.

   What each routine promises is what x64/runtime.c, x64/memory.c and x64/host.c
   say, and the state has the same form. Here x24 points to it from the entry to
   the end, and a mapping that the system refuses is -1. A state that
   contradicts itself stops the process at an undefined instruction.

   No witness reads these words. They are part of what is trusted, and the check
   of the object knows them by their digest. */
#include "backend/native/arm64/arm64.h"
#include <string.h>
static const uint32_t alone[] = {
    0xa9bf7bfd, /* 0: stp x29, x30, [sp, #-16]! */
    0x910003fd, /* 4: mov x29, sp */
    /* slot */
    0xd503201f, /* 8: nop */
    /* main */
    0x94000000, /* c: bl elsewhere */
    /* mode */
    0x52800001, /* 10: mov w1, #0x0 */
    0x340000a1, /* 14: cbz w1, 28 */
    0x52800f14, /* 18: mov w20, #0x78 */
    0xf101dd1f, /* 1c: cmp x8, #0x77 */
    0x1a949114, /* 20: csel w20, w8, w20, ls */
    0x14000033, /* 24: b f0 */
    0x910003f3, /* 28: mov x19, sp */
    0xd10103ff, /* 2c: sub sp, sp, #0x40 */
    0xaa1303f5, /* 30: mov x21, x19 */
    0x52800141, /* 34: mov w1, #0xa */
    0x381ffea1, /* 38: strb w1, [x21, #-1]! */
    0x94000030, /* 3c: bl fc */
    0x52800014, /* 40: mov w20, #0x0 */
    0x1400001b, /* 44: b b0 */
    /* trap */
    0x2a0003f6, /* 48: mov w22, w0 */
    0x2a0103f7, /* 4c: mov w23, w1 */
    0x910003f3, /* 50: mov x19, sp */
    0xd10103ff, /* 54: sub sp, sp, #0x40 */
    0xaa1303f5, /* 58: mov x21, x19 */
    0x52800141, /* 5c: mov w1, #0xa */
    0x381ffea1, /* 60: strb w1, [x21, #-1]! */
    0x53147ee8, /* 64: lsr w8, w23, #20 */
    0x340000a8, /* 68: cbz w8, 7c */
    0x51000508, /* 6c: sub w8, w8, #0x1 */
    0x94000023, /* 70: bl fc */
    0x528da401, /* 74: mov w1, #0x6d20 */
    0x781feea1, /* 78: strh w1, [x21, #-2]! */
    0x92404ee8, /* 7c: and x8, x23, #0xfffff */
    0x9400001f, /* 80: bl fc */
    0x52800401, /* 84: mov w1, #0x20 */
    0x381ffea1, /* 88: strb w1, [x21, #-1]! */
    0x92404ec8, /* 8c: and x8, x22, #0xfffff */
    0x9400001b, /* 90: bl fc */
    0x52800401, /* 94: mov w1, #0x20 */
    0x381ffea1, /* 98: strb w1, [x21, #-1]! */
    0x53147ec8, /* 9c: lsr w8, w22, #20 */
    0x94000017, /* a0: bl fc */
    0x528008a1, /* a4: mov w1, #0x45 */
    0x381ffea1, /* a8: strb w1, [x21, #-1]! */
    /* status */
    0x52800034, /* ac: mov w20, #0x1 */
    /* out */
    0xeb150262, /* b0: subs x2, x19, x21 */
    0x540001e0, /* b4: b.eq f0 */
    /* stream */
    0x52800020, /* b8: mov w0, #0x1 */
    0xaa1503e1, /* bc: mov x1, x21 */
    0x94000000, /* c0: bl elsewhere */
    0xf100001f, /* c4: cmp x0, #0x0 */
    0x5400006d, /* c8: b.le d4 */
    0x8b0002b5, /* cc: add x21, x21, x0 */
    0x17fffff8, /* d0: b b0 */
    0x540000a0, /* d4: b.eq e8 */
    0x94000000, /* d8: bl elsewhere */
    0xb9400000, /* dc: ldr w0, [x0] */
    0x7100101f, /* e0: cmp w0, #0x4 */
    0x54fffe60, /* e4: b.eq b0 */
    0x35000054, /* e8: cbnz w20, f0 */
    0x52800054, /* ec: mov w20, #0x2 */
    /* finish */
    0x2a1403e0, /* f0: mov w0, w20 */
    0x94000000, /* f4: bl elsewhere */
    /* broken */
    0x00000000, /* f8: udf #0 */
    /* digits */
    0x52800141, /* fc: mov w1, #0xa */
    0x9ac10902, /* 100: udiv x2, x8, x1 */
    0x9b01a043, /* 104: msub x3, x2, x1, x8 */
    0x1100c063, /* 108: add w3, w3, #0x30 */
    0x381ffea3, /* 10c: strb w3, [x21, #-1]! */
    0xaa0203e8, /* 110: mov x8, x2 */
    0xb5ffff68, /* 114: cbnz x8, 100 */
    0xd65f03c0, /* 118: ret */
};
static const uint32_t memory[] = {
    0xa9bf7bfd, /* 0: stp x29, x30, [sp, #-16]! */
    0x910003fd, /* 4: mov x29, sp */
    0xd104c3ff, /* 8: sub sp, sp, #0x130 */
    0x910003f8, /* c: mov x24, sp */
    0x910003e0, /* 10: mov x0, sp */
    0x52800261, /* 14: mov w1, #0x13 */
    0xa8817c1f, /* 18: stp xzr, xzr, [x0], #16 */
    0x71000421, /* 1c: subs w1, w1, #0x1 */
    0x54ffffc1, /* 20: b.ne 18 */
    /* slot */
    0xd503201f, /* 24: nop */
    /* main */
    0x94000000, /* 28: bl elsewhere */
    0xb9401301, /* 2c: ldr w1, [x24, #16] */
    0xb9402302, /* 30: ldr w2, [x24, #32] */
    0x2a020021, /* 34: orr w1, w1, w2 */
    0x350007e1, /* 38: cbnz w1, 134 */
    0xaa0803f3, /* 3c: mov x19, x8 */
    0x940000f2, /* 40: bl 408 */
    0xaa1303e8, /* 44: mov x8, x19 */
    /* mode */
    0x52800001, /* 48: mov w1, #0x0 */
    0x340000a1, /* 4c: cbz w1, 60 */
    0x52800f14, /* 50: mov w20, #0x78 */
    0xf101dd1f, /* 54: cmp x8, #0x77 */
    0x1a949114, /* 58: csel w20, w8, w20, ls */
    0x14000034, /* 5c: b 12c */
    0x910003f3, /* 60: mov x19, sp */
    0xd10103ff, /* 64: sub sp, sp, #0x40 */
    0xaa1303f5, /* 68: mov x21, x19 */
    0x52800141, /* 6c: mov w1, #0xa */
    0x381ffea1, /* 70: strb w1, [x21, #-1]! */
    0x94000031, /* 74: bl 138 */
    0x52800014, /* 78: mov w20, #0x0 */
    0x1400001c, /* 7c: b ec */
    /* trap */
    0x2a0003f6, /* 80: mov w22, w0 */
    0x2a0103f7, /* 84: mov w23, w1 */
    0x940000e0, /* 88: bl 408 */
    0x910003f3, /* 8c: mov x19, sp */
    0xd10103ff, /* 90: sub sp, sp, #0x40 */
    0xaa1303f5, /* 94: mov x21, x19 */
    0x52800141, /* 98: mov w1, #0xa */
    0x381ffea1, /* 9c: strb w1, [x21, #-1]! */
    0x53147ee8, /* a0: lsr w8, w23, #20 */
    0x340000a8, /* a4: cbz w8, b8 */
    0x51000508, /* a8: sub w8, w8, #0x1 */
    0x94000023, /* ac: bl 138 */
    0x528da401, /* b0: mov w1, #0x6d20 */
    0x781feea1, /* b4: strh w1, [x21, #-2]! */
    0x92404ee8, /* b8: and x8, x23, #0xfffff */
    0x9400001f, /* bc: bl 138 */
    0x52800401, /* c0: mov w1, #0x20 */
    0x381ffea1, /* c4: strb w1, [x21, #-1]! */
    0x92404ec8, /* c8: and x8, x22, #0xfffff */
    0x9400001b, /* cc: bl 138 */
    0x52800401, /* d0: mov w1, #0x20 */
    0x381ffea1, /* d4: strb w1, [x21, #-1]! */
    0x53147ec8, /* d8: lsr w8, w22, #20 */
    0x94000017, /* dc: bl 138 */
    0x528008a1, /* e0: mov w1, #0x45 */
    0x381ffea1, /* e4: strb w1, [x21, #-1]! */
    /* status */
    0x52800034, /* e8: mov w20, #0x1 */
    /* out */
    0xeb150262, /* ec: subs x2, x19, x21 */
    0x540001e0, /* f0: b.eq 12c */
    /* stream */
    0x52800020, /* f4: mov w0, #0x1 */
    0xaa1503e1, /* f8: mov x1, x21 */
    0x94000000, /* fc: bl elsewhere */
    0xf100001f, /* 100: cmp x0, #0x0 */
    0x5400006d, /* 104: b.le 110 */
    0x8b0002b5, /* 108: add x21, x21, x0 */
    0x17fffff8, /* 10c: b ec */
    0x540000a0, /* 110: b.eq 124 */
    0x94000000, /* 114: bl elsewhere */
    0xb9400000, /* 118: ldr w0, [x0] */
    0x7100101f, /* 11c: cmp w0, #0x4 */
    0x54fffe60, /* 120: b.eq ec */
    0x35000054, /* 124: cbnz w20, 12c */
    0x52800054, /* 128: mov w20, #0x2 */
    /* finish */
    0x2a1403e0, /* 12c: mov w0, w20 */
    0x94000000, /* 130: bl elsewhere */
    /* broken */
    0x00000000, /* 134: udf #0 */
    /* digits */
    0x52800141, /* 138: mov w1, #0xa */
    0x9ac10902, /* 13c: udiv x2, x8, x1 */
    0x9b01a043, /* 140: msub x3, x2, x1, x8 */
    0x1100c063, /* 144: add w3, w3, #0x30 */
    0x381ffea3, /* 148: strb w3, [x21, #-1]! */
    0xaa0203e8, /* 14c: mov x8, x2 */
    0xb5ffff68, /* 150: cbnz x8, 13c */
    0xd65f03c0, /* 154: ret */
    /* map: leads to the one of kept.c, and nothing leads to what follows */
    0x14000000, /* 158: b elsewhere */
    /* unmap: the same */
    [0x17c / 4] = 0x14000000, /* 17c: b elsewhere */
    /* enter */
    [0x190 / 4] = 0xb9402301, /* 190: ldr w1, [x24, #32] */
    0x7101003f,               /* 194: cmp w1, #0x40 */
    0x54fffce2,               /* 198: b.cs 134 */
    0xb9401f02,               /* 19c: ldr w2, [x24, #28] */
    0x8b010b03,               /* 1a0: add x3, x24, x1, lsl #2 */
    0xb9002862,               /* 1a4: str w2, [x3, #40] */
    0x11000421,               /* 1a8: add w1, w1, #0x1 */
    0xb9002301,               /* 1ac: str w1, [x24, #32] */
    0xd65f03c0,               /* 1b0: ret */
    /* leave */
    0xa9be7bfd, /* 1b4: stp x29, x30, [sp, #-32]! */
    0xf9000bf3, /* 1b8: str x19, [sp, #16] */
    0xb9402301, /* 1bc: ldr w1, [x24, #32] */
    0x71000421, /* 1c0: subs w1, w1, #0x1 */
    0x54fffb83, /* 1c4: b.cc 134 */
    0xb9002301, /* 1c8: str w1, [x24, #32] */
    0x8b010b13, /* 1cc: add x19, x24, x1, lsl #2 */
    0xb9401f01, /* 1d0: ldr w1, [x24, #28] */
    0xb9402a62, /* 1d4: ldr w2, [x19, #40] */
    0x6b02003f, /* 1d8: cmp w1, w2 */
    0x54000120, /* 1dc: b.eq 200 */
    0x51000421, /* 1e0: sub w1, w1, #0x1 */
    0xf9400303, /* 1e4: ldr x3, [x24] */
    0x8b011063, /* 1e8: add x3, x3, x1, lsl #4 */
    0xb9400c62, /* 1ec: ldr w2, [x3, #12] */
    0xb9001f02, /* 1f0: str w2, [x24, #28] */
    0xf9400060, /* 1f4: ldr x0, [x3] */
    0x9400005e, /* 1f8: bl 370 */
    0x17fffff5, /* 1fc: b 1d0 */
    0xf9400bf3, /* 200: ldr x19, [sp, #16] */
    0xa8c27bfd, /* 204: ldp x29, x30, [sp], #32 */
    0xd65f03c0, /* 208: ret */
    /* alloc */
    0xb9402304, /* 20c: ldr w4, [x24, #32] */
    0x34fff924, /* 210: cbz w4, 134 */
    0xa9bf7bfd, /* 214: stp x29, x30, [sp, #-16]! */
    0x94000007, /* 218: bl 234 */
    0xb9401f01, /* 21c: ldr w1, [x24, #28] */
    0xb9000d21, /* 220: str w1, [x9, #12] */
    0x1100054a, /* 224: add w10, w10, #0x1 */
    0xb9001f0a, /* 228: str w10, [x24, #28] */
    0xa8c17bfd, /* 22c: ldp x29, x30, [sp], #16 */
    0xd65f03c0, /* 230: ret */
    /* new */
    0xd2a00204, /* 234: mov x4, #0x100000 */
    0xf9400705, /* 238: ldr x5, [x24, #8] */
    0xcb050084, /* 23c: sub x4, x4, x5 */
    0xeb04001f, /* 240: cmp x0, x4 */
    0x54000868, /* 244: b.hi 350 */
    0xb9401304, /* 248: ldr w4, [x24, #16] */
    0x7140049f, /* 24c: cmp w4, #0x1, lsl #12 */
    0x54000802, /* 250: b.cs 350 */
    0xa9bc7bfd, /* 254: stp x29, x30, [sp, #-64]! */
    0xa90153f3, /* 258: stp x19, x20, [sp, #16] */
    0xa9025bf5, /* 25c: stp x21, x22, [sp, #32] */
    0xf9001bf7, /* 260: str x23, [sp, #48] */
    0xaa0003f3, /* 264: mov x19, x0 */
    0x2a0103f4, /* 268: mov w20, w1 */
    0x2a0203f5, /* 26c: mov w21, w2 */
    0x2a0303f6, /* 270: mov w22, w3 */
    0xf9400304, /* 274: ldr x4, [x24] */
    0xb50000c4, /* 278: cbnz x4, 290 */
    0xd2a00821, /* 27c: mov x1, #0x410000 */
    0x97ffffb6, /* 280: bl 158 */
    0xb100041f, /* 284: cmn x0, #0x1 */
    0x540006c0, /* 288: b.eq 360 */
    0xf9000300, /* 28c: str x0, [x24] */
    0x9ad42277, /* 290: lsl x23, x19, x20 */
    0xd2800000, /* 294: mov x0, #0x0 */
    0xf11002ff, /* 298: cmp x23, #0x400 */
    0x540000a9, /* 29c: b.ls 2b0 */
    0x910042e1, /* 2a0: add x1, x23, #0x10 */
    0x97ffffad, /* 2a4: bl 158 */
    0xb100041f, /* 2a8: cmn x0, #0x1 */
    0x540005a0, /* 2ac: b.eq 360 */
    0xb9401b0a, /* 2b0: ldr w10, [x24, #24] */
    0x340000ea, /* 2b4: cbz w10, 2d0 */
    0x5100054a, /* 2b8: sub w10, w10, #0x1 */
    0xf9400309, /* 2bc: ldr x9, [x24] */
    0x8b0a1129, /* 2c0: add x9, x9, x10, lsl #4 */
    0xb9400d21, /* 2c4: ldr w1, [x9, #12] */
    0xb9001b01, /* 2c8: str w1, [x24, #24] */
    0x14000006, /* 2cc: b 2e4 */
    0xb940170a, /* 2d0: ldr w10, [x24, #20] */
    0x11000541, /* 2d4: add w1, w10, #0x1 */
    0xb9001701, /* 2d8: str w1, [x24, #20] */
    0xf9400309, /* 2dc: ldr x9, [x24] */
    0x8b0a1129, /* 2e0: add x9, x9, x10, lsl #4 */
    0xf9400701, /* 2e4: ldr x1, [x24, #8] */
    0x8b130021, /* 2e8: add x1, x1, x19 */
    0xf9000701, /* 2ec: str x1, [x24, #8] */
    0xb9401301, /* 2f0: ldr w1, [x24, #16] */
    0x11000421, /* 2f4: add w1, w1, #0x1 */
    0xb9001301, /* 2f8: str w1, [x24, #16] */
    0x0b130a81, /* 2fc: add w1, w20, w19, lsl #2 */
    0xb9000921, /* 300: str w1, [x9, #8] */
    0xb40000a0, /* 304: cbz x0, 318 */
    0xb900000a, /* 308: str w10, [x0] */
    0x91004008, /* 30c: add x8, x0, #0x10 */
    0xf9000128, /* 310: str x8, [x9] */
    0x1400000a, /* 314: b 33c */
    0xf9400301, /* 318: ldr x1, [x24] */
    0x91404021, /* 31c: add x1, x1, #0x10, lsl #12 */
    0x8b0a2828, /* 320: add x8, x1, x10, lsl #10 */
    0xf9000128, /* 324: str x8, [x9] */
    0xb40000b7, /* 328: cbz x23, 33c */
    0xaa0803e1, /* 32c: mov x1, x8 */
    0xa8817c3f, /* 330: stp xzr, xzr, [x1], #16 */
    0xf10042f7, /* 334: subs x23, x23, #0x10 */
    0x54ffffc8, /* 338: b.hi 330 */
    0xf9401bf7, /* 33c: ldr x23, [sp, #48] */
    0xa9425bf5, /* 340: ldp x21, x22, [sp, #32] */
    0xa94153f3, /* 344: ldp x19, x20, [sp, #16] */
    0xa8c47bfd, /* 348: ldp x29, x30, [sp], #64 */
    0xd65f03c0, /* 34c: ret */
    /* over */
    0x52a32a04, /* 350: mov w4, #0x19500000 */
    0x2a040040, /* 354: orr w0, w2, w4 */
    0x2a0303e1, /* 358: mov w1, w3 */
    0x17ffff49, /* 35c: b 80 */
    /* none */
    0x52a32c04, /* 360: mov w4, #0x19600000 */
    0x2a0402a0, /* 364: orr w0, w21, w4 */
    0x2a1603e1, /* 368: mov w1, w22 */
    0x17ffff45, /* 36c: b 80 */
    /* drop */
    0xf9400301, /* 370: ldr x1, [x24] */
    0xcb010002, /* 374: sub x2, x0, x1 */
    0xd1404042, /* 378: sub x2, x2, #0x10, lsl #12 */
    0xf150005f, /* 37c: cmp x2, #0x400, lsl #12 */
    0x54000062, /* 380: b.cs 38c */
    0xd34afc4a, /* 384: lsr x10, x2, #10 */
    0x14000002, /* 388: b 390 */
    0xb85f000a, /* 38c: ldur w10, [x0, #-16] */
    0xb9401703, /* 390: ldr w3, [x24, #20] */
    0x6b03015f, /* 394: cmp w10, w3 */
    0x54ffece2, /* 398: b.cs 134 */
    0x8b0a1029, /* 39c: add x9, x1, x10, lsl #4 */
    0xf9400123, /* 3a0: ldr x3, [x9] */
    0xeb00007f, /* 3a4: cmp x3, x0 */
    0x54ffec61, /* 3a8: b.ne 134 */
    0xf900013f, /* 3ac: str xzr, [x9] */
    0xb9401b03, /* 3b0: ldr w3, [x24, #24] */
    0xb9000d23, /* 3b4: str w3, [x9, #12] */
    0x11000544, /* 3b8: add w4, w10, #0x1 */
    0xb9001b04, /* 3bc: str w4, [x24, #24] */
    0xb9400924, /* 3c0: ldr w4, [x9, #8] */
    0x53027c85, /* 3c4: lsr w5, w4, #2 */
    0xf9400703, /* 3c8: ldr x3, [x24, #8] */
    0xeb050063, /* 3cc: subs x3, x3, x5 */
    0x54ffeb23, /* 3d0: b.cc 134 */
    0xf9000703, /* 3d4: str x3, [x24, #8] */
    0xb9401303, /* 3d8: ldr w3, [x24, #16] */
    0x71000463, /* 3dc: subs w3, w3, #0x1 */
    0x54ffeaa3, /* 3e0: b.cc 134 */
    0xb9001303, /* 3e4: str w3, [x24, #16] */
    0x12000484, /* 3e8: and w4, w4, #0x3 */
    0x9ac420a5, /* 3ec: lsl x5, x5, x4 */
    0xf11000bf, /* 3f0: cmp x5, #0x400 */
    0x54000089, /* 3f4: b.ls 404 */
    0x910040a1, /* 3f8: add x1, x5, #0x10 */
    0xd1004000, /* 3fc: sub x0, x0, #0x10 */
    0x17ffff5f, /* 400: b 17c */
    0xd65f03c0, /* 404: ret */
    /* cleanup */
    0xf9400301, /* 408: ldr x1, [x24] */
    0xb4000321, /* 40c: cbz x1, 470 */
    0xa9bf7bfd, /* 410: stp x29, x30, [sp, #-16]! */
    0xb9401702, /* 414: ldr w2, [x24, #20] */
    0x34000222, /* 418: cbz w2, 45c */
    0x51000442, /* 41c: sub w2, w2, #0x1 */
    0xb9001702, /* 420: str w2, [x24, #20] */
    0xf9400301, /* 424: ldr x1, [x24] */
    0x8b021029, /* 428: add x9, x1, x2, lsl #4 */
    0xf9400120, /* 42c: ldr x0, [x9] */
    0xb4ffff20, /* 430: cbz x0, 414 */
    0xb9400924, /* 434: ldr w4, [x9, #8] */
    0x53027c85, /* 438: lsr w5, w4, #2 */
    0x12000484, /* 43c: and w4, w4, #0x3 */
    0x9ac420a5, /* 440: lsl x5, x5, x4 */
    0xf11000bf, /* 444: cmp x5, #0x400 */
    0x54fffe69, /* 448: b.ls 414 */
    0x910040a1, /* 44c: add x1, x5, #0x10 */
    0xd1004000, /* 450: sub x0, x0, #0x10 */
    0x97ffff4a, /* 454: bl 17c */
    0x17ffffef, /* 458: b 414 */
    0xf9400300, /* 45c: ldr x0, [x24] */
    0xd2a00821, /* 460: mov x1, #0x410000 */
    0x97ffff46, /* 464: bl 17c */
    0xf900031f, /* 468: str xzr, [x24] */
    0xa8c17bfd, /* 46c: ldp x29, x30, [sp], #16 */
    0xd65f03c0, /* 470: ret */
};
static const uint32_t streams[] = {
    /* ignore */
    0xa9be7bfd, /* 0: stp x29, x30, [sp, #-32]! */
    0xd2800021, /* 4: mov x1, #0x1 */
    0xa9017fe1, /* 8: stp x1, xzr, [sp, #16] */
    0x528001a0, /* c: mov w0, #0xd */
    0x910043e1, /* 10: add x1, sp, #0x10 */
    0xd2800002, /* 14: mov x2, #0x0 */
    0x94000000, /* 18: bl elsewhere */
    0xa8c27bfd, /* 1c: ldp x29, x30, [sp], #32 */
    0xd65f03c0, /* 20: ret */
    /* read */
    0x52800002, /* 24: mov w2, #0x0 */
    0x14000004, /* 28: b 38 */
    /* write */
    0x52800022, /* 2c: mov w2, #0x1 */
    0x14000002, /* 30: b 38 */
    /* error */
    0x52800042, /* 34: mov w2, #0x2 */
    0xd2800008, /* 38: mov x8, #0x0 */
    0xb4000401, /* 3c: cbz x1, bc */
    0xa9bd7bfd, /* 40: stp x29, x30, [sp, #-48]! */
    0xa90153f3, /* 44: stp x19, x20, [sp, #16] */
    0xf90013f5, /* 48: str x21, [sp, #32] */
    0xaa0003f3, /* 4c: mov x19, x0 */
    0xaa0103f4, /* 50: mov x20, x1 */
    0x2a0203f5, /* 54: mov w21, w2 */
    0x2a1503e0, /* 58: mov w0, w21 */
    0xaa1303e1, /* 5c: mov x1, x19 */
    0xaa1403e2, /* 60: mov x2, x20 */
    0x350000b5, /* 64: cbnz w21, 78 */
    0x94000000, /* 68: bl elsewhere */
    0xaa0003e8, /* 6c: mov x8, x0 */
    0xb6f80200, /* 70: tbz x0, #63, b0 */
    0x14000006, /* 74: b 8c */
    0x94000000, /* 78: bl elsewhere */
    0xaa0003e8, /* 7c: mov x8, x0 */
    0xf100001f, /* 80: cmp x0, #0x0 */
    0x5400016c, /* 84: b.gt b0 */
    0x54000120, /* 88: b.eq ac */
    0x94000000, /* 8c: bl elsewhere */
    0xb9400000, /* 90: ldr w0, [x0] */
    0x7100101f, /* 94: cmp w0, #0x4 */
    0x54fffe00, /* 98: b.eq 58 */
    0x92800008, /* 9c: mov x8, #0xffffffffffffffff */
    0x7100801f, /* a0: cmp w0, #0x20 */
    0x7a400aa4, /* a4: ccmp w21, #0x0, #0x4, eq */
    0x54000041, /* a8: b.ne b0 */
    0x92800028, /* ac: mov x8, #0xfffffffffffffffe */
    0xf94013f5, /* b0: ldr x21, [sp, #32] */
    0xa94153f3, /* b4: ldp x19, x20, [sp, #16] */
    0xa8c37bfd, /* b8: ldp x29, x30, [sp], #48 */
    0xd65f03c0, /* bc: ret */
};
/* What a library has in place of the entry and of all before map: a routine
   that ends a call well, the one of a trap, and one stop for a state that
   contradicts itself. Both find the state in the frame of the entry that
   export.c makes, so a trap drops every frame below that one. They give back
   all mappings, hand over EryTrap in x0 and x1 and restore the registers of the
   caller. */
static const uint32_t ends[] = {
    0x00000000, /* 0: udf #0 */
    /* return */
    0xb9401301, /* 4: ldr w1, [x24, #16] */
    0xb9402302, /* 8: ldr w2, [x24, #32] */
    0x2a020021, /* c: orr w1, w1, w2 */
    0x35000921, /* 10: cbnz w1, 134 */
    0x940000fd, /* 14: bl 408 */
    0xd2800000, /* 18: mov x0, #0x0 */
    0xd2800001, /* 1c: mov x1, #0x0 */
    0x14000022, /* 20: b a8 */
    /* trap: w0 = start | code << 20, w1 = end | (module + 1) << 20 */
    [0x80 / 4] = 0x2a0003f6, /* 80: mov w22, w0 */
    0x2a0103f7,              /* 84: mov w23, w1 */
    0x9100031f,              /* 88: mov sp, x24 */
    0x940000df,              /* 8c: bl 408 */
    0x12004ec0,              /* 90: and w0, w22, #0xfffff */
    0x53147ec2,              /* 94: lsr w2, w22, #20 */
    0xaa008040,              /* 98: orr x0, x2, x0, lsl #32 */
    0x12004ee1,              /* 9c: and w1, w23, #0xfffff */
    0x53147ee2,              /* a0: lsr w2, w23, #20 */
    0xaa028021,              /* a4: orr x1, x1, x2, lsl #32 */
    /* out */
    0x910503ff, /* a8: add sp, sp, #0x140 */
    0xa9415bf5, /* ac: ldp x21, x22, [sp, #16] */
    0xa94263f7, /* b0: ldp x23, x24, [sp, #32] */
    0xa9436bf9, /* b4: ldp x25, x26, [sp, #48] */
    0xa94473fb, /* b8: ldp x27, x28, [sp, #64] */
    0xa9457bfd, /* bc: ldp x29, x30, [sp, #80] */
    0xa8c653f3, /* c0: ldp x19, x20, [sp], #96 */
    0xd65f03c0, /* c4: ret */
};
/* What goes before the first part in a program with arguments: they are kept
   above its state, and below them are the places of the sockets. */
static const uint32_t above[] = {
    /* only with sockets */
    0x52800402, /* 0: mov w2, #0x20 */
    0xa9bf7fff, /* 4: stp xzr, xzr, [sp, #-16]! */
    0x71000442, /* 8: subs w2, w2, #0x1 */
    0x54ffffc1, /* c: b.ne 4 */
    /* always */
    0xa9bf07e0, /* 10: stp x0, x1, [sp, #-16]! */
};
enum { ABOVE = sizeof above / sizeof *above, ONLY_SOCKETS = 4 };
/* A part that begins a runtime: its call of main, where one of `ignore` goes
   and the three constants for an application. */
typedef struct {
  ArmPart part;
  uint32_t main, slot, mode, status, stream, routine[ROUTINES];
} First;
#define PART(words, joints)                                                    \
  {                                                                            \
    words, sizeof words / sizeof *words, joints,                               \
        sizeof joints / sizeof *joints                                         \
  }
static const ArmJoint alone_joint[] = {{0xc0, EXTERNAL_WRITE},
                                       {0xd8, EXTERNAL_ERRNO},
                                       {0xf4, EXTERNAL_EXIT}},
                      memory_joint[] = {{0xfc, EXTERNAL_WRITE},
                                        {0x114, EXTERNAL_ERRNO},
                                        {0x130, EXTERNAL_EXIT}},
                      stream_joint[] = {{0x18, EXTERNAL_SIGACTION},
                                        {0x68, EXTERNAL_READ},
                                        {0x78, EXTERNAL_WRITE},
                                        {0x8c, EXTERNAL_ERRNO}};
static const First first[2] = {{.part = PART(alone, alone_joint),
                                .main = 0x0c,
                                .slot = 0x08,
                                .mode = 0x10,
                                .status = 0xac,
                                .stream = 0xb8,
                                .routine = {[ROUTINE_TRAP] = 0x48}},
                               {.part = PART(memory, memory_joint),
                                .main = 0x28,
                                .slot = 0x24,
                                .mode = 0x48,
                                .status = 0xe8,
                                .stream = 0xf4,
                                .routine = {[ROUTINE_TRAP] = 0x80,
                                            [ROUTINE_ENTER] = 0x190,
                                            [ROUTINE_LEAVE] = 0x1b4,
                                            [ROUTINE_ALLOC] = 0x20c,
                                            [ROUTINE_NEW] = 0x234,
                                            [ROUTINE_DROP] = 0x370}}};
static const ArmPart with_streams = PART(streams, stream_joint);
/* Where the parts lead to one another, and the routines of the later ones. */
enum {
  RETURN_AT = 0x4,
  MAP = 0x158,
  UNMAP = 0x17c,
  LEAVE_DROPS = 0x1f8,
  DROP_AT = 0x370,
  KEPT_UNMAP = 0xb0,
  LIBRARY_UNMAP = 0xd8,
  SOCKETS_DROP = 0xd54,
  SOCKETS_GO_ON = 0xd68,
  MOST = 2048
};
static const uint32_t
    with_arguments[ROUTINES] =
        {[ROUTINE_COUNT] = 0x4, [ROUTINE_ARGUMENT] = 0x2c},
    with_files[ROUTINES] =
        {[ROUTINE_READ_FILE] = 0x48, [ROUTINE_CREATE_FILE] = 0x240},
    with_sockets[ROUTINES] =
        {[ROUTINE_CLOCK] = 0x4,      [ROUTINE_LISTEN] = 0x54,
         [ROUTINE_CONNECT] = 0x3b8,  [ROUTINE_WAIT] = 0x5d8,
         [ROUTINE_READABLE] = 0x7f8, [ROUTINE_WRITABLE] = 0x8ec,
         [ROUTINE_ACCEPT] = 0x91c,   [ROUTINE_RECEIVE] = 0xb54,
         [ROUTINE_SEND] = 0xc4c,     [ROUTINE_CLOSE] = 0xc7c,
         [ROUTINE_DROP] = 0xd58},
    of_streams[ROUTINES] = {
        [ROUTINE_READ] = 0x28, [ROUTINE_WRITE] = 0x30, [ROUTINE_ERROR] = 0x38};
/* A runtime as it is put together at the end of a text. */
typedef struct {
  Code *c;
  uint32_t word[MOST], n;
  uint32_t *routine;
} Whole;
/* Puts a part behind the others, with its calls of the system and its routines,
   whose distances are 4 more than they are so that none is 0. */
static uint32_t add(Whole *w, const ArmPart *p, const uint32_t *routine) {
  const uint32_t at = w->n * 4;
  memcpy(w->word + w->n, p->word, p->words * sizeof *p->word);
  w->n += p->words;
  for (uint32_t k = 0; k < p->joints; k++)
    w->c->links[w->c->nlinks++] =
        (Link){w->c->size + at + p->joint[k].at,
               LINK_EXTERNAL((uint32_t)p->joint[k].external)};
  for (unsigned k = 0; routine && k < ROUTINES; k++)
    if (routine[k])
      w->routine[k] = w->c->size + at + routine[k] - 4;
  return at;
}
/* A jump or a call within the runtime, by its distance. */
static void lead(Whole *w, uint32_t from, uint32_t to, bool call) {
  w->word[from / 4] =
      (call ? ARM64_CALL : 0x14000000) | ((to - from) / 4 & 0x3ffffff);
}
static void finish(const Whole *w) {
  unsigned char *to = w->c->text + w->c->size;
  for (uint32_t k = 0; k < w->n; k++)
    for (unsigned b = 0; b < 4; b++)
      *to++ = (unsigned char)(w->word[k] >> (8 * b));
  w->c->size += 4 * w->n;
}
/* The number that a `mov` to a register gives it. */
static uint32_t moved(uint32_t word, uint32_t v) {
  return (word & ~(UINT32_C(0xffff) << 5)) | v << 5;
}
bool arm64_runtime(Code *c, Needs needs, uint32_t main_id, uint32_t *entry,
                   uint32_t routine[ROUTINES]) {
  enum { LINKS = 64 };
  const bool application = needs.mode == MODE_APPLICATION,
             host = needs.arguments || needs.files || needs.network,
             all = needs.streams || application || host;
  /* The arguments are found through the state, which the memory comes with. */
  const First *f = &first[needs.memory || host];
  Whole w = {.c = c, .routine = routine};
  if (!code_reserve(c, sizeof w.word, LINKS))
    return false;
  memset(routine, 0, ROUTINES * sizeof *routine);
  *entry = c->size;
  if (host) {
    const uint32_t skipped = needs.network ? 0 : ONLY_SOCKETS;
    add(&w, &(ArmPart){above + skipped, ABOVE - skipped, NULL, 0}, NULL);
  }
  const uint32_t at = w.n * 4;
  c->links[c->nlinks++] = (Link){c->size + at + f->main, main_id};
  add(&w, &f->part, NULL);
  for (unsigned k = 0; k < ROUTINES; k++)
    routine[k] = f->routine[k] ? c->size + at + f->routine[k] : 0;
  if (application) {
    uint32_t *word = w.word + at / 4;
    word[f->mode / 4] = moved(word[f->mode / 4], MODE_APPLICATION);
    word[f->status / 4] = moved(word[f->status / 4], STATUS_TRAP);
    word[f->stream / 4] = moved(word[f->stream / 4], 2);
  }
  if (needs.memory || host) {
    const uint32_t kept = add(&w, &arm64_kept, NULL);
    lead(&w, at + MAP, kept, false);
    lead(&w, at + UNMAP, kept + KEPT_UNMAP, false);
  }
  if (all)
    lead(&w, at + f->slot, add(&w, &with_streams, of_streams), true);
  if (host)
    add(&w, &arm64_arguments, with_arguments);
  if (needs.files)
    lead(&w, at + f->slot, add(&w, &arm64_files, with_files), true);
  if (needs.network) {
    const uint32_t sockets = add(&w, &arm64_sockets, with_sockets);
    lead(&w, at + LEAVE_DROPS, sockets + SOCKETS_DROP, true);
    lead(&w, sockets + SOCKETS_GO_ON, at + DROP_AT, false);
  }
  finish(&w);
  return true;
}
bool arm64_library_runtime(Code *c, uint32_t *entry,
                           uint32_t routine[ROUTINES]) {
  const First *f = &first[1];
  Whole w = {.c = c, .routine = routine};
  if (!code_reserve(c, sizeof w.word, 8))
    return false;
  *entry = c->size;
  add(&w, &(ArmPart){memory, f->part.words, NULL, 0}, NULL);
  memset(w.word, 0, MAP);
  memcpy(w.word, ends, sizeof ends);
  const uint32_t kept = add(&w, &arm64_kept_library, NULL);
  lead(&w, MAP, kept, false);
  lead(&w, UNMAP, kept + LIBRARY_UNMAP, false);
  for (unsigned k = 0; k < ROUTINES; k++)
    routine[k] = f->routine[k] ? c->size + f->routine[k] : 0;
  routine[ROUTINE_RETURN] = c->size + RETURN_AT;
  finish(&w);
  return true;
}
