#include "arm64_machine.h"
#include "once.h"
#include <stdlib.h>
#include <string.h>
enum {
  LINK = 30,
  SP = 31,
  PLACES = 64,
  STACK = 1 << 21,
  FILE_IN = 5,
  FILE_OUT
};
unsigned char arm64_lent[ARM64_LENT];
enum { N = 8, Z = 4, C = 2, V = 1 };
typedef struct {
  uint64_t at, bytes;
  unsigned char *to;
  bool writable, mapped;
} Region;
typedef struct {
  uint64_t x[32]; /* 31 is the stack pointer */
  unsigned char v[32][16];
  uint64_t pc;
  unsigned flags;
  bool known; /* the flags have a value */
  Region region[PLACES];
  unsigned regions;
  const unsigned char *file;
  size_t file_bytes;
  uint64_t relocations, calls, symbols, strings;
  uint64_t text, text_bytes;
  int error;
  uint64_t taken; /* of the file that is read */
  ArmRun *run;
} Processor;
static bool wrong(Processor *p, const char *why) {
  if (!p->run->wrong)
    p->run->wrong = why;
  return false;
}
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  while (bytes--)
    v = v << 8 | at[bytes];
  return v;
}
static unsigned char *memory(Processor *p, uint64_t at, uint64_t bytes,
                             bool write) {
  for (unsigned k = 0; k < p->regions; k++) {
    const Region *r = &p->region[k];
    if (at >= r->at && bytes <= r->bytes && at - r->at <= r->bytes - bytes)
      return write && !r->writable ? NULL : r->to + (at - r->at);
  }
  return NULL;
}
static Region *region(Processor *p, uint64_t at, uint64_t bytes,
                      bool writable) {
  Region *r = NULL;
  for (unsigned k = 0; k < p->regions; k++)
    if (!p->region[k].to)
      r = &p->region[k];
  if (!r) {
    if (p->regions == PLACES)
      return NULL;
    r = &p->region[p->regions++];
  }
  *r = (Region){at, bytes, calloc(1, (size_t)bytes), writable, false};
  return r->to ? r : NULL;
}
static uint32_t bits(uint32_t w, unsigned from, unsigned n) {
  return w >> from & (n < 32 ? (1u << n) - 1 : ~0u);
}
static int64_t extended(uint64_t v, unsigned n) {
  const uint64_t sign = UINT64_C(1) << (n - 1);
  v &= sign * 2 - 1;
  return (int64_t)((v ^ sign) - sign);
}
/* A register, where 31 is 0. */
static uint64_t of(const Processor *p, unsigned r) {
  return r == 31 ? 0 : p->x[r];
}
static void put(Processor *p, unsigned r, uint64_t v, bool wide) {
  if (r != 31)
    p->x[r] = wide ? v : (uint32_t)v;
}
static uint64_t sum(Processor *p, uint64_t a, uint64_t b, unsigned carry,
                    bool wide, bool flags) {
  const unsigned top = wide ? 63 : 31;
  if (!wide)
    a = (uint32_t)a, b = (uint32_t)b;
  uint64_t r = a + b + carry;
  const bool c = wide ? r < a || (carry && r == a) : r >> 32;
  if (!wide)
    r = (uint32_t)r;
  if (flags) {
    p->flags = (r >> top & 1 ? N : 0) | (!r ? Z : 0) | (c ? C : 0) |
               ((~(a ^ b) & (a ^ r)) >> top & 1 ? V : 0);
    p->known = true;
  }
  return r;
}
static bool holds(Processor *p, unsigned cc, bool *is) {
  const unsigned f = p->flags;
  const bool n = f & N, z = f & Z, c = f & C, v = f & V;
  if (!p->known)
    return wrong(p, "flags without a value are read");
  switch (cc >> 1) {
  case 0:
    *is = z;
    break;
  case 1:
    *is = c;
    break;
  case 2:
    *is = n;
    break;
  case 3:
    *is = v;
    break;
  case 4:
    *is = c && !z;
    break;
  case 5:
    *is = n == v;
    break;
  case 6:
    *is = n == v && !z;
    break;
  default:
    *is = true;
    return true;
  }
  *is ^= cc & 1;
  return true;
}
/* The number in an operation on bits: `ones` + 1 ones in an element, turned to
   the right, and the element again and again. */
static bool repeated(uint32_t w, bool wide, uint64_t *mask) {
  const unsigned turn = bits(w, 16, 6), low = bits(w, 10, 6),
                 all = bits(w, 22, 1) << 6 | (~low & 63);
  unsigned length = 6;
  while (length && !(all >> length & 1))
    length--;
  const unsigned size = 1u << length, ones = low & (size - 1);
  if (!length || ones == size - 1 || (!wide && size == 64))
    return false;
  const unsigned r = turn & (size - 1);
  uint64_t v = (UINT64_C(1) << (ones + 1)) - 1;
  if (r)
    v = v >> r | v << (size - r);
  if (size < 64)
    v &= (UINT64_C(1) << size) - 1;
  for (unsigned k = size; k < 64; k *= 2)
    v |= v << k;
  *mask = wide ? v : (uint32_t)v;
  return true;
}
static uint64_t shifted(uint64_t v, unsigned kind, unsigned by, bool wide) {
  const unsigned size = wide ? 64 : 32;
  if (!wide)
    v = (uint32_t)v;
  if (!by)
    return v;
  if (kind == 0)
    return v << by;
  if (kind == 1)
    return v >> by;
  const uint64_t s = wide ? v : (uint64_t)extended(v, 32);
  if (kind == 2)
    return s >> by | (s >> 63 ? ~(UINT64_MAX >> by) : 0);
  return v >> by | v << (size - by);
}
static bool numbers(Processor *p, uint32_t w) {
  const bool wide = w >> 31;
  const unsigned d = bits(w, 0, 5), n = bits(w, 5, 5), op = bits(w, 29, 2);
  uint64_t v;
  switch (bits(w, 23, 3)) {
  case 2: { /* add and sub */
    const bool flags = op & 1, minus = op & 2;
    v = (uint64_t)bits(w, 10, 12) << (w >> 22 & 1 ? 12 : 0);
    const uint64_t a = p->x[n],
                   r = sum(p, a, minus ? ~v : v, minus, wide, flags);
    if (d == SP && !flags)
      p->x[SP] = wide ? r : (uint32_t)r;
    else
      put(p, d, r, wide);
    return true;
  }
  case 4: { /* and, orr, eor, ands */
    if (!repeated(w, wide, &v))
      return false;
    const uint64_t a = of(p, n), r = op == 1 ? a | v : op == 2 ? a ^ v : a & v;
    if (op == 3)
      sum(p, r, 0, 0, wide, true), p->flags &= N | Z;
    if (d == SP && op != 3)
      p->x[SP] = r;
    else
      put(p, d, r, wide);
    return true;
  }
  case 5: { /* movn, movz, movk */
    const unsigned at = bits(w, 21, 2) * 16;
    v = (uint64_t)bits(w, 5, 16) << at;
    if (op == 1 || (!wide && at > 16))
      return false;
    put(p, d,
        op == 0   ? ~v
        : op == 2 ? v
                  : (of(p, d) & ~(UINT64_C(0xffff) << at)) | v,
        wide);
    return true;
  }
  case 6: { /* a field with a sign, or without one, but not into another */
    const unsigned r = bits(w, 16, 6), s = bits(w, 10, 6),
                   size = wide ? 64 : 32;
    if (op == 1 || op == 3 || (w >> 22 & 1) != wide || r >= size || s >= size)
      return false;
    const uint64_t a = wide ? of(p, n) : (uint32_t)of(p, n);
    const unsigned many = s >= r ? s - r + 1 : s + 1,
                   to = s >= r ? 0 : size - r;
    v = s >= r ? a >> r : a;
    if (op == 0)
      v = (uint64_t)extended(v, many);
    else if (many < 64)
      v &= (UINT64_C(1) << many) - 1;
    put(p, d, v << to, wide);
    return true;
  }
  default:
    return false;
  }
}
static uint64_t high(uint64_t a, uint64_t b) {
  const uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32,
                 low = al * bl, x = ah * bl + (low >> 32),
                 y = al * bh + (uint32_t)x;
  return ah * bh + (x >> 32) + (y >> 32);
}
static uint64_t divided(uint64_t a, uint64_t b, bool sign, bool wide) {
  if (!wide) {
    a = sign ? (uint64_t)extended(a, 32) : (uint32_t)a;
    b = sign ? (uint64_t)extended(b, 32) : (uint32_t)b;
  }
  if (!b)
    return 0;
  if (!sign)
    return a / b;
  const bool minus = (a ^ b) >> 63;
  const uint64_t q = (a >> 63 ? 0 - a : a) / (b >> 63 ? 0 - b : b);
  return minus ? 0 - q : q;
}
static bool registers(Processor *p, uint32_t w) {
  const bool wide = w >> 31;
  const unsigned d = bits(w, 0, 5), n = bits(w, 5, 5), m = bits(w, 16, 5),
                 op = bits(w, 29, 2), by = bits(w, 10, 6),
                 size = wide ? 64 : 32;
  const uint64_t a = of(p, n);
  const uint32_t kind = bits(w, 24, 5);
  if (kind == 0x0a) { /* on bits */
    if (by >= size)
      return false;
    uint64_t b = shifted(of(p, m), bits(w, 22, 2), by, wide);
    if (w >> 21 & 1)
      b = ~b;
    const uint64_t r = op == 1 ? a | b : op == 2 ? a ^ b : a & b;
    if (op == 3)
      sum(p, r, 0, 0, wide, true), p->flags &= N | Z;
    put(p, d, r, wide);
    return true;
  }
  if (kind == 0x0b && !(w >> 21 & 1)) { /* add and sub */
    if (by >= size || bits(w, 22, 2) == 3)
      return false;
    const uint64_t b = shifted(of(p, m), bits(w, 22, 2), by, wide);
    put(p, d, sum(p, a, op & 2 ? ~b : b, op >> 1, wide, op & 1), wide);
    return true;
  }
  if (kind == 0x0b && !bits(w, 22, 2)) { /* the same with a part of the last */
    const unsigned part = bits(w, 13, 3), left = bits(w, 10, 3);
    const uint64_t first = n == SP ? p->x[SP] : a;
    uint64_t b = of(p, m);
    if (left > 4)
      return false;
    if ((part & 3) != 3)
      b = part & 4 ? (uint64_t)extended(b, 8u << (part & 3))
                   : b & ((UINT64_C(1) << (8u << part)) - 1);
    b <<= left;
    const uint64_t r = sum(p, first, op & 2 ? ~b : b, op >> 1, wide, op & 1);
    if (d == SP && !(op & 1))
      p->x[SP] = r;
    else
      put(p, d, r, wide);
    return true;
  }
  if (kind == 0x1b && !op) { /* products */
    const unsigned form = bits(w, 21, 3), plus = bits(w, 10, 5);
    const bool minus = w >> 15 & 1;
    const uint64_t b = of(p, m);
    if (!form)
      put(p, d, minus ? of(p, plus) - a * b : of(p, plus) + a * b, wide);
    else if (wide && !minus && plus == 31 && (form == 2 || form == 6))
      put(p, d,
          high(a, b) - (form == 2 ? (a >> 63 ? b : 0) + (b >> 63 ? a : 0) : 0),
          true);
    else
      return false;
    return true;
  }
  if (kind != 0x1a)
    return false;
  const unsigned form = bits(w, 21, 3), cc = bits(w, 12, 4);
  if (form == 6 && op == 2 && !m) { /* one register, turned around */
    const unsigned what = bits(w, 10, 6);
    uint64_t r = 0;
    if (what == 4) { /* how many zeros come first */
      while (r < size && !(a >> (size - 1 - r) & 1))
        r++;
    } else if (!what) {
      for (unsigned k = 0; k < size; k++)
        r |= (a >> k & 1) << (size - 1 - k);
    } else if (what < 4 && (wide || what < 3)) { /* bytes of 2, 4 or 8 */
      const unsigned within = (1u << what) - 1;
      for (unsigned k = 0; k < size / 8; k++)
        r |= (a >> 8 * k & 255) << 8 * (k ^ within);
    } else
      return false;
    put(p, d, r, wide);
    return true;
  }
  bool is;
  if (form == 6 && !op) { /* two registers */
    const uint64_t b = of(p, m);
    const unsigned what = bits(w, 10, 6);
    if (what == 2 || what == 3)
      put(p, d, divided(a, b, what == 3, wide), wide);
    else if (what >= 8 && what < 12)
      put(p, d, shifted(a, what - 8, (unsigned)b & (size - 1), wide), wide);
    else
      return false;
    return true;
  }
  if (form == 4 && !(op & 1) && !(w >> 11 & 1)) { /* one of two */
    uint64_t b = of(p, m);
    if (!holds(p, cc, &is))
      return true;
    b = op & 2 ? ~b : b;
    put(p, d, is ? a : b + (w >> 10 & 1), wide);
    return true;
  }
  if (form == 2 && (op & 1) && !(w & 0x410)) { /* compared if cc holds */
    const uint64_t b = w >> 11 & 1 ? m : of(p, m);
    if (!holds(p, cc, &is))
      return true;
    if (is)
      sum(p, a, op & 2 ? ~b : b, op >> 1, wide, true);
    else
      p->flags = bits(w, 0, 4);
    return true;
  }
  return false;
}
static bool access(Processor *p, uint64_t at, unsigned n, unsigned bytes,
                   unsigned what, unsigned r, bool vector) {
  const bool store = !what;
  unsigned char *m = memory(p, at, bytes, store);
  if (n == SP && p->x[SP] % 16)
    return wrong(p, "the stack pointer is no multiple of 16");
  if (!m)
    return wrong(p, "memory is reached that is not the program's");
  if (vector) {
    memcpy(store ? m : p->v[r], store ? p->v[r] : m, bytes);
  } else if (store) {
    const uint64_t v = of(p, r);
    for (unsigned k = 0; k < bytes; k++)
      m[k] = (unsigned char)(v >> 8 * k);
  } else {
    uint64_t v = get(m, bytes);
    if (what > 1)
      v = (uint64_t)extended(v, 8 * bytes);
    put(p, r, v, what != 3);
  }
  return true;
}
static bool moves(Processor *p, uint32_t w) {
  const unsigned r = bits(w, 0, 5), n = bits(w, 5, 5);
  uint64_t at = p->x[n];
  const bool vector = w >> 26 & 1;
  if (bits(w, 27, 3) == 5) { /* two at once: after, at an offset, before */
    const unsigned how = bits(w, 23, 3);
    const unsigned bytes = w >> 30 ? 8 : 4;
    const int64_t by = extended(bits(w, 15, 7), 7) * bytes;
    if (w >> 30 & 1 || vector || !how || how > 3)
      return false;
    if (how != 1)
      at += (uint64_t)by;
    if (access(p, at, n, bytes, w >> 22 & 1, r, false))
      access(p, at + bytes, n, bytes, w >> 22 & 1, bits(w, 10, 5), false);
    if (how != 2)
      p->x[n] = how == 1 ? at + (uint64_t)by : at;
    return true;
  }
  if (bits(w, 27, 3) != 7)
    return false;
  unsigned size = w >> 30, what = bits(w, 22, 2);
  if (vector) {
    if (size || what < 2)
      return false;
    size = 4;
    what -= 2;
  } else if (size == 3 && what > 1)
    return false;
  else if (size == 2 && what == 3)
    return false;
  if (w >> 24 & 1)
    at += (uint64_t)bits(w, 10, 12) << size;
  else if (w >> 21 & 1) {
    const unsigned part = bits(w, 13, 3); /* all of the index or its half */
    if (bits(w, 10, 2) != 2 || (part != 3 && part != 2))
      return false;
    const uint64_t index = of(p, bits(w, 16, 5));
    at += (part == 2 ? (uint32_t)index : index) << (w >> 12 & 1 ? size : 0);
  } else {
    const uint64_t by = (uint64_t)extended(bits(w, 12, 9), 9);
    const unsigned how = bits(w, 10, 2);
    if (how == 2)
      return false;
    if (how != 1)
      at += by;
    if (how)
      p->x[n] += by;
  }
  access(p, at, n, 1u << size, what, r, vector);
  return true;
}
/* What libSystem does for a program, and what any function of it may change. */
static bool system_call(Processor *p, const char *name) {
  static const uint64_t errno_at = UINT64_C(0x300000000);
  ArmRun *run = p->run;
  uint64_t r = 0;
  if (p->x[SP] % 16)
    return wrong(p, "the stack pointer is no multiple of 16 at a call");
  if (!strcmp(name, "__exit")) {
    run->status = (int)(p->x[0] & 255);
    p->pc = 0;
    return true;
  }
  if (!strcmp(name, "_openat")) {
    /* The mode stands on the stack, where this system has what is variable. */
    const unsigned char *path = memory(p, p->x[1], 1, false),
                        *mode = memory(p, p->x[SP], 8, false);
    const uint32_t flags = (uint32_t)p->x[2];
    const bool makes = flags == 0x1020b05;
    size_t n = 0;
    while (path && path[n] && n < 60)
      path = memory(p, p->x[1], ++n + 1, false);
    if ((int)p->x[0] != -2 || !path || path[n] ||
        (!makes && flags != 0x1020104) || !mode ||
        (makes && get(mode, 4) != 0666))
      return wrong(p, "a file is opened in another way");
    if (makes) {
      memcpy(run->made[0], path, n + 1);
      memset(run->made[1], 0, sizeof run->made[1]);
      r = FILE_OUT;
    } else if (run->file && !strcmp((const char *)path, run->file)) {
      p->taken = 0;
      r = FILE_IN;
    } else {
      p->error = 2;
      r = UINT32_MAX;
    }
  } else if (!strcmp(name, "_fstat")) {
    unsigned char *to = memory(p, p->x[1], 144, true);
    if (p->x[0] != FILE_IN || !to)
      return wrong(p, "no file is asked about");
    memset(to, 0xa5, 144);
    to[4] = 0xa4, to[5] = 0x81; /* a file with the mode 0644 */
  } else if (!strcmp(name, "_close")) {
    if (p->x[0] != FILE_IN && p->x[0] != FILE_OUT)
      return wrong(p, "what is closed was not opened");
  } else if (!strcmp(name, "_clock_gettime")) {
    unsigned char *to = memory(p, p->x[1], 16, true);
    if (p->x[0] != 6 || !to)
      return wrong(p, "another clock is asked");
    memset(to, 0, 16);
    to[0] = 3, to[8] = 7;
  } else if (!strcmp(name, "_read") && p->x[0] == FILE_IN) {
    const uint64_t left = strlen(run->content) - p->taken;
    r = p->x[2] < left ? p->x[2] : left;
    unsigned char *to = memory(p, p->x[1], p->x[2], true);
    if (!to)
      return wrong(p, "a read is not into the program's memory");
    memcpy(to, run->content + p->taken, (size_t)r);
    p->taken += r;
  } else if (!strcmp(name, "_write") && p->x[0] == FILE_OUT) {
    const unsigned char *from = memory(p, p->x[1], p->x[2], false);
    const size_t have = strlen(run->made[1]);
    if (!from || !p->x[2] || p->x[2] >= sizeof run->made[1] - have)
      return wrong(p, "a write is not of the program's memory");
    /* Only a part, so that the rest is asked for again. */
    r = p->x[2] > 1 ? p->x[2] / 2 : 1;
    memcpy(run->made[1] + have, from, (size_t)r);
  } else if (!strcmp(name, "_write")) {
    const uint64_t to = p->x[0] - 1, bytes = p->x[2];
    const unsigned char *from = memory(p, p->x[1], bytes, false);
    if (to > 1 || !from ||
        bytes > sizeof run->output[to] - run->written[to] - 1)
      return wrong(p, "a write is not of the program's memory");
    memcpy(run->output[to] + run->written[to], from, (size_t)bytes);
    run->written[to] += (size_t)bytes;
    r = bytes;
  } else if (!strcmp(name, "_read")) {
    uint64_t bytes = p->x[2];
    unsigned char *to = memory(p, p->x[1], bytes, true);
    if (p->x[0] || !to)
      return wrong(p, "a read is not into the program's memory");
    if (bytes > run->input_bytes)
      bytes = run->input_bytes;
    if (bytes)
      memcpy(to, run->input, (size_t)bytes);
    run->input += bytes;
    run->input_bytes -= (size_t)bytes;
    r = bytes;
  } else if (!strcmp(name, "_mmap")) {
    const uint64_t bytes = p->x[1];
    if (p->x[0] || !bytes || bytes > 1 << 26 || (int)p->x[2] != 3 ||
        (int)p->x[3] != 0x1002 || (int)p->x[4] != -1 || p->x[5])
      return wrong(p, "a mapping is not what a runtime asks for");
    if (++run->maps == run->fail_map) {
      p->error = 12;
      r = UINT64_MAX;
    } else {
      /* Nothing lies next to it. */
      r = UINT64_C(0x400000000) + run->maps * (UINT64_C(1) << 28);
      Region *m = region(p, r, bytes, true);
      if (!m)
        return wrong(p, "too many mappings for this test");
      m->mapped = true;
    }
  } else if (!strcmp(name, "_munmap")) {
    Region *m = NULL;
    for (unsigned k = 0; k < p->regions; k++)
      if (p->region[k].to && p->region[k].mapped &&
          p->region[k].at == p->x[0] && p->region[k].bytes == p->x[1])
        m = &p->region[k];
    if (!m)
      return wrong(p, "what is unmapped was not mapped so");
    free(m->to);
    *m = (Region){0};
    run->unmaps++;
  } else if (!strcmp(name, "___error")) {
    Region *m =
        memory(p, errno_at, 4, false) ? NULL : region(p, errno_at, 4, true);
    unsigned char *at = memory(p, errno_at, 4, true);
    (void)m;
    if (!at)
      return wrong(p, "too many mappings for this test");
    at[0] = (unsigned char)p->error;
    r = errno_at;
  } else if (!strcmp(name, "_sigaction")) {
    const unsigned char *n = memory(p, p->x[1], 16, false);
    if ((p->x[0] != 13 && p->x[0] != 25) || !n || get(n, 8) != 1 || p->x[2])
      return wrong(p, "a signal is not ignored as it must be");
  } else
    return wrong(p, "a function of the system that no program needs");
  for (unsigned k = 1; k <= 17; k++)
    p->x[k] = UINT64_C(0xbadc0de000000000) + k;
  memset(p->v, 0xa5, 8 * sizeof *p->v);
  p->x[0] = r;
  p->known = false;
  unsigned char *below = memory(p, p->x[SP] - 1024, 1024, true);
  if (!below)
    return wrong(p, "a call has no stack");
  memset(below, 0xa5, 1024);
  p->pc = p->x[LINK];
  return true;
}
/* Where a call goes that the linker would complete. */
static const char *called(const Processor *p, uint64_t at) {
  for (uint64_t k = 0; k < p->calls; k++) {
    const unsigned char *r = p->file + p->relocations + 8 * k;
    if (get(r, 4) == at) {
      const uint64_t symbol = get(r + 4, 4) & 0xffffff;
      return (const char *)p->file + p->strings +
             get(p->file + p->symbols + 16 * symbol, 4);
    }
  }
  return NULL;
}
static bool jumps(Processor *p, uint32_t w) {
  const uint64_t here = p->pc - 4;
  bool is = true;
  uint64_t to = 0;
  if (bits(w, 26, 5) == 5) {
    to = here + (uint64_t)extended(bits(w, 0, 26), 26) * 4;
    if (w >> 31) {
      const char *name = called(p, here - p->text);
      p->x[LINK] = p->pc;
      if (name)
        return system_call(p, name);
    }
  } else if (w >> 24 == 0x54 && !(w & 16)) {
    if (!holds(p, bits(w, 0, 4), &is))
      return true;
    to = here + (uint64_t)extended(bits(w, 5, 19), 19) * 4;
  } else if (bits(w, 25, 6) == 0x1a) {
    const uint64_t v = of(p, bits(w, 0, 5));
    is = (w >> 31 ? !v : !(uint32_t)v) != (w >> 24 & 1);
    to = here + (uint64_t)extended(bits(w, 5, 19), 19) * 4;
  } else if (bits(w, 25, 6) == 0x1b) {
    const unsigned bit = w >> 31 << 5 | bits(w, 19, 5);
    is = (of(p, bits(w, 0, 5)) >> bit & 1) == (w >> 24 & 1);
    to = here + (uint64_t)extended(bits(w, 5, 14), 14) * 4;
  } else if ((w & 0xfffffc1f) == 0xd65f0000)
    to = p->x[bits(w, 5, 5)];
  else if ((w & 0xffe0001f) == 0xd4200000)
    return wrong(p, "the program stopped at brk");
  else
    return w == 0xd503201f;
  if (is)
    p->pc = to;
  return true;
}
static bool step(Processor *p) {
  const unsigned char *at = memory(p, p->pc, 4, false);
  if (p->pc % 4 || !at || p->pc - p->text >= p->text_bytes)
    return wrong(p, "the program left its code");
  const uint32_t w = (uint32_t)get(at, 4), kind = bits(w, 25, 4);
  p->pc += 4;
  const bool known = kind == 8 || kind == 9     ? numbers(p, w)
                     : kind == 10 || kind == 11 ? jumps(p, w)
                     : (kind & 5) == 4          ? moves(p, w)
                     : (kind & 7) == 5          ? registers(p, w)
                     : (kind & 7) == 7          ? arm64_vector(w, p->x, p->v)
                                                : false;
  return known || wrong(p, "an instruction is not known here");
}
bool arm64_run(const Object *o, ArmRun *run) {
  static const uint64_t base = UINT64_C(0x100000000),
                        stack = UINT64_C(0x16f000000);
  enum { COMMANDS = 32, SEGMENT = 72, SECTION = 80 };
  Processor p = {.file = o->bytes, .file_bytes = o->size, .run = run};
  const unsigned char *s = o->bytes + COMMANDS + SEGMENT;
  const unsigned char *names = s + SECTION + 24;
  run->wrong = NULL;
  run->written[0] = run->written[1] = 0;
  run->maps = run->unmaps = 0;
  run->steps = 0;
  run->status = -1;
  p.text = base;
  p.text_bytes = get(s + 40, 8);
  p.relocations = get(s + 56, 4);
  p.calls = get(s + 60, 4);
  p.symbols = get(names + 8, 4);
  p.strings = get(names + 16, 4);
  Region *r = region(&p, base, p.text_bytes, false);
  bool ok = r != NULL;
  if (ok)
    memcpy(r->to, o->bytes + get(s + 48, 4), (size_t)p.text_bytes);
  for (uint64_t k = 0; k < get(names + 12, 4); k++) {
    const unsigned char *n = o->bytes + p.symbols + 16 * k;
    if (!strcmp((const char *)o->bytes + p.strings + get(n, 4),
                run->entry ? run->entry : "_main"))
      p.pc = base + get(n + 8, 8);
  }
  if (!p.pc)
    wrong(&p, "nothing has the name of what is called");
  r = region(&p, stack, STACK, true);
  ok &= r != NULL;
  if (ok)
    memset(r->to, 0xa5, STACK);
  for (unsigned k = 0; k < SP; k++)
    p.x[k] = UINT64_C(0xbadc0de100000000) + k;
  /* The names of the program and of its arguments, and where each starts. */
  enum { WORDS = STACK - 2048, NAMES = STACK - 1024 };
  const uint64_t top = stack + STACK - 4096;
  p.x[0] = run->count + 1;
  p.x[1] = stack + WORDS;
  for (unsigned k = 0, at = NAMES; ok && k <= run->count; k++) {
    const char *name = k ? run->arguments[k - 1] : "program";
    for (unsigned j = 0; j < 8; j++)
      r->to[WORDS + 8 * k + j] = (unsigned char)((stack + at) >> 8 * j);
    memcpy(r->to + at, name, strlen(name) + 1);
    at += (unsigned)strlen(name) + 1;
  }
  Region *lent = NULL;
  if (run->entry) {
    memcpy(p.x, run->given, sizeof run->given);
    if (ok)
      memcpy(r->to + STACK - 4096, run->stack, sizeof run->stack);
    lent = region(&p, ARM64_LENT_AT, ARM64_LENT, true);
    ok &= lent != NULL;
    if (ok)
      memcpy(lent->to, arm64_lent, ARM64_LENT);
  }
  enum { BACK = 0x10 }; /* only a function of a library may go there */
  p.x[LINK] = BACK;
  p.x[SP] = top;
  const uint64_t most = run->most ? run->most : UINT64_C(1) << 26;
  while (ok && p.pc && !run->wrong && !(run->entry && p.pc == BACK)) {
    if (run->steps++ == most) {
      wrong(&p, "the program does not end");
      break;
    }
    step(&p);
  }
  if (!ok)
    wrong(&p, "no memory for the test");
  else if (run->entry && !run->wrong) {
    bool kept = p.x[SP] == top;
    for (unsigned k = 18; k < SP - 1; k++)
      kept &= p.x[k] == UINT64_C(0xbadc0de100000000) + k;
    if (!kept)
      wrong(&p, "a register of the caller has changed");
    memcpy(arm64_lent, lent->to, ARM64_LENT);
    memcpy(run->answer, p.x, sizeof run->answer);
  }
  for (unsigned k = 0; k < p.regions; k++)
    free(p.region[k].to);
  run->output[0][run->written[0]] = run->output[1][run->written[1]] = 0;
  return !run->wrong;
}
const char *arm64_differs(const Program *p, const char *want, unsigned maps) {
  static ArmRun run;
  Object o;
  Error e;
  const char *why = NULL;
  if (!emit_once(p, find_target("aarch64-macos"), &o, &e))
    return e.message;
  for (unsigned k = 0; k <= maps && !why; k++) {
    run = (ArmRun){.fail_map = k};
    if (!arm64_run(&o, &run))
      why = run.wrong;
    else if (k ? strncmp(run.output[0], "E406 ", 5) != 0
               : strcmp(run.output[0], want) != 0)
      why = "it prints something else";
    else if (run.written[1] || run.status != (k || *want == 'E'))
      why = "it ends in another way";
    else if (run.maps != (k ? k : maps))
      why = "another number of mappings";
  }
  free_object(&o);
  return why;
}
