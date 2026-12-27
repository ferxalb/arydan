/* ARM64 instructions from their bytes: 4 for each, the lowest first. */
#include "backend/check/decode_arm64.h"
#include <string.h>
static uint32_t word(const unsigned char *at) {
  return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
         (uint32_t)at[3] << 24;
}
static uint32_t bits(uint32_t w, unsigned from, unsigned n) {
  return w >> from & ((1u << n) - 1);
}
/* A field of n bits with a sign, as a distance in bytes. */
static int32_t distance(uint32_t w, unsigned from, unsigned n) {
  const int32_t v = (int32_t)bits(w, from, n);
  return (v - (v >> (n - 1) ? (int32_t)1 << n : 0)) * 4;
}
/* The register of a field where 31 is the stack pointer. */
static unsigned char or_stack(uint32_t w, unsigned from) {
  const uint32_t r = bits(w, from, 5);
  return (unsigned char)(r == A_ZERO ? A_STACK : r);
}
/* movz or movn, and every movk behind it that puts another part, further up,
   into the same register. */
static unsigned constant(const unsigned char *code, size_t n, Arm *a) {
  const uint32_t w = word(code);
  unsigned part = bits(w, 21, 2), length = 4;
  uint64_t v = (uint64_t)bits(w, 5, 16) << (16 * part);
  if (!(w >> 30 & 1))
    v = ~v;
  for (; n - length >= 4; length += 4) {
    const uint32_t next = word(code + length), k = bits(next, 21, 2);
    if ((next & 0xff800000) != 0xf2800000 || bits(next, 0, 5) != a->d ||
        k <= part)
      break;
    part = k;
    v = (v & ~(UINT64_C(0xffff) << (16 * k))) | (uint64_t)bits(next, 5, 16)
                                                    << (16 * k);
  }
  a->op = A_CONSTANT;
  a->value = v;
  return length;
}
/* add, sub and those that set flags, with a constant of 12 bits, which may lie
   12 further up. Two in a row are one with 24 bits. */
static unsigned sum_number(const unsigned char *code, size_t n, Arm *a) {
  const uint32_t w = word(code), next = n >= 8 ? word(code + 4) : 0;
  const bool up = w >> 22 & 1;
  a->op = w >> 30 & 1 ? A_SUB : A_ADD;
  a->flags = w >> 29 & 1;
  a->number = true;
  a->n = or_stack(w, 5);
  a->value = (uint64_t)bits(w, 10, 12) << (up ? 12 : 0);
  if (a->flags) {
    if (a->n == A_STACK)
      return 0;
    /* cmn: the flags are those of a comparison with the opposite. */
    if (a->op == A_ADD && a->d == A_ZERO) {
      a->op = A_SUB;
      a->value = 0 - a->value;
      return a->value ? 4 : 0;
    }
    return 4;
  }
  a->d = or_stack(w, 0);
  if (up && next && (next & 0xffc00000) == (w & 0xff800000) &&
      bits(next, 0, 5) == bits(w, 0, 5) && bits(next, 5, 5) == bits(w, 0, 5)) {
    a->value += bits(next, 10, 12);
    return 8;
  }
  return 4;
}
/* and, orr, eor and ands with an unbroken run of ones, turned around. */
static unsigned bits_number(uint32_t w, Arm *a) {
  static const ArmOp op[] = {A_AND, A_OR, A_XOR, A_AND};
  const unsigned turn = bits(w, 16, 6), ones = bits(w, 10, 6) + 1;
  a->op = op[bits(w, 29, 2)];
  a->flags = bits(w, 29, 2) == 3;
  a->number = true;
  if (ones == 64 || a->d == A_ZERO)
    return 0;
  const uint64_t run = (UINT64_C(1) << ones) - 1;
  a->value = turn ? run >> turn | run << (64 - turn) : run;
  return 4;
}
static unsigned on_registers(uint32_t w, Arm *a) {
  const uint32_t kind = w & 0xffe0fc00;
  switch (kind) {
  case 0x8b000000:
  case 0xab000000:
    a->op = A_ADD;
    a->flags = kind == 0xab000000;
    return 4;
  case 0xcb000000:
  case 0xeb000000:
    a->op = A_SUB;
    a->flags = kind == 0xeb000000;
    return 4;
  case 0x8b000400:
  case 0x8b000800:
  case 0x8b000c00:
    a->op = A_ADD;
    a->shift = (unsigned char)bits(w, 10, 6);
    return 4;
  case 0x8a000000:
  case 0xea000000:
    a->op = A_AND;
    a->flags = kind == 0xea000000;
    return 4;
  case 0xaa000000:
    a->op = A_OR;
    return 4;
  case 0xca000000:
    a->op = A_XOR;
    return 4;
  case 0xaa200000:
    a->op = A_NOT;
    return a->n == A_ZERO ? 4 : 0;
  case 0x2a000000: /* mov of 32 bits */
    a->op = A_EXTEND;
    a->bytes = 4;
    if (a->n != A_ZERO)
      return 0;
    a->n = a->m;
    return 4;
  case 0x9ac00800:
    a->op = A_UDIV;
    return 4;
  case 0x9ac00c00:
    a->op = A_SDIV;
    return 4;
  case 0x9ac02000:
    a->op = A_SHL;
    return 4;
  case 0x9ac02400:
    a->op = A_SHR;
    return 4;
  case 0x9ac02800:
    a->op = A_SAR;
    return 4;
  case 0x9b007c00:
    a->op = A_MUL;
    return 4;
  case 0x9bc07c00:
    a->op = A_HIGH;
    return 4;
  default:
    break;
  }
  if ((w & 0xffe08000) == 0x9b008000) {
    a->op = A_REST;
    return a->a != A_ZERO ? 4 : 0;
  }
  if ((w & 0xffff0fe0) == 0x9a9f07e0) {
    a->op = A_SET;
    a->cc = (unsigned char)(bits(w, 12, 4) ^ 1);
    return a->cc < 14 ? 4 : 0;
  }
  return 0;
}
/* Shifts by a constant, and the low bytes of a register. */
static unsigned fields(uint32_t w, Arm *a) {
  const unsigned turn = bits(w, 16, 6), last = bits(w, 10, 6);
  const uint32_t kind = w & 0xffc00000;
  a->number = true;
  if (kind == 0x53000000 || (kind == 0x93400000 && !turn)) {
    a->op = A_EXTEND;
    a->sign = kind == 0x93400000;
    a->bytes = (unsigned char)((last + 1) / 8);
    return !turn && (last == 7 || last == 15 || (last == 31 && a->sign)) ? 4
                                                                         : 0;
  }
  if (last == 63 && turn) {
    a->op = kind == 0x93400000 ? A_SAR : A_SHR;
    a->value = turn;
    return 4;
  }
  a->op = A_SHL;
  a->value = 63 - last;
  return kind == 0xd3400000 && turn == last + 1 ? 4 : 0;
}
static unsigned memory(uint32_t w, Arm *a) {
  const unsigned size = bits(w, 30, 2), what = bits(w, 22, 2);
  a->op = what ? A_LOAD : A_STORE;
  a->sign = what == 2;
  a->bytes = (unsigned char)(1 << size);
  a->n = or_stack(w, 5);
  if (what == 3 || (what == 2 && size == 3) || (what && a->d == A_ZERO))
    return 0;
  if (w >> 24 & 1) {
    a->number = true;
    a->value = (uint64_t)bits(w, 10, 12) << size;
    return 4;
  }
  a->indexed = true;
  a->shift = (unsigned char)size;
  return bits(w, 10, 6) == (size ? 0x1e : 0x1a) && bits(w, 21, 1) &&
                 a->m != A_ZERO
             ? 4
             : 0;
}
/* Those that are only known together, by all their bytes. */
static const uint32_t fill[] = {0xf800841f, 0xf1000463, 0x54ffffc1},
                      copy[] = {0xf8408430, 0xf8008410, 0xf1000463, 0x54ffffa1},
                      put[] = {
                          0xd2800008, 0xeb020021, 0x54000503, 0xeb04003f,
                          0x540004c3, 0x8b020000, 0xd2800028, 0xf100409f,
                          0x54000163, 0xd1004085, 0xd2800002, 0x3ce26860,
                          0x3ca26800, 0x91004042, 0xeb05005f, 0x54ffff83,
                          0x3ce56860, 0x3ca56800, 0x14000018, 0x361800e4,
                          0xd1002085, 0xf9400062, 0xf8656866, 0xf9000002,
                          0xf8256806, 0x14000011, 0x361000e4, 0xd1001085,
                          0xb9400062, 0xb8656866, 0xb9000002, 0xb8256806,
                          0x1400000a, 0xb4000124, 0xd1000485, 0xd341fc87,
                          0x39400062, 0x38656866, 0x38676869, 0x39000002,
                          0x38256806, 0x38276809,
};
/* The operations that only read bytes, as native/arm64/bulk.c explains them.
   Each is one step here, and known by all of its words. */
static const uint32_t find_arm64[] = {
    0xeb01007f, 0x9a813068, 0x540003c2, 0x4e010c41, 0xcb030026, 0xd1004025,
    0xf10040df, 0x54000223, 0x3ce86800, 0x6e218c00, 0x0f0c8400, 0x9e660006,
    0xb5000106, 0x91004108, 0xeb05011f, 0x54ffff29, 0xeb01011f, 0x540001e2,
    0xaa0503e8, 0x17fffff5, 0xdac000c6, 0xdac010c6, 0x8b460908, 0x14000009,
    0x12001c42, 0xeb01011f, 0x540000c2, 0x38686806, 0x6b0200df, 0x54000060,
    0x91000508, 0x17fffffa,
};
static const uint32_t count_arm64[] = {
    0xd2800008, 0xeb030021, 0x54000369, 0x4e010c41, 0x8b030007, 0x92400c29,
    0xd344fc25, 0xb40001e5, 0x52801fe6, 0xeb0600bf, 0x9a8630a5, 0xcb051021,
    0x6f00e402, 0x3cc104e0, 0x6e218c00, 0x6e208442, 0xf10004a5, 0x54ffff81,
    0x6e303842, 0x1e260046, 0x8b060108, 0x17fffff1, 0x12001c42, 0xb40000c9,
    0x384014e6, 0x6b0200df, 0x9a881508, 0xd1000529, 0x17fffffb,
};
static const uint32_t eq_arm64[] = {
    0xd2800008, 0xeb03003f, 0x54000341, 0xd2800006, 0xf1004025, 0x540001c3,
    0x3ce66800, 0x3ce66841, 0x6e218c00, 0x6e31a800, 0x1e260007, 0x34000227,
    0x910040c6, 0xeb0500df, 0x54ffff09, 0xeb0100df, 0x54000162, 0xaa0503e6,
    0x17fffff4, 0xeb0100df, 0x540000e2, 0x38666805, 0x38666847, 0x910004c6,
    0x6b0700bf, 0x54ffff40, 0x14000002, 0xd2800028,
};
static const uint32_t prefix_arm64[] = {
    0xd2800008, 0xeb03003f, 0x54000343, 0xd2800006, 0xf1004065, 0x540001c3,
    0x3ce66800, 0x3ce66841, 0x6e218c00, 0x6e31a800, 0x1e260007, 0x34000227,
    0x910040c6, 0xeb0500df, 0x54ffff09, 0xeb0300df, 0x54000162, 0xaa0503e6,
    0x17fffff4, 0xeb0300df, 0x540000e2, 0x38666805, 0x38666847, 0x910004c6,
    0x6b0700bf, 0x54ffff40, 0x14000002, 0xd2800028,
};
static bool is(const unsigned char *code, size_t n, const uint32_t *want,
               size_t words) {
  if (n / 4 < words)
    return false;
  for (size_t k = 0; k < words; k++)
    if (word(code + 4 * k) != want[k])
      return false;
  return true;
}
/* smulh x17, n, m; mul d, n, m; cmp x17, d, asr 63: the upper half of the exact
   product is the sign of the lower one, or 64 bits do not hold it. */
static unsigned signed_product(const unsigned char *code, size_t n, Arm *a) {
  const uint32_t w = word(code);
  enum { HIGH = 17 };
  if (n < 12 || a->d != HIGH || a->n == HIGH || a->m == HIGH)
    return 0;
  const uint32_t low = word(code + 4), test = word(code + 8),
                 d = bits(low, 0, 5);
  if ((low & 0xffffffe0) != (0x9b007c00 | (w & 0x001f03e0)) || d == HIGH ||
      test != (0xeb80fc1f | d << 16 | HIGH << 5))
    return 0;
  a->op = A_PRODUCT;
  a->d = (unsigned char)d;
  a->flags = true;
  return 12;
}
/* A branch with a condition, or the opposite one past a jump that goes further
   than such a branch can. */
static unsigned branch(const unsigned char *code, size_t n, Arm *a) {
  const uint32_t w = word(code), next = n >= 8 ? word(code + 4) : 0;
  a->op = A_BRANCH;
  a->cc = (unsigned char)bits(w, 0, 4);
  a->distance = distance(w, 5, 19);
  if (a->cc >= 14)
    return 0;
  if (a->distance != 8 || next >> 26 != 5)
    return 4;
  const int32_t far = distance(next, 0, 26) + 4;
  if (far >= -(1 << 20) && far < 1 << 20)
    return 4;
  a->cc ^= 1;
  a->distance = far;
  return 8;
}
unsigned decode_arm64(const unsigned char *code, size_t n, Arm *a) {
  if (n < 4)
    return 0;
  const uint32_t w = word(code);
  *a = (Arm){.d = (unsigned char)bits(w, 0, 5),
             .n = (unsigned char)bits(w, 5, 5),
             .m = (unsigned char)bits(w, 16, 5),
             .a = (unsigned char)bits(w, 10, 5)};
  if (is(code, n, fill, sizeof fill / 4))
    return a->op = A_FILL, (unsigned)sizeof fill;
  if (is(code, n, copy, sizeof copy / 4))
    return a->op = A_COPY, (unsigned)sizeof copy;
  if (w == *find_arm64 && is(code, n, find_arm64, sizeof find_arm64 / 4))
    return a->op = A_FIND, (unsigned)sizeof find_arm64;
  if (w == *count_arm64 && is(code, n, count_arm64, sizeof count_arm64 / 4))
    return a->op = A_COUNT, (unsigned)sizeof count_arm64;
  if (w == *eq_arm64 && is(code, n, eq_arm64, sizeof eq_arm64 / 4))
    return a->op = A_EQ, (unsigned)sizeof eq_arm64;
  if (w == *prefix_arm64 && is(code, n, prefix_arm64, sizeof prefix_arm64 / 4))
    return a->op = A_PREFIX, (unsigned)sizeof prefix_arm64;
  if ((w & 0xff800000) == 0xd2800000 || (w & 0xff800000) == 0x92800000) {
    if (w == *put && is(code, n, put, sizeof put / 4))
      return a->op = A_PUT, (unsigned)sizeof put;
    return a->d == A_ZERO ? 0 : constant(code, n, a);
  }
  if ((w & 0x9f800000) == 0x91000000)
    return sum_number(code, n, a);
  if ((w & 0x9fc00000) == 0x92400000)
    return bits_number(w, a);
  if ((w & 0xffe0fc00) == 0x9b407c00)
    return signed_product(code, n, a);
  if ((w & 0xffc00000) == 0xd3400000 || (w & 0xffc00000) == 0x93400000 ||
      (w & 0xffc00000) == 0x53000000)
    return fields(w, a);
  if ((w & 0x3e000000) == 0x38000000)
    return memory(w, a);
  if ((w & 0xff800000) == 0xa9000000) {
    a->op = w >> 22 & 1 ? A_LOAD_TWO : A_STORE_TWO;
    a->n = or_stack(w, 5);
    a->value = (uint64_t)(int64_t)(distance(w, 15, 7) * 2);
    return a->n == A_STACK ? 4 : 0;
  }
  if (w >> 26 == 5) {
    a->op = A_JUMP;
    a->distance = distance(w, 0, 26);
    return 4;
  }
  if ((w & 0xff000010) == 0x54000000)
    return branch(code, n, a);
  if (w == 0x94000000) /* complete once it is linked */
    return a->op = A_CALL, 4;
  if (w == 0xd65f03c0)
    return a->op = A_RETURN, 4;
  if (w == 0xd4200020)
    return a->op = A_STOP, 4;
  return on_registers(w, a);
}
