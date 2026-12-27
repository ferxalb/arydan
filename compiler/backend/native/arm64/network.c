/* What the runtime for macOS on ARM64 has for sockets and the clock, behind the
   arguments. What a caller may rely on is what x64/network.c says, with the
   slices and numbers in x0 to x3 and the result in x8. The 64 places of sockets
   are at 0x150 of the state.

   A wait asks `poll` for every socket that it is for. There is no queue of the
   system as on x86-64, so its cost grows with the sockets that are asked. It
   uses at most 1,280 bytes of stack besides what libSystem does. `drop` closes
   the sockets of a buffer and goes on in that of runtime.c.

   The words come from host_source.c, which no build compiles. The name of each
   routine there stands before its first word.
   No witness reads these words. They are part of what is trusted, and the check
   of the object knows them by their digest. */
#include "backend/native/arm64/arm64.h"
static const uint32_t sockets[] = {
    /* clock */
    0xa9bf7bfd, /* 0: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 4: bl 0x18 */
    0xaa0003e8, /* 8: mov x8, x0 */
    0xa8c17bfd, /* c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 10: ret */
    0xd4200020, /* 14: brk #0x1 */
    /* clock_body */
    0xd10083ff, /* 18: sub sp, sp, #0x20 */
    0xa9017bfd, /* 1c: stp x29, x30, [sp, #0x10] */
    0x910043fd, /* 20: add x29, sp, #0x10 */
    0xa9007fff, /* 24: stp xzr, xzr, [sp] */
    0x910003e1, /* 28: mov x1, sp */
    0x528000c0, /* 2c: mov w0, #0x6 */
    0x94000000, /* 30: bl _clock_gettime */
    0x52994008, /* 34: mov w8, #0xca00 */
    0x72a77348, /* 38: movk w8, #0x3b9a, lsl #16 */
    0xa9402be9, /* 3c: ldp x9, x10, [sp] */
    0x9b082920, /* 40: madd x0, x9, x8, x10 */
    0xa9417bfd, /* 44: ldp x29, x30, [sp, #0x10] */
    0x910083ff, /* 48: add sp, sp, #0x20 */
    0xd65f03c0, /* 4c: ret */
    /* listener */
    0xa9bf7bfd, /* 50: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 54: bl 0x68 */
    0xaa0003e8, /* 58: mov x8, x0 */
    0xa8c17bfd, /* 5c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 60: ret */
    0xd4200020, /* 64: brk #0x1 */
    /* listener_body */
    0xd370fc08, /* 68: lsr x8, x0, #48 */
    0xb5000508, /* 6c: cbnz x8, 0x10c */
    0xd10143ff, /* 70: sub sp, sp, #0x50 */
    0xa90257f6, /* 74: stp x22, x21, [sp, #0x20] */
    0xa9034ff4, /* 78: stp x20, x19, [sp, #0x30] */
    0xa9047bfd, /* 7c: stp x29, x30, [sp, #0x40] */
    0x910103fd, /* 80: add x29, sp, #0x40 */
    0xaa0203f3, /* 84: mov x19, x2 */
    0xaa0103f4, /* 88: mov x20, x1 */
    0xf9400308, /* 8c: ldr x8, [x24] */
    0xcb080028, /* 90: sub x8, x1, x8 */
    0xd140410b, /* 94: sub x11, x8, #0x10, lsl #12 */
    0x31000569, /* 98: adds w9, w11, #0x1 */
    0x1a9f37ea, /* 9c: cset w10, hs */
    0xd2c00148, /* a0: mov x8, #0xa00000000 */
    0xb4000aa2, /* a4: cbz x2, 0x1f8 */
    0xd356fd6b, /* a8: lsr x11, x11, #22 */
    0xb5000a6b, /* ac: cbnz x11, 0x1f8 */
    0x37000a4a, /* b0: tbnz w10, #0x0, 0x1f8 */
    0xd2800008, /* b4: mov x8, #0x0 */
    0x9105530a, /* b8: add x10, x24, #0x154 */
    0xb868694b, /* bc: ldr w11, [x10, x8] */
    0x6b09017f, /* c0: cmp w11, w9 */
    0x54000280, /* c4: b.eq 0x114 */
    0x91002108, /* c8: add x8, x8, #0x8 */
    0xf108011f, /* cc: cmp x8, #0x200 */
    0x54ffff61, /* d0: b.ne 0xbc */
    0xb9415708, /* d4: ldr w8, [x24, #0x154] */
    0x34000228, /* d8: cbz w8, 0x11c */
    0xd2800008, /* dc: mov x8, #0x0 */
    0x91057309, /* e0: add x9, x24, #0x15c */
    0xf100fd1f, /* e4: cmp x8, #0x3f */
    0x54000260, /* e8: b.eq 0x134 */
    0xb840852a, /* ec: ldr w10, [x9], #0x8 */
    0x91000508, /* f0: add x8, x8, #0x1 */
    0x35ffff8a, /* f4: cbnz w10, 0xe4 */
    0xd1000509, /* f8: sub x9, x8, #0x1 */
    0xf100f93f, /* fc: cmp x9, #0x3e */
    0x1a9f97e9, /* 100: cset w9, hi */
    0x36000129, /* 104: tbz w9, #0x0, 0x128 */
    0x1400000d, /* 108: b 0x13c */
    0xd2c00148, /* 10c: mov x8, #0xa00000000 */
    0x1400003e, /* 110: b 0x208 */
    0xd2c00128, /* 114: mov x8, #0x900000000 */
    0x14000038, /* 118: b 0x1f8 */
    0xd2800008, /* 11c: mov x8, #0x0 */
    0x52800009, /* 120: mov w9, #0x0 */
    0x370000c9, /* 124: tbnz w9, #0x0, 0x13c */
    0x8b080f08, /* 128: add x8, x24, x8, lsl #3 */
    0x91054116, /* 12c: add x22, x8, #0x150 */
    0x14000005, /* 130: b 0x144 */
    0xf100f91f, /* 134: cmp x8, #0x3e */
    0x54000069, /* 138: b.ls 0x144 */
    0xd2c000c8, /* 13c: mov x8, #0x600000000 */
    0x1400002e, /* 140: b 0x1f8 */
    0x5ac00808, /* 144: rev w8, w0 */
    0x12103d08, /* 148: and w8, w8, #0xffff0000 */
    0xd350fc09, /* 14c: lsr x9, x0, #16 */
    0x5ac00929, /* 150: rev w9, w9 */
    0xaa098108, /* 154: orr x8, x8, x9, lsl #32 */
    0x52804209, /* 158: mov w9, #0x210 */
    0xaa090108, /* 15c: orr x8, x8, x9 */
    0xa9017fe8, /* 160: stp x8, xzr, [sp, #0x10] */
    0x94000036, /* 164: bl 0x23c */
    0x52800028, /* 168: mov w8, #0x1 */
    0xb9000fe8, /* 16c: str w8, [sp, #0xc] */
    0x37f803a0, /* 170: tbnz w0, #0x1f, 0x1e4 */
    0xaa0003f5, /* 174: mov x21, x0 */
    0x52800208, /* 178: mov w8, #0x10 */
    0xb9000be8, /* 17c: str w8, [sp, #0x8] */
    0x910033e3, /* 180: add x3, sp, #0xc */
    0x529fffe1, /* 184: mov w1, #0xffff */
    0x52800082, /* 188: mov w2, #0x4 */
    0x52800084, /* 18c: mov w4, #0x4 */
    0x94000000, /* 190: bl _setsockopt */
    0x350001e0, /* 194: cbnz w0, 0x1d0 */
    0x910043e1, /* 198: add x1, sp, #0x10 */
    0xaa1503e0, /* 19c: mov x0, x21 */
    0x52800202, /* 1a0: mov w2, #0x10 */
    0x94000000, /* 1a4: bl _bind */
    0x35000140, /* 1a8: cbnz w0, 0x1d0 */
    0xaa1503e0, /* 1ac: mov x0, x21 */
    0x52801001, /* 1b0: mov w1, #0x80 */
    0x94000000, /* 1b4: bl _listen */
    0x350000c0, /* 1b8: cbnz w0, 0x1d0 */
    0x910043e1, /* 1bc: add x1, sp, #0x10 */
    0x910023e2, /* 1c0: add x2, sp, #0x8 */
    0xaa1503e0, /* 1c4: mov x0, x21 */
    0x94000000, /* 1c8: bl _getsockname */
    0x34000220, /* 1cc: cbz w0, 0x210 */
    0x94000000, /* 1d0: bl ___error */
    0xb9400001, /* 1d4: ldr w1, [x0] */
    0xaa1503e0, /* 1d8: mov x0, x21 */
    0x9400006b, /* 1dc: bl 0x388 */
    0x14000005, /* 1e0: b 0x1f4 */
    0x94000000, /* 1e4: bl ___error */
    0xb9400000, /* 1e8: ldr w0, [x0] */
    0x52800001, /* 1ec: mov w1, #0x0 */
    0x94000037, /* 1f0: bl 0x2cc */
    0xaa0003e8, /* 1f4: mov x8, x0 */
    0xa9447bfd, /* 1f8: ldp x29, x30, [sp, #0x40] */
    0xa9434ff4, /* 1fc: ldp x20, x19, [sp, #0x30] */
    0xa94257f6, /* 200: ldp x22, x21, [sp, #0x20] */
    0x910143ff, /* 204: add sp, sp, #0x50 */
    0xaa0803e0, /* 208: mov x0, x8 */
    0xd65f03c0, /* 20c: ret */
    0xf9400308, /* 210: ldr x8, [x24] */
    0xcb080288, /* 214: sub x8, x20, x8 */
    0xd1404108, /* 218: sub x8, x8, #0x10, lsl #12 */
    0xf150011f, /* 21c: cmp x8, #0x400, lsl #12 */
    0xfa403a64, /* 220: ccmp x19, #0x0, #0x4, lo */
    0x1a8807e8, /* 224: csinc w8, wzr, w8, eq */
    0x290022d5, /* 228: stp w21, w8, [x22] */
    0x794027e8, /* 22c: ldrh w8, [sp, #0x12] */
    0x5ac00908, /* 230: rev w8, w8 */
    0x53107d08, /* 234: lsr w8, w8, #16 */
    0x17fffff0, /* 238: b 0x1f8 */
    /* opened */
    0xd10103ff, /* 23c: sub sp, sp, #0x40 */
    0xa90157f6, /* 240: stp x22, x21, [sp, #0x10] */
    0xa9024ff4, /* 244: stp x20, x19, [sp, #0x20] */
    0xa9037bfd, /* 248: stp x29, x30, [sp, #0x30] */
    0x9100c3fd, /* 24c: add x29, sp, #0x30 */
    0x52800040, /* 250: mov w0, #0x2 */
    0x52800021, /* 254: mov w1, #0x1 */
    0x52800002, /* 258: mov w2, #0x0 */
    0x94000000, /* 25c: bl _socket */
    0xaa0003f3, /* 260: mov x19, x0 */
    0x37f80280, /* 264: tbnz w0, #0x1f, 0x2b4 */
    0x52800028, /* 268: mov w8, #0x1 */
    0xf90003e8, /* 26c: str x8, [sp] */
    0xaa1303e0, /* 270: mov x0, x19 */
    0x52800041, /* 274: mov w1, #0x2 */
    0x94000000, /* 278: bl _fcntl */
    0x350000e0, /* 27c: cbnz w0, 0x298 */
    0x52800088, /* 280: mov w8, #0x4 */
    0xf90003e8, /* 284: str x8, [sp] */
    0xaa1303e0, /* 288: mov x0, x19 */
    0x52800081, /* 28c: mov w1, #0x4 */
    0x94000000, /* 290: bl _fcntl */
    0x34000100, /* 294: cbz w0, 0x2b4 */
    0x94000000, /* 298: bl ___error */
    0xaa0003f4, /* 29c: mov x20, x0 */
    0xb9400015, /* 2a0: ldr w21, [x0] */
    0xaa1303e0, /* 2a4: mov x0, x19 */
    0x94000000, /* 2a8: bl _close */
    0xb9000295, /* 2ac: str w21, [x20] */
    0x12800013, /* 2b0: mov w19, #-0x1 */
    0xaa1303e0, /* 2b4: mov x0, x19 */
    0xa9437bfd, /* 2b8: ldp x29, x30, [sp, #0x30] */
    0xa9424ff4, /* 2bc: ldp x20, x19, [sp, #0x20] */
    0xa94157f6, /* 2c0: ldp x22, x21, [sp, #0x10] */
    0x910103ff, /* 2c4: add sp, sp, #0x40 */
    0xd65f03c0, /* 2c8: ret */
    /* failure */
    0xaa0003e8, /* 2cc: mov x8, x0 */
    0xd2c00040, /* 2d0: mov x0, #0x200000000 */
    0x7100bd1f, /* 2d4: cmp w8, #0x2f */
    0x5400016c, /* 2d8: b.gt 0x304 */
    0x7100891f, /* 2dc: cmp w8, #0x22 */
    0x5400028c, /* 2e0: b.gt 0x330 */
    0x51005d09, /* 2e4: sub w9, w8, #0x17 */
    0x7100093f, /* 2e8: cmp w9, #0x2 */
    0x54000323, /* 2ec: b.lo 0x350 */
    0x7100311f, /* 2f0: cmp w8, #0xc */
    0x540002e0, /* 2f4: b.eq 0x350 */
    0x7100811f, /* 2f8: cmp w8, #0x20 */
    0x54000180, /* 2fc: b.eq 0x32c */
    0x1400001a, /* 300: b 0x368 */
    0x7100d51f, /* 304: cmp w8, #0x35 */
    0x5400028d, /* 308: b.le 0x358 */
    0x7100d91f, /* 30c: cmp w8, #0x36 */
    0x540000e0, /* 310: b.eq 0x32c */
    0x7100f11f, /* 314: cmp w8, #0x3c */
    0x54000340, /* 318: b.eq 0x380 */
    0x7100f51f, /* 31c: cmp w8, #0x3d */
    0x54000241, /* 320: b.ne 0x368 */
    0xd2c00080, /* 324: mov x0, #0x400000000 */
    0xd65f03c0, /* 328: ret */
    0xd65f03c0, /* 32c: ret */
    0x51008d09, /* 330: sub w9, w8, #0x23 */
    0x71000d3f, /* 334: cmp w9, #0x3 */
    0x54000182, /* 338: b.hs 0x368 */
    0x7100003f, /* 33c: cmp w1, #0x0 */
    0xd2c00028, /* 340: mov x8, #0x100000000 */
    0xd2c000e9, /* 344: mov x9, #0x700000000 */
    0x9a880120, /* 348: csel x0, x9, x8, eq */
    0xd65f03c0, /* 34c: ret */
    0xd2c000c0, /* 350: mov x0, #0x600000000 */
    0xd65f03c0, /* 354: ret */
    0x7100c11f, /* 358: cmp w8, #0x30 */
    0x540000e0, /* 35c: b.eq 0x378 */
    0x7100d51f, /* 360: cmp w8, #0x35 */
    0x54fffec0, /* 364: b.eq 0x33c */
    0x7100dd1f, /* 368: cmp w8, #0x37 */
    0xd2c000e8, /* 36c: mov x8, #0x700000000 */
    0xd2c000c9, /* 370: mov x9, #0x600000000 */
    0x17fffff5, /* 374: b 0x348 */
    0xd2c000a0, /* 378: mov x0, #0x500000000 */
    0xd65f03c0, /* 37c: ret */
    0xd2c00060, /* 380: mov x0, #0x300000000 */
    0xd65f03c0, /* 384: ret */
    /* undone */
    0xa9be4ff4, /* 388: stp x20, x19, [sp, #-0x20]! */
    0xa9017bfd, /* 38c: stp x29, x30, [sp, #0x10] */
    0x910043fd, /* 390: add x29, sp, #0x10 */
    0xaa0103f3, /* 394: mov x19, x1 */
    0x94000000, /* 398: bl _close */
    0xaa1303e0, /* 39c: mov x0, x19 */
    0x52800001, /* 3a0: mov w1, #0x0 */
    0x97ffffca, /* 3a4: bl 0x2cc */
    0xa9417bfd, /* 3a8: ldp x29, x30, [sp, #0x10] */
    0xa8c24ff4, /* 3ac: ldp x20, x19, [sp], #0x20 */
    0xd65f03c0, /* 3b0: ret */
    /* connector */
    0xa9bf7bfd, /* 3b4: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 3b8: bl 0x3cc */
    0xaa0003e8, /* 3bc: mov x8, x0 */
    0xa8c17bfd, /* 3c0: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 3c4: ret */
    0xd4200020, /* 3c8: brk #0x1 */
    /* connector_body */
    0xd10143ff, /* 3cc: sub sp, sp, #0x50 */
    0xa90257f6, /* 3d0: stp x22, x21, [sp, #0x20] */
    0xa9034ff4, /* 3d4: stp x20, x19, [sp, #0x30] */
    0xa9047bfd, /* 3d8: stp x29, x30, [sp, #0x40] */
    0x910103fd, /* 3dc: add x29, sp, #0x40 */
    0xf9400308, /* 3e0: ldr x8, [x24] */
    0xcb080028, /* 3e4: sub x8, x1, x8 */
    0xd1404108, /* 3e8: sub x8, x8, #0x10, lsl #12 */
    0xf150011f, /* 3ec: cmp x8, #0x400, lsl #12 */
    0xfa403844, /* 3f0: ccmp x2, #0x0, #0x4, lo */
    0x1a8807f4, /* 3f4: csinc w20, wzr, w8, eq */
    0xd2c00148, /* 3f8: mov x8, #0xa00000000 */
    0xd370fc09, /* 3fc: lsr x9, x0, #48 */
    0xb5000de9, /* 400: cbnz x9, 0x5bc */
    0x34000dd4, /* 404: cbz w20, 0x5bc */
    0xd2800008, /* 408: mov x8, #0x0 */
    0xb9001fff, /* 40c: str wzr, [sp, #0x1c] */
    0x8b080315, /* 410: add x21, x24, x8 */
    0xb94156a9, /* 414: ldr w9, [x21, #0x154] */
    0x6b14013f, /* 418: cmp w9, w20 */
    0x54000240, /* 41c: b.eq 0x464 */
    0x91002108, /* 420: add x8, x8, #0x8 */
    0xf108011f, /* 424: cmp x8, #0x200 */
    0x54ffff41, /* 428: b.ne 0x410 */
    0xb9415708, /* 42c: ldr w8, [x24, #0x154] */
    0x340004a8, /* 430: cbz w8, 0x4c4 */
    0xd2800008, /* 434: mov x8, #0x0 */
    0x91057309, /* 438: add x9, x24, #0x15c */
    0xf100fd1f, /* 43c: cmp x8, #0x3f */
    0x540004e0, /* 440: b.eq 0x4dc */
    0xb840852a, /* 444: ldr w10, [x9], #0x8 */
    0x91000508, /* 448: add x8, x8, #0x1 */
    0x35ffff8a, /* 44c: cbnz w10, 0x43c */
    0xd1000509, /* 450: sub x9, x8, #0x1 */
    0xf100f93f, /* 454: cmp x9, #0x3e */
    0x1a9f97e9, /* 458: cset w9, hi */
    0x360003a9, /* 45c: tbz w9, #0x0, 0x4d0 */
    0x14000021, /* 460: b 0x4e4 */
    0xb94152a8, /* 464: ldr w8, [x21, #0x150] */
    0x37f80068, /* 468: tbnz w8, #0x1f, 0x474 */
    0xd2c00128, /* 46c: mov x8, #0x900000000 */
    0x14000053, /* 470: b 0x5bc */
    0x12007913, /* 474: and w19, w8, #0x7fffffff */
    0x52800088, /* 478: mov w8, #0x4 */
    0x290123f3, /* 47c: stp w19, w8, [sp, #0x8] */
    0xb9001be8, /* 480: str w8, [sp, #0x18] */
    0x910023e0, /* 484: add x0, sp, #0x8 */
    0x52800021, /* 488: mov w1, #0x1 */
    0x52800002, /* 48c: mov w2, #0x0 */
    0x94000000, /* 490: bl _poll */
    0x7100041f, /* 494: cmp w0, #0x1 */
    0x5400072b, /* 498: b.lt 0x57c */
    0x910542b5, /* 49c: add x21, x21, #0x150 */
    0x910073e3, /* 4a0: add x3, sp, #0x1c */
    0x910063e4, /* 4a4: add x4, sp, #0x18 */
    0xaa1303e0, /* 4a8: mov x0, x19 */
    0x529fffe1, /* 4ac: mov w1, #0xffff */
    0x528200e2, /* 4b0: mov w2, #0x1007 */
    0x94000000, /* 4b4: bl _getsockopt */
    0x35000380, /* 4b8: cbnz w0, 0x528 */
    0xb9401fe8, /* 4bc: ldr w8, [sp, #0x1c] */
    0x14000024, /* 4c0: b 0x550 */
    0xd2800008, /* 4c4: mov x8, #0x0 */
    0x52800009, /* 4c8: mov w9, #0x0 */
    0x370000c9, /* 4cc: tbnz w9, #0x0, 0x4e4 */
    0x8b080f08, /* 4d0: add x8, x24, x8, lsl #3 */
    0x91054115, /* 4d4: add x21, x8, #0x150 */
    0x14000005, /* 4d8: b 0x4ec */
    0xf100f91f, /* 4dc: cmp x8, #0x3e */
    0x54000069, /* 4e0: b.ls 0x4ec */
    0xd2c000c8, /* 4e4: mov x8, #0x600000000 */
    0x14000035, /* 4e8: b 0x5bc */
    0x5ac00808, /* 4ec: rev w8, w0 */
    0x12103d08, /* 4f0: and w8, w8, #0xffff0000 */
    0xd350fc09, /* 4f4: lsr x9, x0, #16 */
    0x5ac00929, /* 4f8: rev w9, w9 */
    0xaa098108, /* 4fc: orr x8, x8, x9, lsl #32 */
    0x52804209, /* 500: mov w9, #0x210 */
    0xaa090108, /* 504: orr x8, x8, x9 */
    0xa900ffe8, /* 508: stp x8, xzr, [sp, #0x8] */
    0x97ffff4c, /* 50c: bl 0x23c */
    0x37f80140, /* 510: tbnz w0, #0x1f, 0x538 */
    0xaa0003f3, /* 514: mov x19, x0 */
    0x910023e1, /* 518: add x1, sp, #0x8 */
    0x52800202, /* 51c: mov w2, #0x10 */
    0x94000000, /* 520: bl _connect */
    0x34000140, /* 524: cbz w0, 0x54c */
    0x94000000, /* 528: bl ___error */
    0xb9400008, /* 52c: ldr w8, [x0] */
    0xb9001fe8, /* 530: str w8, [sp, #0x1c] */
    0x14000007, /* 534: b 0x550 */
    0x94000000, /* 538: bl ___error */
    0xb9400000, /* 53c: ldr w0, [x0] */
    0x52800001, /* 540: mov w1, #0x0 */
    0x97ffff62, /* 544: bl 0x2cc */
    0x1400001c, /* 548: b 0x5b8 */
    0x52800008, /* 54c: mov w8, #0x0 */
    0x7100e11f, /* 550: cmp w8, #0x38 */
    0x540002a8, /* 554: b.hi 0x5a8 */
    0x2a0803e8, /* 558: mov w8, w8 */
    0x52800029, /* 55c: mov w9, #0x1 */
    0x9ac82129, /* 560: lsl x9, x9, x8 */
    0xd280020a, /* 564: mov x10, #0x10 */
    0xf2c0060a, /* 568: movk x10, #0x30, lsl #32 */
    0xea0a013f, /* 56c: tst x9, x10 */
    0x540000a0, /* 570: b.eq 0x584 */
    0x32010268, /* 574: orr w8, w19, #0x80000000 */
    0x290052a8, /* 578: stp w8, w20, [x21] */
    0xd2c00028, /* 57c: mov x8, #0x100000000 */
    0x1400000f, /* 580: b 0x5bc */
    0x52800029, /* 584: mov w9, #0x1 */
    0x9ac82128, /* 588: lsl x8, x9, x8 */
    0xd2800029, /* 58c: mov x9, #0x1 */
    0xf2e02009, /* 590: movk x9, #0x100, lsl #48 */
    0xea09011f, /* 594: tst x8, x9 */
    0x54000080, /* 598: b.eq 0x5a8 */
    0xd2800008, /* 59c: mov x8, #0x0 */
    0x290052b3, /* 5a0: stp w19, w20, [x21] */
    0x14000006, /* 5a4: b 0x5bc */
    0xf90002bf, /* 5a8: str xzr, [x21] */
    0xb9401fe1, /* 5ac: ldr w1, [sp, #0x1c] */
    0xaa1303e0, /* 5b0: mov x0, x19 */
    0x97ffff75, /* 5b4: bl 0x388 */
    0xaa0003e8, /* 5b8: mov x8, x0 */
    0xaa0803e0, /* 5bc: mov x0, x8 */
    0xa9447bfd, /* 5c0: ldp x29, x30, [sp, #0x40] */
    0xa9434ff4, /* 5c4: ldp x20, x19, [sp, #0x30] */
    0xa94257f6, /* 5c8: ldp x22, x21, [sp, #0x20] */
    0x910143ff, /* 5cc: add sp, sp, #0x50 */
    0xd65f03c0, /* 5d0: ret */
    /* waiter */
    0xa9bf7bfd, /* 5d4: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 5d8: bl 0x5ec */
    0xaa0003e8, /* 5dc: mov x8, x0 */
    0xa8c17bfd, /* 5e0: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 5e4: ret */
    0xd4200020, /* 5e8: brk #0x1 */
    /* waiter_body */
    0xa9bd6ffc, /* 5ec: stp x28, x27, [sp, #-0x30]! */
    0xa9014ff4, /* 5f0: stp x20, x19, [sp, #0x10] */
    0xa9027bfd, /* 5f4: stp x29, x30, [sp, #0x20] */
    0x910083fd, /* 5f8: add x29, sp, #0x20 */
    0xd11003ff, /* 5fc: sub sp, sp, #0x400 */
    0xaa0003e8, /* 600: mov x8, x0 */
    0xf9400309, /* 604: ldr x9, [x24] */
    0xcb090029, /* 608: sub x9, x1, x9 */
    0xd140412b, /* 60c: sub x11, x9, #0x10, lsl #12 */
    0x31000569, /* 610: adds w9, w11, #0x1 */
    0x1a9f37ea, /* 614: cset w10, hs */
    0xd2c00140, /* 618: mov x0, #0xa00000000 */
    0xb40007e2, /* 61c: cbz x2, 0x718 */
    0xd356fd6b, /* 620: lsr x11, x11, #22 */
    0xb50007ab, /* 624: cbnz x11, 0x718 */
    0x3700078a, /* 628: tbnz w10, #0x0, 0x718 */
    0x52800013, /* 62c: mov w19, #0x0 */
    0x52802a8a, /* 630: mov w10, #0x154 */
    0x910803eb, /* 634: add x11, sp, #0x200 */
    0x910003ec, /* 638: mov x12, sp */
    0x8b0a030e, /* 63c: add x14, x24, x10 */
    0xb94001cd, /* 640: ldr w13, [x14] */
    0x6b0901ad, /* 644: subs w13, w13, w9 */
    0x54000223, /* 648: b.lo 0x68c */
    0xeb0201bf, /* 64c: cmp x13, x2 */
    0x540001e2, /* 650: b.hs 0x68c */
    0x8b0d002d, /* 654: add x13, x1, x13 */
    0x394001af, /* 658: ldrb w15, [x13] */
    0x720005ef, /* 65c: ands w15, w15, #0x3 */
    0x54000160, /* 660: b.eq 0x68c */
    0x8b334d70, /* 664: add x16, x11, w19, uxtw #3 */
    0xb85fc1ce, /* 668: ldur w14, [x14, #-0x4] */
    0x120079ce, /* 66c: and w14, w14, #0x7fffffff */
    0x2a0f05ef, /* 670: orr w15, w15, w15, lsl #1 */
    0x121e79ef, /* 674: and w15, w15, #0xfffffffd */
    0xb900020e, /* 678: str w14, [x16] */
    0x79000a0f, /* 67c: strh w15, [x16, #0x4] */
    0x79000e1f, /* 680: strh wzr, [x16, #0x6] */
    0xf833598d, /* 684: str x13, [x12, w19, uxtw #3] */
    0x11000673, /* 688: add w19, w19, #0x1 */
    0x9100214a, /* 68c: add x10, x10, #0x8 */
    0xf10d515f, /* 690: cmp x10, #0x354 */
    0x54fffd41, /* 694: b.ne 0x63c */
    0x340003f3, /* 698: cbz w19, 0x714 */
    0x910803f4, /* 69c: add x20, sp, #0x200 */
    0x910803e0, /* 6a0: add x0, sp, #0x200 */
    0xaa1303e1, /* 6a4: mov x1, x19 */
    0xaa0803e2, /* 6a8: mov x2, x8 */
    0x94000020, /* 6ac: bl 0x72c */
    0xd360fc08, /* 6b0: lsr x8, x0, #32 */
    0xb40000a8, /* 6b4: cbz x8, 0x6c8 */
    0x92607c09, /* 6b8: and x9, x0, #0xffffffff00000000 */
    0xd2c0006a, /* 6bc: mov x10, #0x300000000 */
    0xeb0a013f, /* 6c0: cmp x9, x10 */
    0x540002a1, /* 6c4: b.ne 0x718 */
    0x2a1303e9, /* 6c8: mov w9, w19 */
    0x91001a8a, /* 6cc: add x10, x20, #0x6 */
    0x910003eb, /* 6d0: mov x11, sp */
    0xb50000c8, /* 6d4: cbnz x8, 0x6ec */
    0x7940014c, /* 6d8: ldrh w12, [x10] */
    0x721d099f, /* 6dc: tst w12, #0x38 */
    0x54000080, /* 6e0: b.eq 0x6f0 */
    0x785fe14c, /* 6e4: ldurh w12, [x10, #-0x2] */
    0x14000002, /* 6e8: b 0x6f0 */
    0x5280000c, /* 6ec: mov w12, #0x0 */
    0x1200018d, /* 6f0: and w13, w12, #0x1 */
    0x5302098c, /* 6f4: ubfx w12, w12, #2, #1 */
    0x2a0c05ac, /* 6f8: orr w12, w13, w12, lsl #1 */
    0xf840856d, /* 6fc: ldr x13, [x11], #0x8 */
    0x390001ac, /* 700: strb w12, [x13] */
    0x9100214a, /* 704: add x10, x10, #0x8 */
    0xf1000529, /* 708: subs x9, x9, #0x1 */
    0x54fffe41, /* 70c: b.ne 0x6d4 */
    0x14000002, /* 710: b 0x718 */
    0xd2c00100, /* 714: mov x0, #0x800000000 */
    0x911003ff, /* 718: add sp, sp, #0x400 */
    0xa9427bfd, /* 71c: ldp x29, x30, [sp, #0x20] */
    0xa9414ff4, /* 720: ldp x20, x19, [sp, #0x10] */
    0xa8c36ffc, /* 724: ldp x28, x27, [sp], #0x30 */
    0xd65f03c0, /* 728: ret */
    /* waited */
    0xa9bb67fa, /* 72c: stp x26, x25, [sp, #-0x50]! */
    0xa9015ff8, /* 730: stp x24, x23, [sp, #0x10] */
    0xa90257f6, /* 734: stp x22, x21, [sp, #0x20] */
    0xa9034ff4, /* 738: stp x20, x19, [sp, #0x30] */
    0xa9047bfd, /* 73c: stp x29, x30, [sp, #0x40] */
    0x910103fd, /* 740: add x29, sp, #0x40 */
    0xaa0203f3, /* 744: mov x19, x2 */
    0xaa0103f4, /* 748: mov x20, x1 */
    0xaa0003f5, /* 74c: mov x21, x0 */
    0x52884816, /* 750: mov w22, #0x4240 */
    0x72a001f6, /* 754: movk w22, #0xf, lsl #16 */
    0xd2869b77, /* 758: mov x23, #0x34db */
    0xf2baf6d7, /* 75c: movk x23, #0xd7b6, lsl #16 */
    0xf2dbd057, /* 760: movk x23, #0xde82, lsl #32 */
    0xf2e86377, /* 764: movk x23, #0x431b, lsl #48 */
    0x97fffe2c, /* 768: bl 0x18 */
    0xeb000268, /* 76c: subs x8, x19, x0 */
    0x9a8833e8, /* 770: csel x8, xzr, x8, lo */
    0x9bd77d09, /* 774: umulh x9, x8, x23 */
    0xd352fd29, /* 778: lsr x9, x9, #18 */
    0x9b16a128, /* 77c: msub x8, x9, x22, x8 */
    0xf100011f, /* 780: cmp x8, #0x0 */
    0x9a890539, /* 784: cinc x25, x9, ne */
    0xeb16033f, /* 788: cmp x25, x22 */
    0x9a963322, /* 78c: csel x2, x25, x22, lo */
    0xaa1503e0, /* 790: mov x0, x21 */
    0xaa1403e1, /* 794: mov x1, x20 */
    0x94000000, /* 798: bl _poll */
    0x7100041f, /* 79c: cmp w0, #0x1 */
    0x5400016a, /* 7a0: b.ge 0x7cc */
    0x340000c0, /* 7a4: cbz w0, 0x7bc */
    0x94000000, /* 7a8: bl ___error */
    0xb9400000, /* 7ac: ldr w0, [x0] */
    0x7100101f, /* 7b0: cmp w0, #0x4 */
    0x54fffda0, /* 7b4: b.eq 0x768 */
    0x14000007, /* 7b8: b 0x7d4 */
    0xeb16033f, /* 7bc: cmp x25, x22 */
    0x54fffd42, /* 7c0: b.hs 0x768 */
    0xd2c00060, /* 7c4: mov x0, #0x300000000 */
    0x14000005, /* 7c8: b 0x7dc */
    0x2a0003e0, /* 7cc: mov w0, w0 */
    0x14000003, /* 7d0: b 0x7dc */
    0x52800021, /* 7d4: mov w1, #0x1 */
    0x97fffebd, /* 7d8: bl 0x2cc */
    0xa9447bfd, /* 7dc: ldp x29, x30, [sp, #0x40] */
    0xa9434ff4, /* 7e0: ldp x20, x19, [sp, #0x30] */
    0xa94257f6, /* 7e4: ldp x22, x21, [sp, #0x20] */
    0xa9415ff8, /* 7e8: ldp x24, x23, [sp, #0x10] */
    0xa8c567fa, /* 7ec: ldp x26, x25, [sp], #0x50 */
    0xd65f03c0, /* 7f0: ret */
    /* readable */
    0xa9bf7bfd, /* 7f4: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 7f8: bl 0x80c */
    0xaa0003e8, /* 7fc: mov x8, x0 */
    0xa8c17bfd, /* 800: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 804: ret */
    0xd4200020, /* 808: brk #0x1 */
    /* readable_body */
    0xa9bf7bfd, /* 80c: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* 810: mov x29, sp */
    0x52800023, /* 814: mov w3, #0x1 */
    0x94000003, /* 818: bl 0x824 */
    0xa8c17bfd, /* 81c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 820: ret */
    /* one */
    0xd10083ff, /* 824: sub sp, sp, #0x20 */
    0xa9017bfd, /* 828: stp x29, x30, [sp, #0x10] */
    0x910043fd, /* 82c: add x29, sp, #0x10 */
    0xaa0003e8, /* 830: mov x8, x0 */
    0xf9400309, /* 834: ldr x9, [x24] */
    0xcb090029, /* 838: sub x9, x1, x9 */
    0xd140412b, /* 83c: sub x11, x9, #0x10, lsl #12 */
    0x31000569, /* 840: adds w9, w11, #0x1 */
    0x1a9f37ea, /* 844: cset w10, hs */
    0xd2c00140, /* 848: mov x0, #0xa00000000 */
    0xb4000482, /* 84c: cbz x2, 0x8dc */
    0xd356fd6b, /* 850: lsr x11, x11, #22 */
    0xb500044b, /* 854: cbnz x11, 0x8dc */
    0x3700042a, /* 858: tbnz w10, #0x0, 0x8dc */
    0xb941570a, /* 85c: ldr w10, [x24, #0x154] */
    0x6b09015f, /* 860: cmp w10, w9 */
    0x540000a1, /* 864: b.ne 0x878 */
    0xd2800009, /* 868: mov x9, #0x0 */
    0x5280000b, /* 86c: mov w11, #0x0 */
    0x370001cb, /* 870: tbnz w11, #0x0, 0x8a8 */
    0x1400000f, /* 874: b 0x8b0 */
    0x9105730b, /* 878: add x11, x24, #0x15c */
    0x9280000a, /* 87c: mov x10, #-0x1 */
    0xf100f95f, /* 880: cmp x10, #0x3e */
    0x54000120, /* 884: b.eq 0x8a8 */
    0xb840856c, /* 888: ldr w12, [x11], #0x8 */
    0x9100054a, /* 88c: add x10, x10, #0x1 */
    0x6b09019f, /* 890: cmp w12, w9 */
    0x54ffff61, /* 894: b.ne 0x880 */
    0xf100f95f, /* 898: cmp x10, #0x3e */
    0x1a9f97eb, /* 89c: cset w11, hi */
    0x91000549, /* 8a0: add x9, x10, #0x1 */
    0x3600006b, /* 8a4: tbz w11, #0x0, 0x8b0 */
    0xd2c00100, /* 8a8: mov x0, #0x800000000 */
    0x1400000c, /* 8ac: b 0x8dc */
    0x8b090f09, /* 8b0: add x9, x24, x9, lsl #3 */
    0xb9415129, /* 8b4: ldr w9, [x9, #0x150] */
    0x12007929, /* 8b8: and w9, w9, #0x7fffffff */
    0xb9000be9, /* 8bc: str w9, [sp, #0x8] */
    0x79001be3, /* 8c0: strh w3, [sp, #0xc] */
    0x79001fff, /* 8c4: strh wzr, [sp, #0xe] */
    0x910023e0, /* 8c8: add x0, sp, #0x8 */
    0x52800021, /* 8cc: mov w1, #0x1 */
    0xaa0803e2, /* 8d0: mov x2, x8 */
    0x97ffff96, /* 8d4: bl 0x72c */
    0x92607c00, /* 8d8: and x0, x0, #0xffffffff00000000 */
    0xa9417bfd, /* 8dc: ldp x29, x30, [sp, #0x10] */
    0x910083ff, /* 8e0: add sp, sp, #0x20 */
    0xd65f03c0, /* 8e4: ret */
    /* writable */
    0xa9bf7bfd, /* 8e8: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 8ec: bl 0x900 */
    0xaa0003e8, /* 8f0: mov x8, x0 */
    0xa8c17bfd, /* 8f4: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 8f8: ret */
    0xd4200020, /* 8fc: brk #0x1 */
    /* writable_body */
    0xa9bf7bfd, /* 900: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* 904: mov x29, sp */
    0x52800083, /* 908: mov w3, #0x4 */
    0x97ffffc6, /* 90c: bl 0x824 */
    0xa8c17bfd, /* 910: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 914: ret */
    /* acceptor */
    0xa9bf7bfd, /* 918: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* 91c: bl 0x930 */
    0xaa0003e8, /* 920: mov x8, x0 */
    0xa8c17bfd, /* 924: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* 928: ret */
    0xd4200020, /* 92c: brk #0x1 */
    /* acceptor_body */
    0xd10143ff, /* 930: sub sp, sp, #0x50 */
    0xa9015ff8, /* 934: stp x24, x23, [sp, #0x10] */
    0xa90257f6, /* 938: stp x22, x21, [sp, #0x20] */
    0xa9034ff4, /* 93c: stp x20, x19, [sp, #0x30] */
    0xa9047bfd, /* 940: stp x29, x30, [sp, #0x40] */
    0x910103fd, /* 944: add x29, sp, #0x40 */
    0xf9400308, /* 948: ldr x8, [x24] */
    0xcb080009, /* 94c: sub x9, x0, x8 */
    0xd140412b, /* 950: sub x11, x9, #0x10, lsl #12 */
    0x3100056a, /* 954: adds w10, w11, #0x1 */
    0x1a9f37e9, /* 958: cset w9, hs */
    0xd2c00140, /* 95c: mov x0, #0xa00000000 */
    0xb4000a41, /* 960: cbz x1, 0xaa8 */
    0xd356fd6b, /* 964: lsr x11, x11, #22 */
    0xb5000a0b, /* 968: cbnz x11, 0xaa8 */
    0x370009e9, /* 96c: tbnz w9, #0x0, 0xaa8 */
    0xaa0303f3, /* 970: mov x19, x3 */
    0xaa0203f4, /* 974: mov x20, x2 */
    0xb9415709, /* 978: ldr w9, [x24, #0x154] */
    0x6b0a013f, /* 97c: cmp w9, w10 */
    0x540000a1, /* 980: b.ne 0x994 */
    0xd2800009, /* 984: mov x9, #0x0 */
    0x5280000a, /* 988: mov w10, #0x0 */
    0x360001ca, /* 98c: tbz w10, #0x0, 0x9c4 */
    0x14000012, /* 990: b 0x9d8 */
    0xd2800009, /* 994: mov x9, #0x0 */
    0x9105730b, /* 998: add x11, x24, #0x15c */
    0xf100fd3f, /* 99c: cmp x9, #0x3f */
    0x54000180, /* 9a0: b.eq 0x9d0 */
    0xb840856c, /* 9a4: ldr w12, [x11], #0x8 */
    0x91000529, /* 9a8: add x9, x9, #0x1 */
    0x6b0a019f, /* 9ac: cmp w12, w10 */
    0x54ffff61, /* 9b0: b.ne 0x99c */
    0xd100052a, /* 9b4: sub x10, x9, #0x1 */
    0xf100f95f, /* 9b8: cmp x10, #0x3e */
    0x1a9f97ea, /* 9bc: cset w10, hi */
    0x370000ca, /* 9c0: tbnz w10, #0x0, 0x9d8 */
    0x8b090f09, /* 9c4: add x9, x24, x9, lsl #3 */
    0x91054136, /* 9c8: add x22, x9, #0x150 */
    0x14000005, /* 9cc: b 0x9e0 */
    0xf100f93f, /* 9d0: cmp x9, #0x3e */
    0x54000069, /* 9d4: b.ls 0x9e0 */
    0xd2c00100, /* 9d8: mov x0, #0x800000000 */
    0x14000033, /* 9dc: b 0xaa8 */
    0xcb080288, /* 9e0: sub x8, x20, x8 */
    0xd140410a, /* 9e4: sub x10, x8, #0x10, lsl #12 */
    0x31000548, /* 9e8: adds w8, w10, #0x1 */
    0x1a9f37e9, /* 9ec: cset w9, hs */
    0xd2c00140, /* 9f0: mov x0, #0xa00000000 */
    0xb40005b3, /* 9f4: cbz x19, 0xaa8 */
    0xd356fd4a, /* 9f8: lsr x10, x10, #22 */
    0xb500056a, /* 9fc: cbnz x10, 0xaa8 */
    0x37000549, /* a00: tbnz w9, #0x0, 0xaa8 */
    0xd2800009, /* a04: mov x9, #0x0 */
    0x9105530a, /* a08: add x10, x24, #0x154 */
    0xb869694b, /* a0c: ldr w11, [x10, x9] */
    0x6b08017f, /* a10: cmp w11, w8 */
    0x54000220, /* a14: b.eq 0xa58 */
    0x91002129, /* a18: add x9, x9, #0x8 */
    0xf108013f, /* a1c: cmp x9, #0x200 */
    0x54ffff61, /* a20: b.ne 0xa0c */
    0xb9415708, /* a24: ldr w8, [x24, #0x154] */
    0x340001c8, /* a28: cbz w8, 0xa60 */
    0xd2800008, /* a2c: mov x8, #0x0 */
    0x91057309, /* a30: add x9, x24, #0x15c */
    0xf100fd1f, /* a34: cmp x8, #0x3f */
    0x54000200, /* a38: b.eq 0xa78 */
    0xb840852a, /* a3c: ldr w10, [x9], #0x8 */
    0x91000508, /* a40: add x8, x8, #0x1 */
    0x35ffff8a, /* a44: cbnz w10, 0xa34 */
    0xd1000509, /* a48: sub x9, x8, #0x1 */
    0xf100f93f, /* a4c: cmp x9, #0x3e */
    0x1a9f97e9, /* a50: cset w9, hi */
    0x14000005, /* a54: b 0xa68 */
    0xd2c00120, /* a58: mov x0, #0x900000000 */
    0x14000013, /* a5c: b 0xaa8 */
    0xd2800008, /* a60: mov x8, #0x0 */
    0x52800009, /* a64: mov w9, #0x0 */
    0x370000c9, /* a68: tbnz w9, #0x0, 0xa80 */
    0x8b080f08, /* a6c: add x8, x24, x8, lsl #3 */
    0x91054117, /* a70: add x23, x8, #0x150 */
    0x14000005, /* a74: b 0xa88 */
    0xf100f91f, /* a78: cmp x8, #0x3e */
    0x54000069, /* a7c: b.ls 0xa88 */
    0xd2c000c0, /* a80: mov x0, #0x600000000 */
    0x14000009, /* a84: b 0xaa8 */
    0x94000000, /* a88: bl _kqueue */
    0x37f80060, /* a8c: tbnz w0, #0x1f, 0xa98 */
    0x94000000, /* a90: bl _close */
    0x340001e0, /* a94: cbz w0, 0xad0 */
    0x94000000, /* a98: bl ___error */
    0xb9400000, /* a9c: ldr w0, [x0] */
    0x52800021, /* aa0: mov w1, #0x1 */
    0x97fffe0a, /* aa4: bl 0x2cc */
    0xa9447bfd, /* aa8: ldp x29, x30, [sp, #0x40] */
    0xa9434ff4, /* aac: ldp x20, x19, [sp, #0x30] */
    0xa94257f6, /* ab0: ldp x22, x21, [sp, #0x20] */
    0xa9415ff8, /* ab4: ldp x24, x23, [sp, #0x10] */
    0x910143ff, /* ab8: add sp, sp, #0x50 */
    0xd65f03c0, /* abc: ret */
    0x94000000, /* ac0: bl ___error */
    0xb9400008, /* ac4: ldr w8, [x0] */
    0x7100111f, /* ac8: cmp w8, #0x4 */
    0x54fffe61, /* acc: b.ne 0xa98 */
    0xb94002c8, /* ad0: ldr w8, [x22] */
    0x12007900, /* ad4: and w0, w8, #0x7fffffff */
    0xd2800001, /* ad8: mov x1, #0x0 */
    0xd2800002, /* adc: mov x2, #0x0 */
    0x94000000, /* ae0: bl _accept */
    0x37fffee0, /* ae4: tbnz w0, #0x1f, 0xac0 */
    0xaa0003f5, /* ae8: mov x21, x0 */
    0x52800028, /* aec: mov w8, #0x1 */
    0xf90003e8, /* af0: str x8, [sp] */
    0x52800041, /* af4: mov w1, #0x2 */
    0x94000000, /* af8: bl _fcntl */
    0x350000e0, /* afc: cbnz w0, 0xb18 */
    0x52800088, /* b00: mov w8, #0x4 */
    0xf90003e8, /* b04: str x8, [sp] */
    0xaa1503e0, /* b08: mov x0, x21 */
    0x52800081, /* b0c: mov w1, #0x4 */
    0x94000000, /* b10: bl _fcntl */
    0x340000c0, /* b14: cbz w0, 0xb2c */
    0x94000000, /* b18: bl ___error */
    0xb9400001, /* b1c: ldr w1, [x0] */
    0xaa1503e0, /* b20: mov x0, x21 */
    0x97fffe19, /* b24: bl 0x388 */
    0x17ffffe0, /* b28: b 0xaa8 */
    0xd2800000, /* b2c: mov x0, #0x0 */
    0xf9400308, /* b30: ldr x8, [x24] */
    0xcb080288, /* b34: sub x8, x20, x8 */
    0xd1404108, /* b38: sub x8, x8, #0x10, lsl #12 */
    0xf150011f, /* b3c: cmp x8, #0x400, lsl #12 */
    0xfa403a64, /* b40: ccmp x19, #0x0, #0x4, lo */
    0x1a8807e8, /* b44: csinc w8, wzr, w8, eq */
    0x290022f5, /* b48: stp w21, w8, [x23] */
    0x17ffffd7, /* b4c: b 0xaa8 */
    /* receive */
    0xa9bf7bfd, /* b50: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* b54: bl 0xb68 */
    0xaa0003e8, /* b58: mov x8, x0 */
    0xa8c17bfd, /* b5c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* b60: ret */
    0xd4200020, /* b64: brk #0x1 */
    /* receive_body */
    0xa9bf7bfd, /* b68: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* b6c: mov x29, sp */
    0x52800004, /* b70: mov w4, #0x0 */
    0x94000003, /* b74: bl 0xb80 */
    0xa8c17bfd, /* b78: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* b7c: ret */
    /* moved */
    0xa9bd57f6, /* b80: stp x22, x21, [sp, #-0x30]! */
    0xa9014ff4, /* b84: stp x20, x19, [sp, #0x10] */
    0xa9027bfd, /* b88: stp x29, x30, [sp, #0x20] */
    0x910083fd, /* b8c: add x29, sp, #0x20 */
    0xf9400308, /* b90: ldr x8, [x24] */
    0xcb080008, /* b94: sub x8, x0, x8 */
    0xd140410a, /* b98: sub x10, x8, #0x10, lsl #12 */
    0x31000548, /* b9c: adds w8, w10, #0x1 */
    0x1a9f37e9, /* ba0: cset w9, hs */
    0xd2c00140, /* ba4: mov x0, #0xa00000000 */
    0xb4000481, /* ba8: cbz x1, 0xc38 */
    0xd356fd4a, /* bac: lsr x10, x10, #22 */
    0xb500044a, /* bb0: cbnz x10, 0xc38 */
    0x37000429, /* bb4: tbnz w9, #0x0, 0xc38 */
    0xaa0403f3, /* bb8: mov x19, x4 */
    0xaa0303f4, /* bbc: mov x20, x3 */
    0xaa0203f5, /* bc0: mov x21, x2 */
    0xd2800009, /* bc4: mov x9, #0x0 */
    0x8b090316, /* bc8: add x22, x24, x9 */
    0xb94156ca, /* bcc: ldr w10, [x22, #0x154] */
    0x6b08015f, /* bd0: cmp w10, w8 */
    0x540000c0, /* bd4: b.eq 0xbec */
    0x91002129, /* bd8: add x9, x9, #0x8 */
    0xf108013f, /* bdc: cmp x9, #0x200 */
    0x54ffff41, /* be0: b.ne 0xbc8 */
    0xd2c00100, /* be4: mov x0, #0x800000000 */
    0x14000014, /* be8: b 0xc38 */
    0xb4000254, /* bec: cbz x20, 0xc34 */
    0xb94152c8, /* bf0: ldr w8, [x22, #0x150] */
    0x12007900, /* bf4: and w0, w8, #0x7fffffff */
    0xaa1503e1, /* bf8: mov x1, x21 */
    0xaa1403e2, /* bfc: mov x2, x20 */
    0x34000093, /* c00: cbz w19, 0xc10 */
    0x94000000, /* c04: bl _write */
    0xb7f80080, /* c08: tbnz x0, #0x3f, 0xc18 */
    0x1400000b, /* c0c: b 0xc38 */
    0x94000000, /* c10: bl _read */
    0xb6f80120, /* c14: tbz x0, #0x3f, 0xc38 */
    0x94000000, /* c18: bl ___error */
    0xb9400000, /* c1c: ldr w0, [x0] */
    0x7100101f, /* c20: cmp w0, #0x4 */
    0x54fffe60, /* c24: b.eq 0xbf0 */
    0x52800021, /* c28: mov w1, #0x1 */
    0x97fffda8, /* c2c: bl 0x2cc */
    0x14000002, /* c30: b 0xc38 */
    0xd2800000, /* c34: mov x0, #0x0 */
    0xa9427bfd, /* c38: ldp x29, x30, [sp, #0x20] */
    0xa9414ff4, /* c3c: ldp x20, x19, [sp, #0x10] */
    0xa8c357f6, /* c40: ldp x22, x21, [sp], #0x30 */
    0xd65f03c0, /* c44: ret */
    /* send */
    0xa9bf7bfd, /* c48: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* c4c: bl 0xc60 */
    0xaa0003e8, /* c50: mov x8, x0 */
    0xa8c17bfd, /* c54: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* c58: ret */
    0xd4200020, /* c5c: brk #0x1 */
    /* send_body */
    0xa9bf7bfd, /* c60: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* c64: mov x29, sp */
    0x52800024, /* c68: mov w4, #0x1 */
    0x97ffffc5, /* c6c: bl 0xb80 */
    0xa8c17bfd, /* c70: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* c74: ret */
    /* closer */
    0xa9bf7bfd, /* c78: stp x29, x30, [sp, #-0x10]! */
    0x94000005, /* c7c: bl 0xc90 */
    0xaa0003e8, /* c80: mov x8, x0 */
    0xa8c17bfd, /* c84: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* c88: ret */
    0xd4200020, /* c8c: brk #0x1 */
    /* closer_body */
    0xa9bf7bfd, /* c90: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* c94: mov x29, sp */
    0xf9400308, /* c98: ldr x8, [x24] */
    0xcb080008, /* c9c: sub x8, x0, x8 */
    0xd140410a, /* ca0: sub x10, x8, #0x10, lsl #12 */
    0x31000548, /* ca4: adds w8, w10, #0x1 */
    0x1a9f37e9, /* ca8: cset w9, hs */
    0xd2c00140, /* cac: mov x0, #0xa00000000 */
    0xb40003e1, /* cb0: cbz x1, 0xd2c */
    0xd356fd4a, /* cb4: lsr x10, x10, #22 */
    0xb50003aa, /* cb8: cbnz x10, 0xd2c */
    0x37000389, /* cbc: tbnz w9, #0x0, 0xd2c */
    0xb9415709, /* cc0: ldr w9, [x24, #0x154] */
    0x6b08013f, /* cc4: cmp w9, w8 */
    0x540000a1, /* cc8: b.ne 0xcdc */
    0xd2800008, /* ccc: mov x8, #0x0 */
    0x5280000a, /* cd0: mov w10, #0x0 */
    0x370001ca, /* cd4: tbnz w10, #0x0, 0xd0c */
    0x1400000f, /* cd8: b 0xd14 */
    0x9105730a, /* cdc: add x10, x24, #0x15c */
    0x92800009, /* ce0: mov x9, #-0x1 */
    0xf100f93f, /* ce4: cmp x9, #0x3e */
    0x54000120, /* ce8: b.eq 0xd0c */
    0xb840854b, /* cec: ldr w11, [x10], #0x8 */
    0x91000529, /* cf0: add x9, x9, #0x1 */
    0x6b08017f, /* cf4: cmp w11, w8 */
    0x54ffff61, /* cf8: b.ne 0xce4 */
    0xf100f93f, /* cfc: cmp x9, #0x3e */
    0x1a9f97ea, /* d00: cset w10, hi */
    0x91000528, /* d04: add x8, x9, #0x1 */
    0x3600006a, /* d08: tbz w10, #0x0, 0xd14 */
    0xd2c00100, /* d0c: mov x0, #0x800000000 */
    0x14000007, /* d10: b 0xd2c */
    0x8b080f08, /* d14: add x8, x24, x8, lsl #3 */
    0x91054100, /* d18: add x0, x8, #0x150 */
    0x94000006, /* d1c: bl 0xd34 */
    0x7100001f, /* d20: cmp w0, #0x0 */
    0xd2c000e8, /* d24: mov x8, #0x700000000 */
    0x9a8803e0, /* d28: csel x0, xzr, x8, eq */
    0xa8c17bfd, /* d2c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* d30: ret */
    /* shut */
    0xa9bf7bfd, /* d34: stp x29, x30, [sp, #-0x10]! */
    0x910003fd, /* d38: mov x29, sp */
    0xb9400008, /* d3c: ldr w8, [x0] */
    0xf900001f, /* d40: str xzr, [x0] */
    0x12007900, /* d44: and w0, w8, #0x7fffffff */
    0x94000000, /* d48: bl _close */
    0xa8c17bfd, /* d4c: ldp x29, x30, [sp], #0x10 */
    0xd65f03c0, /* d50: ret */
    /* drop */
    0xa9be7bfd, /* d54: stp x29, x30, [sp, #-0x20]! */
    0xf9000be0, /* d58: str x0, [sp, #0x10] */
    0x94000005, /* d5c: bl 0xd70 */
    0xf9400be0, /* d60: ldr x0, [sp, #0x10] */
    0xa8c27bfd, /* d64: ldp x29, x30, [sp], #0x20 */
    0x14000000, /* d68: b _first_drop */
    0xd4200020, /* d6c: brk #0x1 */
    /* shut_all */
    0xa9be4ff4, /* d70: stp x20, x19, [sp, #-0x20]! */
    0xa9017bfd, /* d74: stp x29, x30, [sp, #0x10] */
    0x910043fd, /* d78: add x29, sp, #0x10 */
    0xf9400308, /* d7c: ldr x8, [x24] */
    0xcb080008, /* d80: sub x8, x0, x8 */
    0xd1404109, /* d84: sub x9, x8, #0x10, lsl #12 */
    0x31000533, /* d88: adds w19, w9, #0x1 */
    0x1a9f37e8, /* d8c: cset w8, hs */
    0xd356fd29, /* d90: lsr x9, x9, #22 */
    0xb50001c9, /* d94: cbnz x9, 0xdcc */
    0x370001a8, /* d98: tbnz w8, #0x0, 0xdcc */
    0x52802a94, /* d9c: mov w20, #0x154 */
    0xb8746b08, /* da0: ldr w8, [x24, x20] */
    0x340000e8, /* da4: cbz w8, 0xdc0 */
    0x4b130108, /* da8: sub w8, w8, w19 */
    0x710ffd1f, /* dac: cmp w8, #0x3ff */
    0x54000088, /* db0: b.hi 0xdc0 */
    0x8b140308, /* db4: add x8, x24, x20 */
    0xd1001100, /* db8: sub x0, x8, #0x4 */
    0x97ffffde, /* dbc: bl 0xd34 */
    0x91002294, /* dc0: add x20, x20, #0x8 */
    0xf10d529f, /* dc4: cmp x20, #0x354 */
    0x54fffec1, /* dc8: b.ne 0xda0 */
    0xa9417bfd, /* dcc: ldp x29, x30, [sp, #0x10] */
    0xa8c24ff4, /* dd0: ldp x20, x19, [sp], #0x20 */
    0xd65f03c0, /* dd4: ret */
};
static const ArmJoint sockets_joint[] = {
    {0x30, EXTERNAL_CLOCK},        {0x190, EXTERNAL_SETSOCKOPT},
    {0x1a4, EXTERNAL_BIND},        {0x1b4, EXTERNAL_LISTEN},
    {0x1c8, EXTERNAL_GETSOCKNAME}, {0x1d0, EXTERNAL_ERRNO},
    {0x1e4, EXTERNAL_ERRNO},       {0x25c, EXTERNAL_SOCKET},
    {0x278, EXTERNAL_FCNTL},       {0x290, EXTERNAL_FCNTL},
    {0x298, EXTERNAL_ERRNO},       {0x2a8, EXTERNAL_CLOSE},
    {0x398, EXTERNAL_CLOSE},       {0x490, EXTERNAL_POLL},
    {0x4b4, EXTERNAL_GETSOCKOPT},  {0x520, EXTERNAL_CONNECT},
    {0x528, EXTERNAL_ERRNO},       {0x538, EXTERNAL_ERRNO},
    {0x798, EXTERNAL_POLL},        {0x7a8, EXTERNAL_ERRNO},
    {0xa88, EXTERNAL_KQUEUE},      {0xa90, EXTERNAL_CLOSE},
    {0xa98, EXTERNAL_ERRNO},       {0xac0, EXTERNAL_ERRNO},
    {0xae0, EXTERNAL_ACCEPT},      {0xaf8, EXTERNAL_FCNTL},
    {0xb10, EXTERNAL_FCNTL},       {0xb18, EXTERNAL_ERRNO},
    {0xc04, EXTERNAL_WRITE},       {0xc10, EXTERNAL_READ},
    {0xc18, EXTERNAL_ERRNO},       {0xd48, EXTERNAL_CLOSE},
};
const ArmPart arm64_sockets = {sockets, sizeof sockets / 4, sockets_joint,
                               sizeof sockets_joint / sizeof *sockets_joint};
