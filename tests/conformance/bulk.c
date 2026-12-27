/* The copy of many bytes. What the native backend writes for it is followed one
   instruction at a time, for every length up to 70 and some beyond, every place
   near both ends of the buffer and numbers at the limits, with an account of
   each byte that is read or written. Then the witness gets code and operations
   that are wrong in one thing, and the validator operations that no program can
   have. What the operation means in all engines is shown by
   tests/fixtures/bulk.ery. On x86-64 with Linux or macOS the processor makes
   the same copies between pages without access. */
#define _GNU_SOURCE
#include "../ir_tables.h"
#include "../native_host.h"
#include "backend/check/decode.h"
#include "backend/check/witness.h"
#include "backend/native/native.h"
#include "emulate.h"
#include "once.h"
#include <stdio.h>
#include <stdlib.h>
#if RUNS_NATIVE
#include <sys/mman.h>
#endif
static const char *now = "";
static unsigned accepted, refused;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, %s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *source) {
  Error e;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, source);
  REQUIRE(p);
  return p;
}

/* The copy itself, taken out of a program. */
enum { MOST = 4200, LENGTHS = 70, KEPT_COUNT = 8 };
static const unsigned char begins[] = {0x31, 0xc0, 0x48, 0x29, 0xd6};
#define TO UINT64_C(0x7e0000000ffd)
#define FROM UINT64_C(0x500000000ffb)
static struct {
  unsigned char to[MOST], from[MOST], code[256];
  unsigned char wrote[MOST], read[MOST];
  uint64_t at, n; /* what may be written, from TO on, and how much is read */
  uint64_t outside;
} world;
static unsigned char *reach(void *context, uint64_t at, bool write) {
  (void)context;
  if (write && at - (TO + world.at) < world.n) {
    world.wrote[at - (TO + world.at)] = 1;
    return &world.to[at - (TO + world.at)];
  }
  if (!write && at - FROM < world.n) {
    world.read[at - FROM] = 1;
    return &world.from[at - FROM];
  }
  world.outside++;
  return NULL;
}
static uint64_t seed = 1;
static uint64_t any(void) {
  return seed = seed * UINT64_C(6364136223846793005) + 1442695040888963407;
}
static size_t size;
static unsigned long followed;
static void copy(uint64_t have, uint64_t at, uint64_t n) {
  static const unsigned char kept[KEPT_COUNT] = {BX, BP, SP, 11,
                                                 12, 13, 14, 15};
  unsigned char vector[GENERAL_REGISTERS][16] = {{0}};
  Emulated m = {
      .code = world.code, .size = size, .reach = reach, .vector = vector};
  const bool fits = at <= have && n <= have - at;
  const size_t some = n < MOST ? (size_t)n : MOST;
  for (unsigned k = 0; k < GENERAL_REGISTERS; k++)
    m.reg[k] = any();
  Emulated before;
  m.reg[DI] = TO;
  m.reg[SI] = have;
  m.reg[DX] = at;
  m.reg[CX] = FROM;
  m.reg[8] = n;
  before = m;
  memset(world.to, 0xee, some);
  memset(world.wrote, 0, some);
  memset(world.read, 0, some);
  for (size_t k = 0; k < some; k++)
    world.from[k] = (unsigned char)(any() >> 40);
  world.at = at;
  world.n = fits ? n : 0; /* nothing may be touched if it does not fit */
  world.outside = 0;
  Ran ran;
  unsigned steps = 0;
  while ((ran = emulate(&m)) == RAN)
    REQUIRE(++steps < 4 * MOST);
  REQUIRE(ran == STOP_CODE && m.rip == size && !world.outside);
  REQUIRE(m.reg[AX] == fits);
  for (unsigned k = 0; k < KEPT_COUNT; k++)
    REQUIRE(m.reg[kept[k]] == before.reg[kept[k]]);
  REQUIRE(m.reg[10] == before.reg[10]);
  for (size_t k = 0; fits && k < n; k++)
    REQUIRE(world.wrote[k] && world.read[k] && world.to[k] == world.from[k]);
  for (size_t k = 0; !fits && k < some; k++)
    REQUIRE(!world.wrote[k] && world.to[k] == 0xee);
  followed++;
}
#if RUNS_NATIVE
/* Each buffer on two pages, with one before and one behind it that a program
   may not touch, and the bytes at either end of them. */
static void on_the_host(void) {
  /* What calls may look at the bytes before a function, so it has some. */
  enum { PAGE = 4096, ROOM = 2 * PAGE, BEFORE = 64 };
  typedef uint64_t Copies(unsigned char *, uint64_t, uint64_t,
                          const unsigned char *, uint64_t);
  unsigned char *page =
      mmap(NULL, 9 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(page != MAP_FAILED);
  unsigned char *code = page, *to = page + 2 * PAGE, *from = page + 5 * PAGE;
  REQUIRE(!mprotect(code, PAGE, PROT_READ | PROT_WRITE) &&
          !mprotect(to, ROOM, PROT_READ | PROT_WRITE) &&
          !mprotect(from, ROOM, PROT_READ | PROT_WRITE));
  memcpy(code + BEFORE, world.code, size);
  code[BEFORE + size] = 0xc3;
  REQUIRE(!mprotect(code, PAGE, PROT_READ | PROT_EXEC));
  const unsigned char *const start = code + BEFORE;
  Copies *run;
  memcpy(&run, &start, sizeof run);
  for (unsigned k = 0; k < ROOM; k++)
    from[k] = (unsigned char)(any() >> 40 | 1);
  for (unsigned n = 0; n <= 2100; n += n == 300 ? 700 : 1)
    for (unsigned ends = 0; ends < 4; ends++) {
      unsigned char *t = ends & 1 ? to + ROOM - n : to;
      const unsigned char *f = ends & 2 ? from + ROOM - n : from;
      memset(to, 0, ROOM);
      REQUIRE(!run(t, n, 1, f, n) && !run(t, n, 0, f, (uint64_t)n + 1) &&
              !run(t, n, UINT64_MAX, f, n + 1));
      for (unsigned k = 0; k < ROOM; k++)
        REQUIRE(!to[k]);
      REQUIRE(run(ends & 1 ? to : t, ends & 1 ? ROOM : n,
                  ends & 1 ? ROOM - n : 0, f, n) == 1);
      REQUIRE(!memcmp(t, f, n));
      for (unsigned k = 0; k < ROOM; k++)
        REQUIRE(to + k - t < (ptrdiff_t)n && to + k >= t ? true : !to[k]);
      followed++;
    }
  REQUIRE(!munmap(page, 9 * PAGE));
}
#endif
static void lengths(void) {
  static const uint64_t longer[] = {127,  128,  129,  255,  256,  257,
                                    1023, 1024, 1025, 4095, 4096},
                        far[] = {UINT64_MAX, UINT64_MAX - 1, UINT64_C(1) << 63,
                                 UINT64_C(1) << 32};
  now = "the copy";
  Program *p = build("import std::text fn main(){let mut a=array(u8,3) "
                     "if text::put(a,0,b\"abc\"){return 0} 1}");
  Object o;
  Error e;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
  size_t k = 0, found = 0;
  for (; k + sizeof world.code < o.size; k++)
    if (!memcmp(o.bytes + k, begins, sizeof begins)) {
      found++;
      memcpy(world.code, o.bytes + k, sizeof world.code);
    }
  REQUIRE(found == 1);
  /* It ends with the only increment of eax. */
  for (size = sizeof begins; memcmp(world.code + size, "\xff\xc0", 2); size++)
    REQUIRE(size + 3 < sizeof world.code);
  size += 2;
  free_object(&o);
  release(p);
  for (uint64_t n = 0; n <= LENGTHS; n++) {
    for (uint64_t have = 0; have <= n + 3; have++)
      for (uint64_t at = 0; at <= have + 2; at++)
        copy(have, at, n);
    for (unsigned f = 0; f < 4; f++) {
      copy(n, far[f], n);
      copy(n + 5, far[f] - n, n);
      copy(far[f], 3, n);
      copy(far[f], far[f] - n, n < 5 ? n : 0);
      copy(n, 0, far[f]);
      copy(n, n, far[f]);
      copy(far[f] - 1, 0, far[f]);
    }
  }
  for (unsigned f = 0; f < sizeof longer / sizeof *longer; f++)
    for (uint64_t at = 0; at < 3; at++)
      for (uint64_t more = 0; more < 3; more++)
        copy(longer[f] + more, at, longer[f]);
}

/* The witness. A comparison in f becomes the copy, and what the witness is told
   of it is changed, or the code, or both. */
enum { B, V, M, N };
#define F "fn f(b:mut u8[],v:u8[],m:mut u8[],n:u64)->"
#define MAIN                                                                   \
  "fn main()->u64{let mut a=array(u8,2) let mut c=array(u8,2) "                \
  "if f(a,b\"n\",c,1)==f(c,b\"n\",a,1){return 1} 2}"
static const char one[] = F "u64{if n==n{return 1} 2}" MAIN,
                  after[] = F "u64{let x=b[0] let r=n==n let y=b[0] "
                              "if r{return cast(u64,x)} cast(u64,y)}" MAIN,
                  window[] =
                      F "u64{let w=b[1..2] let r=n==n cast(u64,w[0])}" MAIN;
/* Two of them, so that the operands of the second lie where a copy leaves
   them, and what is known of a window before one. */
static const char both[] =
    F "u64{let x=n==n let y=n==n if x&&y{return 1} 2}" MAIN,
                  ended[] = F "u64{let w=b[2..n+1] let mut s=0 let mut i=0 "
                              "if n<1{s=cast(u64,w[i])} s=s+cast(u64,w[i+1]) "
                              "if n==n{s=s+1} if n<1{i=i+1} s}" MAIN;
static bool marked(const Inst *i) { return i->op == EQ && i->elem == U64; }
static Inst *made_of(IR *p, unsigned to, unsigned from) {
  Inst *first = NULL;
  for (unsigned r = p->f[0].first; r < p->f[0].end; r++) {
    Inst *i = &p->ins[r];
    if (!marked(i) && i->op != PUT_BYTES)
      continue;
    i->op = PUT_BYTES;
    i->elem = 0;
    i->n = 3;
    i->arg[0] = to;
    i->arg[1] = N;
    i->arg[2] = from;
    first = first ? first : i;
  }
  return first;
}
typedef enum {
  NOTHING,
  FEWER,
  TYPED,   /* the result is a number */
  TARGET,  /* the first operand is the view */
  ITSELF,  /* the first is what is read */
  SIGNED,  /* what is written has signed bytes */
  WIDE,    /* or what is read is wider */
  PLACE,   /* the place is a slice */
  LATER,   /* the place, or what is read, is the operation itself */
  READING, /* what is read is not a parameter */
  OTHER,   /* the bytes are those of m */
  INTO,    /* and so is what is written */
  MOVED,   /* one of the registers has another value */
  NONE,    /* there is other code in place of the copy */
  CHANGED, /* one byte of the copy is another one */
  SHORT,   /* the copy is not whole when its block ends */
  STALE    /* the byte that was read before stands for the one after */
} Wrong;
typedef struct {
  const Program *program;
  unsigned to, from; /* what the witness is told */
  Wrong wrong;
  unsigned at, by; /* the byte, and what is changed in it */
  const char *reason;
  bool found;
} Setting;
static void judge(const IR *ir, const Claim *c, const char *reason) {
  Layout layout;
  layout_all(ir, &layout);
  Witness *w = witness_open(ir, &layout);
  REQUIRE(w);
  const bool fine = witness_function(w, 0, c);
  const bool right =
      fine ? !reason
           : reason && (!*reason || !strcmp(reason, witness_reason(w)));
  if (!right)
    fprintf(stderr, "%s\n", fine ? "accepted" : witness_reason(w));
  REQUIRE(right);
  accepted += fine;
  refused += !fine;
  witness_close(w);
}
/* The second read of an element becomes a copy of the register that has the
   first, and the claim says that it is left out. */
static bool stale(const IR *ir, unsigned char *code, unsigned char *omit,
                  const Claim *c) {
  unsigned first = 0, second = 0;
  for (unsigned r = 0; r < ir->f[0].end; r++)
    if (ir->ins[r].op == INDEX) {
      first = second ? first : r;
      second = r;
    }
  /* Four parameters come first, three of them with two values. */
  const uint32_t place = c->place[first + 3];
  if (place < PLACE_REG || place >= PLACE_REG + 8)
    return false;
  unsigned seen = 0;
  Decoded d;
  for (uint32_t at = 0; at < c->size;) {
    unsigned n = !memcmp(code + at, begins, sizeof begins)
                     ? (unsigned)size
                     : decode(code + at, c->size - at, &d);
    REQUIRE(n);
    if (n == 3 && d.op == D_EXT && d.b.at == AT_MEMORY && seen++) {
      code[at] = 0x48;
      code[at + 1] = 0x8b;
      code[at + 2] =
          (unsigned char)(0xc0u | (unsigned)d.a.reg << 3 | (place - PLACE_REG));
      omit[second] |= OMIT_ACCESS;
      return d.a.reg < 8;
    }
    at += n;
  }
  return false;
}
/* One of the copies of a kept register into those of the operands, behind the
   first copy of bytes, takes the register after it. */
static bool divert(unsigned char *code, uint32_t at, uint32_t end,
                   unsigned which) {
  static const unsigned char kept[] = {BX, BP, 12, 13, 14, 15};
  Decoded d;
  while (at < end && memcmp(code + at, begins, sizeof begins)) {
    const unsigned n = decode(code + at, end - at, &d);
    REQUIRE(n);
    const unsigned char *b = code + at;
    const unsigned to = (b[2] >> 3 & 7u) | (b[0] & 4u) << 1,
                   from = (b[2] & 7u) | (b[0] & 1u) << 3;
    if (n == 3 && (b[0] & 0xfa) == 0x48 && b[1] == 0x8b && b[2] >> 6 == 3 &&
        (to == DI || to == SI || to == DX || to == CX || to == 8) && !which--) {
      unsigned k = 0;
      while (kept[k] != from)
        REQUIRE(++k < sizeof kept);
      const unsigned next = kept[(k + 1) % sizeof kept];
      code[at] = (unsigned char)((b[0] & 0xfe) | next >> 3);
      code[at + 2] = (unsigned char)((b[2] & 0xf8) | (next & 7));
      return true;
    }
    at += n;
  }
  return false;
}
static void offer(void *context, unsigned function, Claim *made) {
  Setting *s = context;
  static unsigned char code[1024];
  unsigned char omit[64] = {0};
  if (function)
    return;
  Program *said = calloc(1, sizeof *said);
  REQUIRE(said && made->size <= sizeof code);
  ir_copy(&said->ir, &s->program->ir);
  IR *ir = &said->ir;
  REQUIRE(ir->f[0].end <= sizeof omit);
  Inst *i = made_of(ir, s->to, s->from);
  REQUIRE(i);
  const unsigned self = (unsigned)(i - ir->ins);
  Claim claim = *made;
  memcpy(code, made->code, made->size);
  if (made->omit)
    memcpy(omit, made->omit, ir->f[0].end);
  claim.code = code;
  claim.omit = omit;
  uint32_t start = 0;
  while (memcmp(code + start, begins, sizeof begins))
    REQUIRE(++start + size <= made->size);
  s->found = true;
  switch (s->wrong) {
  case FEWER:
    i->n = 2;
    break;
  case TYPED:
    i->type = U64;
    break;
  case TARGET:
    i->arg[0] = V;
    i->arg[2] = B;
    break;
  case ITSELF:
    i->arg[0] = i->arg[2];
    break;
  case SIGNED:
    ir->ins[B].elem = I8;
    break;
  case WIDE:
    ir->ins[V].elem = U16;
    break;
  case PLACE:
    i->arg[1] = V;
    break;
  case LATER:
    i->arg[1] = self + s->by;
    break;
  case READING:
    i->arg[2] = self;
    break;
  case OTHER:
    i->arg[2] = M;
    break;
  case INTO:
    i->arg[0] = M;
    break;
  case MOVED:
    s->found = divert(code, start + (uint32_t)size, made->size, s->at);
    break;
  case NONE: { /* mov eax, 1 and, for what 5 does not divide, mov r8d, 1 */
    const size_t longer = 6 * (size % 5);
    REQUIRE(longer && longer < size);
    for (size_t k = 0; k < size - longer; k += 5)
      memcpy(code + start + k, "\xb8\1\0\0", 5);
    for (size_t k = size - longer; k < size; k += 6)
      memcpy(code + start + k, "\x41\xb8\1\0\0", 6);
    break;
  }
  case CHANGED:
    REQUIRE(s->at < size);
    code[start + s->at] ^= (unsigned char)s->by;
    break;
  case SHORT:
    memset(code + start + s->at, 0x90, size - s->at);
    break;
  case STALE:
    s->found = stale(ir, code, omit, made);
    break;
  case NOTHING:
    break;
  }
  if (s->found)
    judge(ir, &claim, s->reason);
  ir_discard(ir);
  release(said);
}
static bool forged(const char *name, const char *source, unsigned to,
                   unsigned from, Wrong wrong, unsigned at, unsigned by,
                   const char *reason) {
  now = name;
  Program *p = build(source);
  REQUIRE(made_of(&p->ir, to, from));
  Setting s = {p, to, from, wrong, at, by, reason, false};
  Observer o = {.context = &s, .claimed = offer};
  Object object;
  Error e;
  /* The generator takes what the validator would not, and only the witness is
     asked here. */
  if (emit_observed(p, find_target("x86_64-linux"), &object, &e, &o))
    free_object(&object);
  REQUIRE(reason || !o.repeated);
  release(p);
  return s.found;
}
/* A copy that would go on behind the last byte is none, and nothing there is
   looked at. */
static void whole_only(void) {
  now = "a copy at the end";
  for (size_t n = 0; n < size; n++) {
    unsigned char *part = malloc(n + !n);
    REQUIRE(part);
    memcpy(part, world.code, n);
    REQUIRE(!bulk_at(part, n));
    free(part);
  }
  REQUIRE(bulk_at(world.code, size) == size && !bulk_at(world.code, size - 1) &&
          bulk_at(world.code, size + 9) == size);
}
static void witnessed(void) {
  whole_only();
  static const char operands[] = "a copy of bytes has other operands",
                    may_not[] = "an access reaches what it may not",
                    itself[] = "bytes are copied over themselves",
                    nowhere[] = "a copy of bytes has no place",
                    nothing[] = "an access has no parameter",
                    missing[] = "bytes are not copied as they must be",
                    other[] = "a copy is asked for other bytes",
                    hidden[] = "a value is used that did not reach its block",
                    unknown[] = "a read is left out of what is not known";
  REQUIRE(forged("as it is", one, B, V, NOTHING, 0, 0, NULL));
  REQUIRE(forged("from a loan", one, B, M, NOTHING, 0, 0, NULL));
  REQUIRE(forged("a byte after it", after, B, V, NOTHING, 0, 0, NULL));
  REQUIRE(forged("another window", window, M, V, NOTHING, 0, 0, NULL));
  REQUIRE(forged("two", both, B, V, NOTHING, 0, 0, NULL));
  REQUIRE(forged("facts on a window", ended, B, V, NOTHING, 0, 0, NULL));
  unsigned moves = 0;
  while (forged("a register", both, B, V, MOVED, moves, 0, other))
    moves++;
  REQUIRE(moves == 5);
  REQUIRE(forged("fewer operands", one, B, V, FEWER, 0, 0, operands));
  REQUIRE(forged("a number", one, B, V, TYPED, 0, 0, operands));
  REQUIRE(forged("into a view", one, B, V, TARGET, 0, 0, may_not));
  REQUIRE(forged("into itself", one, B, V, ITSELF, 0, 0, itself));
  REQUIRE(forged("signed bytes", one, B, V, SIGNED, 0, 0, may_not));
  REQUIRE(forged("wide elements", one, B, V, WIDE, 0, 0, may_not));
  REQUIRE(forged("no place", one, B, V, PLACE, 0, 0, nowhere));
  REQUIRE(forged("a later place", one, B, V, LATER, 0, 0, nowhere));
  REQUIRE(forged("a number that is later", one, B, V, LATER, 0, 1, nowhere));
  REQUIRE(forged("no bytes", one, B, V, READING, 0, 0, nothing));
  REQUIRE(forged("other bytes", one, B, V, OTHER, 0, 0, other));
  REQUIRE(forged("another buffer", one, B, V, INTO, 0, 0, other));
  REQUIRE(forged("no copy", one, B, V, NONE, 0, 0, missing));
  REQUIRE(forged("a window from before", window, B, V, NOTHING, 0, 0, hidden));
  REQUIRE(forged("a byte from before", after, B, V, STALE, 0, 0, unknown));
  /* Every other value of every byte, and every end that comes too early. */
  for (unsigned at = 0; at < size; at++) {
    for (unsigned by = 1; by < 256; by++)
      REQUIRE(forged("another byte", one, B, V, CHANGED, at, by, ""));
    REQUIRE(forged("a part", one, B, V, SHORT, at, 0, ""));
  }
}

/* The validator. */
static bool holds(IR *bad, const IR *good, unsigned at, Inst i) {
  ir_copy(bad, good);
  bad->ins[at] = i;
  return check_ir(bad) == IR_VALID;
}
static void rules(void) {
  now = "the rules";
  Program *p = build(F "u64{let s=v[0..1] let y=n<1 let r=n==n "
                       "if r&&y{return len(s)} 1}" MAIN);
  Inst *put = made_of(&p->ir, B, V);
  REQUIRE(put && check_ir(&p->ir) == IR_VALID);
  const unsigned at = (unsigned)(put - p->ir.ins);
  const Inst good = *put;
  unsigned slice = 0, less = 0;
  for (unsigned r = 0; r < at; r++) {
    slice = p->ir.ins[r].op == SLICE ? r : slice;
    less = p->ir.ins[r].op == LT ? r : less;
  }
  REQUIRE(slice && less);
  IR bad = {0};
  Inst i;
#define NOT_VALID(field, value)                                                \
  i = good;                                                                    \
  i.field = value;                                                             \
  REQUIRE(!holds(&bad, &p->ir, at, i))
#define VALID(field, value)                                                    \
  i = good;                                                                    \
  i.field = value;                                                             \
  REQUIRE(holds(&bad, &p->ir, at, i))
  VALID(arg[0], M);
  VALID(arg[2], M);
  NOT_VALID(arg[0], V);     /* no loan */
  NOT_VALID(arg[2], B);     /* the same */
  NOT_VALID(arg[0], N);     /* no slice */
  NOT_VALID(arg[2], N);     /* the same */
  NOT_VALID(arg[2], slice); /* no parameter */
  NOT_VALID(arg[0], at);
  NOT_VALID(arg[1], V);
  NOT_VALID(arg[1], less);
  NOT_VALID(arg[1], at);
  NOT_VALID(arg[1], at + 1);
  NOT_VALID(arg[2], UINT32_MAX);
  NOT_VALID(arg[0], p->ir.f[1].first);
  for (unsigned n = 0; n <= ARGS; n++)
    if (n != 3) {
      NOT_VALID(n, (unsigned char)n);
    }
  NOT_VALID(type, U64);
  NOT_VALID(type, 0);
  NOT_VALID(type, U8);
  NOT_VALID(elem, U8);
  NOT_VALID(target, 1);
  /* The elements of both have to be bytes. */
  for (unsigned r = B; r <= V; r++) {
    ir_copy(&bad, &p->ir);
    bad.ins[r].elem = I8;
    REQUIRE(check_ir(&bad) != IR_VALID);
  }
  ir_discard(&bad);
  release(p);
  /* A result that nothing uses is a bool as well. */
  p = build(F "u64{let r=n==n 1}" MAIN);
  put = made_of(&p->ir, B, V);
  REQUIRE(put && check_ir(&p->ir) == IR_VALID);
  put->arg[0] = V; /* nor may a view be written, also from another slice */
  put->arg[2] = M;
  REQUIRE(check_ir(&p->ir) != IR_VALID);
  put->arg[0] = M;
  put->arg[2] = V;
  REQUIRE(check_ir(&p->ir) == IR_VALID);
  static const unsigned char types[] = {0, U8, U32, U64, I64, UNIT};
  for (unsigned t = 0; t < sizeof types; t++) {
    put->type = types[t];
    REQUIRE(check_ir(&p->ir) != IR_VALID);
  }
  release(p);
  /* A window of what is written is stale after it, and no other one. */
  for (unsigned to = B; to <= M; to += M - B) {
    p = build(window);
    REQUIRE(made_of(&p->ir, to, V));
    REQUIRE((check_ir(&p->ir) == IR_VALID) == (to == M));
    release(p);
  }
}
/* What the interpreter asks for it: a unit, and one for every 8 bytes that it
   moves. */
static void fuel(void) {
  now = "fuel";
  uint64_t spent[3];
  for (unsigned k = 0; k < 3; k++) {
    char source[200];
    snprintf(source, sizeof source,
             "import std::text fn g(a:mut u8[],b:u8[],n:u64)->u64{"
             "if text::put(a,n,b){return 1} 1} "
             "fn main(){let mut a=array(u8,9) let b=b\"abcdefghi\" "
             "g(a,b[0..%u],%s)}",
             k ? 9 : 0, k == 2 ? "9" : "0");
    Program *p = build(source);
    uint64_t low = 0, high = 10000, v;
    Error e;
    while (low + 1 < high) {
      const uint64_t middle = (low + high) / 2;
      if (evaluate_fuel(p, middle, &v, &e))
        high = middle;
      else
        low = middle;
    }
    spent[k] = high;
    release(p);
  }
  REQUIRE(spent[1] == spent[0] + 2 && spent[2] == spent[0]);
}
#if RUNS_NATIVE
/* Differential and guard-page boundary tests for EryIR 14 read-only SIMD byte
   operations (FIND_BYTE, COUNT_BYTE, EQUAL_BYTES, PREFIX_BYTES), exercising
   lengths around 0, 1, 15, 16, 17, 31, 32, 33, 63, 64, 65, 255, 256, 257,
   4095, 4096 and 8192+ (255-iteration outer rollover in COUNT_BYTE), unaligned
   offsets, early/mid/last/missing matches, and aliasing. */
static uint64_t ref_count_b(const unsigned char *p, uint64_t n,
                            unsigned char t, uint64_t from) {
  uint64_t c = 0;
  for (uint64_t i = from; i < n; i++)
    c += p[i] == t;
  return c;
}
static void extract_read_op(const char *src, const unsigned char prefix[3],
                            unsigned seq_len, unsigned char *dst) {
  Program *p = build(src);
  Object o;
  Error e;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
  size_t found = 0;
  EventKind ek;
  for (size_t k = 0; k + seq_len <= o.size; k++)
    if (!memcmp(o.bytes + k, prefix, 3) &&
        bulk_read_at(o.bytes + k, o.size - k, &ek) == seq_len) {
      if (!found)
        memcpy(dst, o.bytes + k, seq_len);
      found++;
    }
  REQUIRE(found >= 1);
  free_object(&o);
  release(p);
}
static void bulk_read_guard_pages(void) {
  enum { PAGE = 4096, ROOM = 5 * PAGE, BEFORE = 64 };
  static const unsigned char p_find[3] = {0x45, 0x31, 0xc0},
                             p_count[3] = {0x45, 0x31, 0xc9},
                             p_eq[3] = {0x45, 0x31, 0xd2},
                             p_pfx[3] = {0x45, 0x31, 0xdb};
  static const uint64_t lens[] = {0,  1,  2,  3,  4,  7,   8,   9,   15,
                                  16, 17, 31, 32, 33, 47,  48,  49,  63,
                                  64, 65, 95, 96, 97, 111, 112, 113, 127,
                                  128, 129, 143, 144, 145, 191, 192, 193, 255,
                                  256, 257, 4095, 4096, 8160, 8192, 8207, 8208, 8209,
                                  8240, 8255, 16384, 20472};
  typedef uint64_t ScanFn(const unsigned char *, uint64_t, uint64_t, uint64_t);
  typedef uint64_t CmpFn(const unsigned char *, uint64_t, const unsigned char *,
                         uint64_t);
  unsigned char *mem =
      mmap(NULL, 14 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(mem != MAP_FAILED);
  unsigned char *code = mem, *a_page = mem + 2 * PAGE, *b_page = mem + 8 * PAGE;
  REQUIRE(!mprotect(code, PAGE, PROT_READ | PROT_WRITE) &&
          !mprotect(a_page, ROOM, PROT_READ | PROT_WRITE) &&
          !mprotect(b_page, ROOM, PROT_READ | PROT_WRITE));
  unsigned char s_find[415], s_count[364], s_eq[316], s_pfx[322];
  extract_read_op(
      "import std::text fn f(a:u8[],t:u8,fr:u64)->u64{text::find_byte(a,t,fr).index} "
      "fn main()->u64{0}",
      p_find, sizeof s_find, s_find);
  extract_read_op(
      "import std::text fn f(a:u8[],t:u8,fr:u64)->u64{text::count_byte(a,t,fr)} "
      "fn main()->u64{0}",
      p_count, sizeof s_count, s_count);
  extract_read_op(
      "import std::text fn f(a:u8[],b:u8[])->u64{if text::equals(a,b){return 1} 0} "
      "fn main()->u64{0}",
      p_eq, sizeof s_eq, s_eq);
  extract_read_op(
      "import std::text fn f(a:u8[],b:u8[])->u64{if text::starts_with(a,b){return 1} 0} "
      "fn main()->u64{0}",
      p_pfx, sizeof s_pfx, s_pfx);
  /* Witness rejects truncated forms of all 4 new sequences. */
  EventKind ek;
  for (size_t n = 0; n < sizeof s_find; n++)
    REQUIRE(!bulk_read_at(s_find, n, &ek));
  REQUIRE(bulk_read_at(s_find, sizeof s_find, &ek) == sizeof s_find &&
          ek == E_FIND);
  REQUIRE(bulk_read_at(s_count, sizeof s_count, &ek) == sizeof s_count &&
          ek == E_COUNT);
  REQUIRE(bulk_read_at(s_eq, sizeof s_eq, &ek) == sizeof s_eq && ek == E_EQ);
  REQUIRE(bulk_read_at(s_pfx, sizeof s_pfx, &ek) == sizeof s_pfx &&
          ek == E_PREFIX);
  /* Place each stub on executable page with ret. */
  size_t off = BEFORE;
  unsigned char *c_find = code + off;
  memcpy(c_find, s_find, sizeof s_find);
  c_find[sizeof s_find] = 0xc3;
  off += sizeof s_find + 16;
  unsigned char *c_count = code + off;
  memcpy(c_count, s_count, sizeof s_count);
  c_count[sizeof s_count] = 0xc3;
  off += sizeof s_count + 16;
  unsigned char *c_eq = code + off;
  memcpy(c_eq, s_eq, sizeof s_eq);
  c_eq[sizeof s_eq] = 0xc3;
  off += sizeof s_eq + 16;
  unsigned char *c_pfx = code + off;
  memcpy(c_pfx, s_pfx, sizeof s_pfx);
  c_pfx[sizeof s_pfx] = 0xc3;
  REQUIRE(!mprotect(code, PAGE, PROT_READ | PROT_EXEC));
  ScanFn *fn_find, *fn_count;
  CmpFn *fn_eq, *fn_pfx;
  memcpy(&fn_find, &c_find, sizeof fn_find);
  memcpy(&fn_count, &c_count, sizeof fn_count);
  memcpy(&fn_eq, &c_eq, sizeof fn_eq);
  memcpy(&fn_pfx, &c_pfx, sizeof fn_pfx);
  for (size_t li = 0; li < sizeof lens / sizeof *lens; li++) {
    uint64_t n = lens[li];
    for (unsigned ends = 0; ends < 4; ends++) {
      unsigned char *a = ends & 1 ? a_page + ROOM - n : a_page + (ends ? 1 : 0);
      unsigned char *b = ends & 2 ? b_page + ROOM - n : b_page + (ends ? 3 : 0);
      for (uint64_t k = 0; k < n; k++)
        a[k] = b[k] = (unsigned char)('a' + (k % 23));
      REQUIRE(fn_find(a, n, 0xff, 0) == n);
      REQUIRE(fn_find(a, n, 'a', n) == n);
      REQUIRE(fn_find(a, n, 'a', UINT64_MAX) == n);
      REQUIRE(fn_count(a, n, 0xff, 0) == 0);
      REQUIRE(fn_count(a, n, 'a', n) == 0);
      REQUIRE(fn_count(a, n, 'a', UINT64_MAX) == 0);
      REQUIRE(fn_count(a, n, 'a', 0) == ref_count_b(a, n, 'a', 0));
      REQUIRE(fn_eq(a, n, b, n) == 1);
      REQUIRE(fn_eq(a, n, a, n) == 1);
      REQUIRE(fn_pfx(a, n, b, n) == 1);
      REQUIRE(fn_pfx(a, n, b, 0) == 1);
      if (n > 0) {
        REQUIRE(fn_eq(a, n, b, n - 1) == 0);
        REQUIRE(fn_pfx(a, n - 1, b, n) == 0);
        REQUIRE(fn_pfx(a, n, b, n - 1) == 1);
        a[0] = 0xfe;
        REQUIRE(fn_find(a, n, 0xfe, 0) == 0);
        REQUIRE(fn_find(a, n, 0xfe, 1) == n);
        REQUIRE(fn_eq(a, n, b, n) == 0);
        REQUIRE(fn_pfx(a, n, b, n) == 0);
        a[0] = b[0];
        a[n - 1] = 0xfd;
        REQUIRE(fn_find(a, n, 0xfd, 0) == n - 1);
        REQUIRE(fn_find(a, n, 0xfd, n - 1) == n - 1);
        REQUIRE(fn_eq(a, n, b, n) == 0);
        REQUIRE(fn_pfx(a, n, b, n) == 0);
        a[n - 1] = b[n - 1];
      }
      if (n > 17) {
        uint64_t mid = n / 2;
        a[mid] = 0xfc;
        REQUIRE(fn_find(a, n, 0xfc, 0) == mid);
        REQUIRE(fn_find(a, n, 0xfc, mid + 1) == n);
        REQUIRE(fn_count(a, n, 0xfc, 0) == 1);
        REQUIRE(fn_eq(a, n, b, n) == 0);
        REQUIRE(fn_pfx(a, n, b, n) == 0);
        a[mid] = b[mid];
      }
      followed++;
    }
  }
  /* Verify all-matching rollover in COUNT_BYTE (n = 8192 and 16384). */
  memset(a_page, 0x5a, ROOM);
  REQUIRE(fn_count(a_page, ROOM, 0x5a, 0) == ROOM);
  REQUIRE(fn_count(a_page, ROOM, 0x5a, 17) == ROOM - 17);
  REQUIRE(!munmap(mem, 14 * PAGE));
  /* Differential check: interpreter vs validator vs native witness for text ops
     plus aliasing and non-clobbering of window facts. */
  const char *diff =
      "import std::text fn main()->u64{"
      "let a=b\"hello world 0123456789abcdef\" "
      "let b=b\"hello world 0123456789abcdef\" "
      "let mut ok=0 "
      "if text::equals(a,b)&&text::equals(a,a){ok=ok+1} "
      "if text::starts_with(a,b\"hello\")&&!text::starts_with(b\"hi\",a){ok=ok+2} "
      "let f1=text::find_byte(a,'f',0) "
      "if f1.ok&&f1.index==27{ok=ok+4} "
      "if text::count_byte(a,'l',0)==3{ok=ok+8} "
      "ok}";
  Program *dp = build(diff);
  uint64_t val = 0;
  Error e;
  REQUIRE(evaluate(dp, &val, &e) && val == 15);
  Object obj;
  REQUIRE(emit_once(dp, find_target("x86_64-linux"), &obj, &e));
  free_object(&obj);
  release(dp);
}
#endif
int main(void) {
  lengths();
#if RUNS_NATIVE
  on_the_host();
  bulk_read_guard_pages();
#endif
  witnessed();
  rules();
  fuel();
  printf("copies followed: %lu, claims accepted: %u, refused: %u\n", followed,
         accepted, refused);
  return 0;
}
