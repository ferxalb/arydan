/* The copy of many bytes, as every PUT_BYTES has it on ARM64. It asks for and
   leaves the same as the one in x64/bulk.c: the address and the length of what
   is written in x0 and x1, the place in it in x2, the address and the length of
   what is read in x3 and x4, and the answer in x8. It changes no other register
   than these, x5, x6, x7, x9, v0 and the flags. No byte outside of either slice
   is touched, and the two must not share one. */
#include "backend/native/arm64/arm64.h"
const uint32_t arm64_bulk[ARM64_BULK] = {
    0xd2800008, /* 0: mov x8, #0x0 */
    0xeb020021, /* 4: subs x1, x1, x2 */
    0x54000503, /* 8: b.cc a8 */
    0xeb04003f, /* c: cmp x1, x4 */
    0x540004c3, /* 10: b.cc a8 */
    0x8b020000, /* 14: add x0, x0, x2 */
    0xd2800028, /* 18: mov x8, #0x1 */
    0xf100409f, /* 1c: cmp x4, #0x10 */
    0x54000163, /* 20: b.cc 4c */
    0xd1004085, /* 24: sub x5, x4, #0x10 */
    0xd2800002, /* 28: mov x2, #0x0 */
    0x3ce26860, /* 2c: ldr q0, [x3, x2] */
    0x3ca26800, /* 30: str q0, [x0, x2] */
    0x91004042, /* 34: add x2, x2, #0x10 */
    0xeb05005f, /* 38: cmp x2, x5 */
    0x54ffff83, /* 3c: b.cc 2c */
    0x3ce56860, /* 40: ldr q0, [x3, x5] */
    0x3ca56800, /* 44: str q0, [x0, x5] */
    0x14000018, /* 48: b a8 */
    0x361800e4, /* 4c: tbz w4, #3, 68 */
    0xd1002085, /* 50: sub x5, x4, #0x8 */
    0xf9400062, /* 54: ldr x2, [x3] */
    0xf8656866, /* 58: ldr x6, [x3, x5] */
    0xf9000002, /* 5c: str x2, [x0] */
    0xf8256806, /* 60: str x6, [x0, x5] */
    0x14000011, /* 64: b a8 */
    0x361000e4, /* 68: tbz w4, #2, 84 */
    0xd1001085, /* 6c: sub x5, x4, #0x4 */
    0xb9400062, /* 70: ldr w2, [x3] */
    0xb8656866, /* 74: ldr w6, [x3, x5] */
    0xb9000002, /* 78: str w2, [x0] */
    0xb8256806, /* 7c: str w6, [x0, x5] */
    0x1400000a, /* 80: b a8 */
    0xb4000124, /* 84: cbz x4, a8 */
    0xd1000485, /* 88: sub x5, x4, #0x1 */
    0xd341fc87, /* 8c: lsr x7, x4, #1 */
    0x39400062, /* 90: ldrb w2, [x3] */
    0x38656866, /* 94: ldrb w6, [x3, x5] */
    0x38676869, /* 98: ldrb w9, [x3, x7] */
    0x39000002, /* 9c: strb w2, [x0] */
    0x38256806, /* a0: strb w6, [x0, x5] */
    0x38276809, /* a4: strb w9, [x0, x7] */
};
/* Portable scalar byte operations on ARM64. Parameters in x0..x3, result in
   x8. Only x0..x8 and flags are modified; no byte outside the slice is read. */
const uint32_t arm64_find[ARM64_FIND] = {
    0xaa0103e8, 0xeb01007f, 0x54000162, 0x12001c42, 0xaa0303e5, 0x38656806,
    0x6b0200df, 0x540000a0, 0x910004a5, 0xeb0100bf, 0x54ffff63, 0x14000002,
    0xaa0503e8,
};
const uint32_t arm64_count[ARM64_COUNT] = {
    0xd2800008, 0xeb01007f, 0x54000122, 0x12001c42, 0xaa0303e5, 0x38656806,
    0x6b0200df, 0x9a881508, 0x910004a5, 0xeb0100bf, 0x54ffff63,
};
const uint32_t arm64_eq[ARM64_EQ] = {
    0xd2800008, 0xeb03003f, 0x54000161, 0xb4000121, 0xd2800005, 0x38656806,
    0x38656847, 0x6b0700df, 0x540000a1, 0x910004a5, 0xeb0100bf, 0x54ffff43,
    0xd2800028,
};
const uint32_t arm64_prefix[ARM64_PREFIX] = {
    0xd2800008, 0xeb01007f, 0x54000168, 0xb4000123, 0xd2800005, 0x38656806,
    0x38656847, 0x6b0700df, 0x540000a1, 0x910004a5, 0xeb0300bf, 0x54ffff43,
    0xd2800028,
};
