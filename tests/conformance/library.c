/* Libraries for C. What may be exported and with which diagnostic, the header,
   an object whose every change is refused, and calls of functions with random
   signatures through the convention of C: with noise in all that C leaves
   undefined, every register that belongs to the caller watched, and results,
   elements and traps held against values that are computed here. Calls are for
   Linux and macOS on x86-64, and elsewhere there is nothing to run. */
#define _GNU_SOURCE
#include "../native_host.h"
#define CALLS RUNS_NATIVE
#if CALLS
#include <sys/mman.h>
#endif
#ifdef __APPLE__
#include <dlfcn.h>
#endif
#include "backend/native/native.h"
#include "unkept.h"
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char text[BYTES + 1];
static size_t length;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, text);         \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(text + length, sizeof text - length, format, args);
  va_end(args);
  REQUIRE(n >= 0 && (size_t)n < sizeof text - length);
  length += (size_t)n;
}
static Source root(void) {
  return (Source){"root", (const unsigned char *)text, length};
}
static Program *made(Object *o) {
  Error e = {0};
  Program *p = compile((const unsigned char *)text, length, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  REQUIRE(p);
  const Source source = root();
  const bool ok = emit_library(p, find_target("x86_64-linux"), &source, o, &e);
  if (!ok)
    fprintf(stderr, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  REQUIRE(ok);
  return p;
}
/* A program that is no library, and where the diagnostic points. */
static void refused(const char *source, unsigned code, const char *at) {
  length = 0;
  say("%s", source);
  Error e = {0};
  Object o;
  Program *p = compile((const unsigned char *)text, length, &e);
  REQUIRE(p);
  const Source s = root();
  REQUIRE(!emit_library(p, find_target("x86_64-linux"), &s, &o, &e));
  REQUIRE(!o.bytes && !o.size && e.code == code);
  FILE *f = tmpfile();
  Error h = {0};
  REQUIRE(f && !emit_header(p, &s, f, &h) && h.code == code && !ftell(f));
  fclose(f);
  const char *want = at ? strstr(text, at) : NULL;
  const uint32_t start = want ? (uint32_t)(want - text) : 0;
  REQUIRE(e.at.start == start &&
          e.at.end == start + (at ? (uint32_t)strlen(at) : 0));
  release(p);
}
static void diagnostics(void) {
  refused("fn f(){1}fn main()->u64{f()}", 508, NULL);
  refused("fn f(x:u8)->u8{x}pub generic fn g(x){x} fn main()->u64{g(1)}", 508,
          NULL);
  refused("pub fn mine(x:own u8[])->u64{len(x)}fn main()->u64{1}", 506, "mine");
  refused("pub fn mine()->own u8[]{own(u8,1)}fn main()->u64{1}", 506, "mine");
  refused("pub struct S{a:u8}pub fn mine(x:S)->u8{x.a}fn main()->u64{1}", 506,
          "mine");
  refused("pub enum E:u8{A=1}pub fn mine(x:E)->u8{1}fn main()->u64{1}", 506,
          "mine");
  refused("pub enum E:u8{A=1}pub fn mine()->E{E::A}fn main()->u64{1}", 506,
          "mine");
  refused("pub struct S{a:u8}pub fn mine()->S{S{a:1}}fn main()->u64{1}", 506,
          "mine");
  refused("pub fn mine(x:bool[])->u64{len(x)}fn main()->u64{1}", 506, "mine");
  refused("pub fn mine(x:mut bool[])->u64{len(x)}fn main()->u64{1}", 506,
          "mine");
  /* One that C could call does not hide one that it cannot. */
  refused("pub fn fine()->u8{1}pub fn mine(x:own u8[])->u64{len(x)}"
          "fn main()->u64{1}",
          506, "mine");
  Error e = {0};
  Object o;
  length = 0;
  say("import std::io pub fn f()->u64{1}fn main()->u64{1}");
  const Source with = root();
  Program *p = compile_modules(&with, 1, &e);
  REQUIRE(p);
  REQUIRE(!emit_library(p, find_target("x86_64-linux"), &with, &o, &e) &&
          e.code == 507 && !o.bytes);
  release(p);
  /* A source that is not the one of the program has no names to give. */
  length = 0;
  say("pub fn f(count:u8)->u64{1}fn main()->u64{1}");
  p = compile((const unsigned char *)text, length, &e);
  REQUIRE(p);
  const Source other = {"root", (const unsigned char *)"pub fn", 6};
  REQUIRE(!emit_library(p, find_target("x86_64-linux"), &other, &o, &e) &&
          e.code == 506);
  const Source s = root();
  REQUIRE(!emit_library(p, find_target("aarch64-linux"), &s, &o, &e) &&
          e.code == 503);
  release(p);
  /* main is no part of the interface, even if it is public. */
  refused("pub fn main()->u64{1}", 508, NULL);
  length = 0;
  say("pub fn f()->u64{1}pub fn main()->u64{1}");
  p = made(&o);
  release(p);
  free_object(&o);
}
/* The state has its register in a library that makes no buffer too, where a
   function has more to keep over a call than there are registers for it. */
static void reserved(void) {
  length = 0;
  say("fn h(x:u64)->u64{x}"
      "pub fn f(a:u64,b:u64,c:u64,d:u64,e:u64,g:u64,i:u64,j:u64)->u64{"
      "let x=h(a) let y=h(b) x^y^a^b^c^d^e^g^i^j}fn main()->u64{1}");
  Object o;
  Program *p = made(&o);
  release(p);
  free_object(&o);
}
/* A process with the runtime of a library, whose trap would return into
   nowhere. Its call of main stands at the entry, which is where the account of
   that runtime has it, as it has none. */
static void misplaced(void) {
  length = 0;
  say("fn main()->u64{1}");
  Error e;
  Program *p = compile((const unsigned char *)text, length, &e);
  REQUIRE(p);
  for (unsigned wrong = 0; wrong < 2; wrong++) {
    Code c = {0};
    REQUIRE(code_reserve(&c, 16, 1));
    memset(c.text, 0xcc, c.size = 16);
    c.text[0] = 0xc3;
    uint32_t start = 0, end = 1;
    Text t = {
        .start = &start, .end = &end, .nf = 1, .system = OS_LINUX, .p = &p->ir};
    if (wrong) {
      REQUIRE(x64_library_runtime(&c, OS_LINUX, &t.entry, t.routine));
      c.links[c.nlinks++] = (Link){t.entry, 0};
    } else
      REQUIRE(x64_runtime(&c, (Needs){0}, OS_LINUX, 0, &t.entry, t.routine));
    t.text = c.text;
    t.size = c.size;
    t.links = c.links;
    t.nlinks = c.nlinks;
    Object o;
    REQUIRE(write_elf(&t, &o.bytes, &o.size));
    REQUIRE(witness_object(&t, o.bytes, o.size) == !wrong);
    free_object(&o);
    free(c.text);
    free(c.links);
  }
  release(p);
}
static void header(void) {
  static const char want[] =
      "extern \"C\" {\n#endif\n"
      "EryTrap ery_a(uint8_t x_, int8_t int_, bool b_, const int16_t *s_, "
      "size_t s_count, uint64_t *d_, size_t d_count, int32_t *result);\n"
      "EryTrap ery_b(void);\nEryTrap ery_c(bool *result);\n"
      "EryTrap ery_d(uint32_t x_);\n#ifdef __cplusplus\n}\n#endif\n";
  length = 0;
  say("pub fn a(x:u8,int:i8,b:bool,s:i16[],d:mut u64[])->i32{1i32}"
      "pub fn b(){}pub fn c()->bool{true}pub fn d(x:u32){}fn e(){}"
      "fn main()->u64{1}");
  Object o;
  Program *p = made(&o);
  const Source s = root();
  static char got[4096];
  Error e;
  FILE *f = tmpfile();
  REQUIRE(f && emit_header(p, &s, f, &e));
  rewind(f);
  got[fread(got, 1, sizeof got - 1, f)] = 0;
  fclose(f);
  const char *at = strstr(got, "extern");
  REQUIRE(at && !strcmp(at, want));
  free_object(&o);
  release(p);
}
/* The runtime of a library is that of a process, but for its ways out. */
static void runtimes(void) {
  Code a = {0}, b = {0};
  uint32_t entry, from[ROUTINES], to[ROUTINES];
  REQUIRE(x64_runtime(&a, (Needs){.memory = true}, OS_LINUX, 0, &entry, from) &&
          x64_library_runtime(&b, OS_LINUX, &entry, to));
  size_t whole[2] = {a.size, b.size};
  Kept last[2];
  REQUIRE(unkept(a.text, &whole[0], &last[0]) &&
          unkept(b.text, &whole[1], &last[1]));
  enum { MAP = 0x114, UNMAP = 0x133, TEST = 7, CLEANUP_ENDS = 0x394 };
  const uint32_t shift = from[ROUTINE_NEW] - to[ROUTINE_NEW];
  unsigned different = 0;
  for (uint32_t at = MAP; at < CLEANUP_ENDS; at++)
    if (a.text[at] != b.text[at - shift]) {
      REQUIRE(at >= UNMAP + TEST && at < UNMAP + TEST + 4);
      different++;
    }
  REQUIRE(different == 4);
  for (unsigned k = 0; k < ROUTINES; k++)
    REQUIRE(k == ROUTINE_RETURN ? to[k] == CLEANUP_ENDS - shift
                                : to[k] == (from[k] ? from[k] - shift : 0));
  free(a.text), free(a.links), free(b.text), free(b.links);
}

static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)at[k] << (8 * k);
  return v;
}
/* The text and links of a library as its file has them, for functions that are
   nf and exports that are nx. */
enum { LINKS = 4096, STARTS = 2 * FUNCS };
typedef struct {
  Text t;
  Link link[LINKS];
  uint32_t start[STARTS], end[STARTS], exported[FUNCS];
  size_t symbols, links, strings;
  uint64_t nsymbols;
} Read;
static void read_library(Read *r, const Program *p, const Object *o) {
  static const unsigned have[] = {ROUTINE_TRAP,  ROUTINE_ENTER, ROUTINE_LEAVE,
                                  ROUTINE_ALLOC, ROUTINE_NEW,   ROUTINE_DROP,
                                  ROUTINE_RETURN};
  enum { HAVE = sizeof have / sizeof *have };
  const unsigned char *table = o->bytes + get(o->bytes + 40, 8);
  const uint32_t nf = p->ir.nf;
  r->links = get(table + 2 * 64 + 24, 8);
  r->symbols = get(table + 3 * 64 + 24, 8);
  r->strings = get(table + 4 * 64 + 24, 8);
  r->nsymbols = get(table + 3 * 64 + 32, 8) / 24;
  r->t = (Text){.text = o->bytes + 64,
                .size = (uint32_t)get(table + 64 + 32, 8),
                .links = r->link,
                .nlinks = (uint32_t)get(table + 2 * 64 + 32, 8) / 24,
                .start = r->start,
                .end = r->end,
                .nf = nf,
                .system = OS_LINUX,
                .main_id = p->ir.main_id,
                .mode = MODE_RESULT,
                .p = &p->ir,
                .exported = r->exported,
                .source = (const unsigned char *)text,
                .source_bytes = length};
  REQUIRE(r->t.nlinks <= LINKS && r->nsymbols > nf + 1 + HAVE);
  r->t.nexported = (uint32_t)(r->nsymbols - 1 - nf - HAVE);
  REQUIRE(nf + r->t.nexported <= STARTS);
  for (uint32_t k = 0, x = 0; k < nf; k++)
    if (p->ir.f[k].shared && k != p->ir.main_id)
      r->exported[x++] = k;
  for (uint64_t k = 1; k < r->nsymbols; k++) {
    const unsigned char *s = o->bytes + r->symbols + 24 * k;
    const uint32_t at = (uint32_t)get(s + 8, 8), n = (uint32_t)get(s + 16, 8);
    if (k > nf && k <= nf + HAVE) {
      r->t.routine[have[k - nf - 1]] = at;
      continue;
    }
    const uint64_t which = k <= nf ? k - 1 : k - 1 - HAVE;
    r->start[which] = at;
    r->end[which] = at + n;
  }
  /* The trap routine follows 16 bytes that nothing enters. */
  r->t.entry = r->t.routine[ROUTINE_TRAP] - 16;
  for (uint32_t k = 0; k < r->t.nlinks; k++) {
    const unsigned char *l = o->bytes + r->links + 24 * k;
    const uint32_t to = (uint32_t)get(l + 12, 4);
    r->link[k] = (Link){(uint32_t)get(l, 8),
                        to > nf ? LINK_ROUTINE(have[to - nf - 1]) : to - 1};
  }
}
/* Every bit of a small library. */
static void forged(void) {
  length = 0;
  say("pub fn add(a:u8,b:i16[],c:bool,d:i32,e:mut u32[],f:i8)->i32{e[0]=1 d}"
      "pub fn none(){}fn main()->u64{1}pub fn last(x:bool)->bool{x}");
  Object o;
  Program *p = made(&o);
  static Read r;
  read_library(&r, p, &o);
  REQUIRE(r.t.nexported == 3 && witness_object(&r.t, o.bytes, o.size));
  unsigned long accepted = 0, tried = 0;
  for (size_t at = 0; at < o.size; at++)
    for (unsigned bit = 0; bit < 8; bit++) {
      /* The text that was checked stays as it is, or changes with the file.
         Then the functions are for witness_function to refuse. */
      o.bytes[at] ^= (unsigned char)(1u << bit);
      const bool code = at >= 64 && at < 64 + r.t.size,
                 entry = code && at - 64 >= r.start[r.t.nf];
      const bool ok = witness_object(&r.t, o.bytes, o.size);
      REQUIRE(!entry || !ok);
      if (at < 64 || (at >= r.links && at < r.links + 24 * r.t.nlinks))
        REQUIRE(!ok);
      if (at >= r.symbols && at < r.strings) {
        /* An entry of the library is global, has its place and its name. */
        const size_t k = (at - r.symbols) / 24, field = (at - r.symbols) % 24;
        REQUIRE(!ok || k < r.nsymbols - r.t.nexported || field == 5 ||
                field >= 16);
      }
      accepted += ok;
      tried++;
      o.bytes[at] ^= (unsigned char)(1u << bit);
    }
  /* The names, one character after the other. */
  for (uint64_t k = r.nsymbols - r.t.nexported; k < r.nsymbols; k++) {
    unsigned char *name =
        o.bytes + r.strings + get(o.bytes + r.symbols + 24 * k, 4);
    for (size_t at = 0, n = strlen((char *)name) + 1; at < n; at++) {
      name[at]++;
      REQUIRE(!witness_object(&r.t, o.bytes, o.size));
      name[at]--;
    }
  }
  for (size_t n = 0; n < o.size; n++)
    REQUIRE(!witness_object(&r.t, o.bytes, n));
  /* What is exported is neither more, nor less, nor something else. */
  Text t = r.t;
  t.nexported--;
  REQUIRE(!witness_exports(&t));
  t = r.t;
  /* A text whose entries lie outside of it is refused before a byte of one is
     read. The text ends where its allocation does, so a sanitizer sees any
     other order. */
  {
    unsigned char *copy = malloc(r.t.size);
    REQUIRE(copy);
    memcpy(copy, r.t.text, r.t.size);
    t = r.t;
    t.text = copy;
    REQUIRE(witness_object(&t, o.bytes, o.size));
    static const uint32_t far[] = {0, 1, 16, 4096, 1u << 30, UINT32_MAX - 15};
    for (uint32_t k = 0; k < t.nexported; k++) {
      const uint32_t start = r.start[t.nf + k], end = r.end[t.nf + k];
      for (unsigned x = 0; x < sizeof far / sizeof *far; x++) {
        /* The entry of the runtime lies as far out, or the check of an entry
           against it would hide the one against the text. */
        t.entry = UINT32_MAX;
        r.start[t.nf + k] =
            far[x] > UINT32_MAX - t.size ? far[x] : t.size + far[x];
        r.end[t.nf + k] = UINT32_MAX;
        REQUIRE(!witness_exports(&t) && !witness_object(&t, o.bytes, o.size));
        t.entry = r.t.entry;
        REQUIRE(!witness_exports(&t) && !witness_object(&t, o.bytes, o.size));
      }
      r.start[t.nf + k] = start;
      r.end[t.nf + k] = end;
    }
    t.entry = t.size + 1;
    REQUIRE(!witness_exports(&t) && !witness_object(&t, o.bytes, o.size));
    free(copy);
    t = r.t;
  }
  for (uint32_t k = 0; k < t.nexported; k++) {
    const uint32_t is = r.exported[k];
    for (uint32_t f = 0; f < t.nf; f++) {
      r.exported[k] = f;
      REQUIRE(witness_exports(&t) == (f == is));
    }
    r.exported[k] = is;
  }
  /* A link of an entry leads where it has to, and none is missing. */
  for (uint32_t k = 0; k < t.nlinks; k++) {
    if (r.link[k].at < r.start[t.nf])
      continue;
    const Link is = r.link[k];
    r.link[k].target =
        is.target == LINK_TRAP ? LINK_ROUTINE(ROUTINE_RETURN) : LINK_TRAP;
    REQUIRE(!witness_exports(&t));
    r.link[k].target = !is.target;
    REQUIRE(!witness_exports(&t));
    r.link[k] = is;
    r.link[k].at++;
    REQUIRE(!witness_exports(&t));
    r.link[k] = is;
    const uint32_t n = t.nlinks;
    t.nlinks = k;
    REQUIRE(!witness_exports(&t));
    t.nlinks = n;
  }
  /* Types that change under an entry change what it has to be. */
  for (uint32_t k = 0; k < t.nexported; k++) {
    Function *f = &p->ir.f[r.exported[k]];
    for (unsigned x = 0; x <= f->arity; x++) {
      unsigned char *type =
          x < f->arity ? &p->ir.ins[f->first + x].type : &f->returns;
      const unsigned char is = *type;
      for (unsigned other = 0; other < TYPE_FIRST; other++) {
        *type = (unsigned char)other;
        const unsigned bytes = type_bytes(other);
        /* A result is stored by its width, a sign makes no difference there,
           and a window and a loan are handed over alike. */
        const bool alike =
            other == is ||
            (x == f->arity && bytes && bytes == type_bytes(is)) ||
            ((is == VIEW || is == LOAN) && (other == VIEW || other == LOAN));
        REQUIRE(witness_exports(&t) == alike);
      }
      *type = is;
    }
    f->shared = false;
    REQUIRE(!witness_exports(&t));
    f->shared = true;
    f->specialized = true;
    REQUIRE(!witness_exports(&t));
    f->specialized = false;
  }
  /* A library is no program, and a program is no library. */
  t = r.t;
  t.nexported = 0;
  REQUIRE(!witness_object(&t, o.bytes, o.size));
  unsigned char image[4096] = {0};
  REQUIRE(!matches_object(&o, image, sizeof image));
  REQUIRE(witness_object(&r.t, o.bytes, o.size));
  printf("library: %lu changes of an object, %lu without a meaning\n", tried,
         accepted);
  free_object(&o);
  release(p);
}

#if CALLS
static uint64_t seed = 11;
static uint64_t random64(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  return seed ^= seed << 17;
}
static unsigned pick(unsigned n) { return (unsigned)(random64() >> 33) % n; }
/* Calls `f` with 17 words as C would hand them over and gives rax and rdx in
   `said`. Registers of the caller hold noise and are put into `after`. */
typedef struct {
  uint64_t said[2], after[6], moved;
} Outcome;
void outside(const void *f, const uint64_t words[17], const uint64_t kept[6],
             Outcome *) ASM_NAME(outside);
__asm__(ASM_FUNCTION(
    outside) "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush "
             "%r15\n"
             "push %rcx\n" /* the outcome */
             "mov %rdi,%rax\nmov %rsi,%r10\n"
             "mov (%rdx),%rbx\nmov 8(%rdx),%rbp\nmov 16(%rdx),%r12\n"
             "mov 24(%rdx),%r13\nmov 32(%rdx),%r14\nmov 40(%rdx),%r15\n"
             "push %rsp\n" /* where the stack has to be */
             "mov $16,%ecx\n1: push (%r10,%rcx,8)\ndec %ecx\ncmp $6,%ecx\njge "
             "1b\n"
             "mov (%r10),%rdi\nmov 8(%r10),%rsi\nmov 16(%r10),%rdx\n"
             "mov 24(%r10),%rcx\nmov 32(%r10),%r8\nmov 40(%r10),%r9\n"
             "call *%rax\n"
             "add $88,%rsp\nlea 8(%rsp),%rcx\nmov (%rsp),%r8\nsub %r8,%rcx\n"
             "add $8,%rsp\npop %r9\n"
             "mov %rax,(%r9)\nmov %rdx,8(%r9)\nmov %rbx,16(%r9)\nmov "
             "%rbp,24(%r9)\n"
             "mov %r12,32(%r9)\nmov %r13,40(%r9)\nmov %r14,48(%r9)\n"
             "mov %r15,56(%r9)\nmov %rcx,64(%r9)\n"
             "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop "
             "%rbx\nret\n" ASM_END(outside)
#ifndef __APPLE__
                 ".section .note.GNU-stack,\"\",@progbits\n.text\n"
#endif
);
typedef struct {
  const char *name;
  unsigned bits;
  bool sign;
} Kind;
static const Kind kinds[] = {
    {"u8", 8, false},   {"i8", 8, true},    {"u16", 16, false},
    {"i16", 16, true},  {"u32", 32, false}, {"i32", 32, true},
    {"u64", 64, false}, {"i64", 64, true},  {"bool", 1, false}};
enum { NUMBERS = 8, BOOLS = 8, ELEMENTS = 5, WORDS = 17 };
typedef struct {
  unsigned kind;
  enum { SCALAR, WINDOW, LENT } how;
} Taken;
static uint64_t low(unsigned bits) { return UINT64_MAX >> (64 - bits); }
/* A number as the programs hash one: its bits without the sign, and the sign.
 */
static uint64_t hashed(uint64_t h, uint64_t v, const Kind *k) {
  h = h * 31 + (v & low(k->sign ? k->bits - 1 : k->bits));
  return k->sign && v >> (k->bits - 1) & 1 ? h * 31 + 1 : h;
}
static void hash(const char *value, const Kind *k) {
  if (k->bits == 1)
    say("h=wrapping_mul(h,31) if %s{h=wrapping_add(h,1)}", value);
  else if (k->sign)
    say("h=wrapping_add(wrapping_mul(h,31),cast(u64,%s&%" PRIu64 "%s))if %s<0%s"
        "{h=wrapping_add(wrapping_mul(h,31),1)}",
        value, low(k->bits - 1), k->name, value, k->name);
  else
    say("h=wrapping_add(wrapping_mul(h,31),cast(u64,%s))", value);
  say("\n");
}
enum { FUNCTIONS = 24 };
typedef struct {
  Taken taken[ARGS];
  unsigned arity, returns, trap; /* returns: a kind, or past all for nothing */
} Form;
/* One function: it hashes what it is given, adds 1 to each element of a loan,
   may allocate, may trap, and gives the hash as its result has room for it. */
static void function(Form *s, unsigned id) {
  s->arity = pick(ARGS + 1);
  s->returns = pick(NUMBERS + 2);
  s->trap = pick(6);
  say("pub fn f%u(", id);
  for (unsigned k = 0; k < s->arity; k++) {
    Taken *t = &s->taken[k];
    t->how = pick(3);
    t->kind = pick(t->how == SCALAR ? NUMBERS + 1 : NUMBERS);
    say("%sx%u:%s%s%s", k ? "," : "", k, t->how == LENT ? "mut " : "",
        kinds[t->kind].name, t->how == SCALAR ? "" : "[]");
  }
  say(")");
  if (s->returns <= NUMBERS)
    say("->%s", kinds[s->returns].name);
  say("{let mut h=%u let mut i=0\n", id);
  for (unsigned k = 0; k < s->arity; k++) {
    const Kind *t = &kinds[s->taken[k].kind];
    char value[32];
    snprintf(value, sizeof value, "x%u%s", k,
             s->taken[k].how == SCALAR ? "" : "[i]");
    if (s->taken[k].how != SCALAR)
      say("h=wrapping_add(wrapping_mul(h,31),len(x%u))i=0 while i<len(x%u){", k,
          k);
    hash(value, t);
    if (s->taken[k].how == LENT)
      say("%s=wrapping_add(%s,1%s)", value, value, t->name);
    if (s->taken[k].how != SCALAR)
      say("i=i+1}");
  }
  if (s->trap < 2) /* a buffer of each kind is live when it stops */
    say("let o=own(u64,%u)region{let mut a=alloc(u8,3000)a[h%%3000]=1u8 "
        "if h%%2==0{a[len(o)+3000]=1u8}h=wrapping_add(h,cast(u64,a[h%%3000]))}",
        pick(2) ? 9 : 900);
  if (s->returns == NUMBERS)
    say("let r=h&1 r==1");
  else if (s->returns < NUMBERS && kinds[s->returns].bits == 64 &&
           !kinds[s->returns].sign)
    say("h");
  else if (s->returns < NUMBERS && kinds[s->returns].sign)
    say("let r=cast(%s,h&%" PRIu64 ")if h&256==0{return 0%s-r}r",
        kinds[s->returns].name, low(kinds[s->returns].bits - 1),
        kinds[s->returns].name);
  else if (s->returns < NUMBERS)
    say("cast(%s,h&%" PRIu64 ")", kinds[s->returns].name,
        low(kinds[s->returns].bits));
  say("}\n");
}
/* A place for elements of any width, with noise around them. */
typedef struct {
  unsigned char before[16], at[ELEMENTS * 8], behind[16];
} Elements;
static void noise(void *at, size_t n) {
  for (size_t k = 0; k < n; k++)
    ((unsigned char *)at)[k] = (unsigned char)random64();
}
static unsigned long returned, stopped, turned_away, starved;
static bool refused_map; /* during this call */
#ifdef __APPLE__
static unsigned long kept_back;
/* The system for the library: it always leaves a number in errno, now and then
   has no memory, and now and then says that it took nothing back. */
static void *some_memory(void *at, size_t n, int may, int how, int file,
                         off_t from) {
  static unsigned turn;
  void *made = MAP_FAILED;
  if (++turn % 7)
    made = mmap(at, n, may, how, file, from);
  else
    refused_map = true;
  errno = ENOMEM;
  return made;
}
static int some_release(void *at, size_t n) {
  static unsigned turn;
  REQUIRE(!munmap(at, n));
  errno = EINVAL;
  kept_back += !(++turn % 5);
  return turn % 5 ? 0 : -1;
}
#endif
static void call(const Form *s, unsigned id, const unsigned char *entry) {
  static Elements given[ARGS], want[ARGS];
  uint64_t words[WORDS], kept[6], h = id;
  noise(words, sizeof words);
  noise(kept, sizeof kept);
  noise(given, sizeof given);
  memcpy(want, given, sizeof want);
  unsigned n = 0;
  bool long_ = false;
  for (unsigned k = 0; k < s->arity; k++) {
    const Kind *t = &kinds[s->taken[k].kind];
    if (s->taken[k].how == SCALAR) { /* the noise above it stays */
      h = hashed(h, words[n++] & low(t->bits), t);
      continue;
    }
    const unsigned elements = pick(ELEMENTS + 1), bytes = t->bits / 8;
    words[n++] = (uintptr_t)given[k].at;
    words[n++] = elements;
    h = h * 31 + elements;
    for (unsigned j = 0; j < elements; j++) {
      const uint64_t v = get(given[k].at + j * bytes, bytes);
      h = hashed(h, v, t);
      for (unsigned b = 0; s->taken[k].how == LENT && b < bytes; b++)
        want[k].at[j * bytes + b] = (unsigned char)((v + 1) >> (8 * b));
    }
    if (!pick(40)) {
      words[n - 1] = pick(2) ? (1 << 20) + 1 : UINT64_MAX;
      long_ = true;
    }
  }
  unsigned char result[24], kept_result[24];
  noise(result, sizeof result);
  memcpy(kept_result, result, sizeof result);
  words[n] = (uintptr_t)(result + 8);
  Outcome is;
  refused_map = false;
  errno = EDOM; /* which is the caller's, however the call ends */
  outside(entry, words, kept, &is);
  REQUIRE(errno == EDOM);
  REQUIRE(!memcmp(is.after, kept, sizeof kept) && !is.moved);
  if (long_) {
    REQUIRE(is.said[0] == 410 && !is.said[1]);
    turned_away++;
    memcpy(want, given, sizeof want);
    for (unsigned k = 0; k < sizeof result; k++)
      REQUIRE(result[k] == kept_result[k]);
    return;
  }
  REQUIRE(!memcmp(want, given, sizeof want));
  if (refused_map) {
    REQUIRE((uint32_t)is.said[0] == 406 &&
            !memcmp(result, kept_result, sizeof result));
    starved++;
    return;
  }
  if (s->trap < 2) {
    if (h % 2 == 0) { /* index 3009 or 3900 of 3000 */
      const uint32_t start = (uint32_t)(is.said[0] >> 32),
                     end = (uint32_t)is.said[1];
      REQUIRE((uint32_t)is.said[0] == 403 && !(is.said[1] >> 32) &&
              start < end && end <= length);
      char name[16];
      snprintf(name, sizeof name, "pub fn f%u(", id);
      const char *from = strstr(text, name);
      const char *a = from ? strstr(from, "a[len(o)") : NULL;
      REQUIRE(a && start == (size_t)(a - text) + 1);
      REQUIRE(!memcmp(result, kept_result, sizeof result));
      stopped++;
      return;
    }
    h++;
  }
  REQUIRE(!is.said[0] && !is.said[1]);
  returned++;
  if (s->returns <= NUMBERS) {
    const Kind *t = &kinds[s->returns];
    uint64_t v = h & low(t->sign ? t->bits - 1 : t->bits);
    if (t->sign && !(h & 256))
      v = 0 - v;
    const unsigned bytes = t->bits < 8 ? 1 : t->bits / 8;
    for (unsigned b = 0; b < bytes; b++)
      kept_result[8 + b] = (unsigned char)(v >> (8 * b));
  }
  REQUIRE(!memcmp(result, kept_result, sizeof result));
}
enum { CODE_ROOM = 1 << 20 };
#ifdef __APPLE__
/* Puts the text of an object for this system into place, with a jump behind it
   for each function of the system that it calls, and says where each exported
   function is. This believes the object, which other tests check. */
static void placed(const Program *p, unsigned char *code, uint32_t *entry) {
  enum { TEXT = 320, SECTION = 104, SYMTAB = 208, THROUGH = 14 };
  const Source source = root();
  Object o;
  Error e;
  REQUIRE(emit_library(p, find_target("x86_64-macos"), &source, &o, &e));
  const uint32_t size = (uint32_t)get(o.bytes + SECTION + 40, 8),
                 links = (uint32_t)get(o.bytes + SECTION + 56, 4),
                 nlinks = (uint32_t)get(o.bytes + SECTION + 60, 4),
                 symbols = (uint32_t)get(o.bytes + SYMTAB + 8, 4),
                 strings = (uint32_t)get(o.bytes + SYMTAB + 16, 4);
  uint32_t jump = (size + 15) / 16 * 16;
  REQUIRE(nlinks && jump + nlinks * THROUGH <= CODE_ROOM);
  memcpy(code, o.bytes + TEXT, size);
  for (uint32_t k = 0; k < nlinks; k++, jump += THROUGH) {
    const unsigned char *link = o.bytes + links + 8 * k;
    const uint32_t at = (uint32_t)get(link, 4),
                   symbol = (uint32_t)get(link + 4, 3), d = jump - at - 4;
    const char *name = (const char *)o.bytes + strings +
                       get(o.bytes + symbols + 16 * symbol, 4);
    const void *to = dlsym(RTLD_DEFAULT, name + 1);
    void *(*const memory)(void *, size_t, int, int, int, off_t) = some_memory;
    int (*const release_)(void *, size_t) = some_release;
    if (!strcmp(name, "_mmap"))
      memcpy(&to, &memory, sizeof to);
    else if (!strcmp(name, "_munmap"))
      memcpy(&to, &release_, sizeof to);
    REQUIRE(to && *name == '_');
    memcpy(code + at, &d, sizeof d);
    memcpy(code + jump, "\xff\x25\0\0\0\0", 6); /* jmp *(%rip) */
    memcpy(code + jump + 6, &to, sizeof to);
  }
  /* The symbols that only this file sees come first. */
  const uint32_t first = (uint32_t)get(o.bytes + SYMTAB + 24 + 16, 4);
  REQUIRE(get(o.bytes + SYMTAB + 24 + 20, 4) == FUNCTIONS);
  for (unsigned k = 0; k < FUNCTIONS; k++)
    entry[k] = (uint32_t)get(o.bytes + symbols + 16 * (first + k) + 8, 8);
  free_object(&o);
}
#else
static void placed(const Program *p, const Object *o, unsigned char *code,
                   uint32_t *entry) {
  static Read r;
  read_library(&r, p, o);
  REQUIRE(r.t.nexported == FUNCTIONS && r.t.size <= CODE_ROOM);
  memcpy(code, r.t.text, r.t.size);
  for (uint32_t k = 0; k < r.t.nlinks; k++) {
    const Link *l = &r.link[k];
    const uint32_t to = l->target < r.t.nf ? r.start[l->target]
                                           : r.t.routine[LINK_TRAP - l->target],
                   d = to - l->at - 4;
    memcpy(code + l->at, &d, sizeof d);
  }
  for (unsigned k = 0; k < FUNCTIONS; k++)
    entry[k] = r.start[r.t.nf + k];
}
#endif
static void calls(unsigned programs) {
  static Form shape[FUNCTIONS];
  unsigned char *code = mmap(NULL, CODE_ROOM, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(code != MAP_FAILED);
  for (unsigned round = 0; round < programs; round++) {
    length = 0;
    for (unsigned k = 0; k < FUNCTIONS; k++)
      function(&shape[k], k);
    say("fn main()->u64{1}");
    Object o;
    Program *p = made(&o);
    uint32_t entry[FUNCTIONS];
    REQUIRE(!mprotect(code, CODE_ROOM, PROT_READ | PROT_WRITE));
#ifdef __APPLE__
    placed(p, code, entry);
#else
    placed(p, &o, code, entry);
#endif
    REQUIRE(!mprotect(code, CODE_ROOM, PROT_READ | PROT_EXEC));
    for (unsigned k = 0; k < FUNCTIONS; k++)
      for (unsigned turn = 0; turn < 40; turn++)
        call(&shape[k], k, code + entry[k]);
    free_object(&o);
    release(p);
  }
  REQUIRE(!munmap(code, CODE_ROOM));
  printf("library: %lu calls returned, %lu trapped, %lu were refused\n",
         returned, stopped, turned_away);
  REQUIRE(returned > 1000 && stopped > 100 && turned_away > 100);
#ifdef __APPLE__
  printf("library: %lu calls had no memory, %lu mappings were kept back\n",
         starved, kept_back);
  REQUIRE(starved > 100 && kept_back > 100);
#endif
}
#endif
/* C for a part of another program: which functions it has, their exact form,
   and what is refused with nothing written. */
static bool part(const char *source, char *out, size_t room) {
  length = 0;
  say("%s", source);
  Error e = {0};
  Program *p = compile((const unsigned char *)text, length, &e);
  FILE *f = tmpfile();
  REQUIRE(p && f);
  const Source from = root();
  const bool ok = emit_c_part(p, &from, f);
  const long n = ftell(f);
  REQUIRE(n >= 0 && (size_t)n < room && (ok || !n));
  rewind(f);
  REQUIRE(fread(out, 1, (size_t)n, f) == (size_t)n);
  out[n] = 0;
  fclose(f);
  release(p);
  return ok;
}
static void parts(void) {
  static char c[1 << 16];
  REQUIRE(part("fn idle(){1} fn used(a:u8){a} "
               "pub fn first(b:u8[],c:mut u16[],d:u32){c[0]=1} "
               "pub fn last(a:u8)->u8{used(a)} fn main(){idle()}",
               c, sizeof c));
  /* The last two of the file, in this form, and no function that they do not
     need: neither main nor what only main calls. */
  static const char end[] =
      "void erydan_first(const uint8_t *p0,size_t n0,uint16_t *p1,size_t n1,"
      "uint32_t v2){\nf2(p0,n0,p1,n1,v2);\n}\n"
      "uint8_t erydan_last(uint8_t v0){\nreturn (uint8_t)f3(v0);\n}\n";
  REQUIRE(strlen(c) > strlen(end) &&
          !strcmp(c + strlen(c) - strlen(end), end));
  REQUIRE(strstr(c, " f1(") && !strstr(c, " f0(") && !strstr(c, " f4(") &&
          !strstr(c, "main("));
  REQUIRE(part("pub fn f(){7} fn main(){0}", c, sizeof c));
  REQUIRE(strstr(c, "uint64_t erydan_f(void){\nreturn (uint64_t)f0();\n}\n"));
  /* A helper is written if a function that is written uses it. Any other is an
     unused function, which a build with warnings as errors does not take. */
  static const struct {
    const char *body, *helper;
  } bulk[] = {{"a[0]=1", NULL},
              {"if text::put(a,0,b){a[0]=1}", "ery_put("},
              {"a[0]=cast(u8,text::find_byte(b,1,0).index&1)", "ery_find_byte("},
              {"a[0]=cast(u8,text::count_byte(b,1,0)&1)", "ery_count_byte("},
              {"if text::equals(b,b){a[0]=1}", "ery_eq_bytes("},
              {"if text::starts_with(b,b){a[0]=1}", "ery_prefix_bytes("}};
  for (unsigned k = 0; k < sizeof bulk / sizeof *bulk; k++) {
    char source[200];
    snprintf(source, sizeof source,
             "import std::text pub fn f(a:mut u8[],b:u8[]){%s} fn main(){0}",
             bulk[k].body);
    REQUIRE(part(source, c, sizeof c));
    for (unsigned j = 1; j < sizeof bulk / sizeof *bulk; j++) {
      char defined[64];
      snprintf(defined, sizeof defined, "static uint64_t %s", bulk[j].helper);
      REQUIRE(!strstr(c, defined) == (j != k));
    }
  }
  static const char *const not[] = {
      "fn main(){0}",
      "fn f(){1} fn main(){f()}",
      "generic fn f(a){a} fn main(){f(1)}",
      "pub fn f(a:i8){a} fn main(){0}",
      "pub fn f(a:bool){1} fn main(){0}",
      "pub fn f(a:i32[]){1} fn main(){0}",
      "pub fn f()->i64{1} fn main(){0}",
      "pub fn f(){own(1)} fn main(){0}",
      "pub struct S{a:u8} pub fn f(s:S){1} fn main(){0}",
      "import std::io pub fn f(){1} fn main(){0}",
      "import std::args pub fn f(){1} fn main(){0}",
      "import std::net pub fn f(){1} fn main(){0}"};
  for (unsigned k = 0; k < sizeof not / sizeof *not; k++)
    REQUIRE(!part(not[k], c, sizeof c));
}
int main(void) {
  parts();
  diagnostics();
  header();
  runtimes();
  reserved();
  misplaced();
  forged();
#if CALLS
  calls(60);
#else
  puts("library: nothing called on this host");
#endif
  return 0;
}
