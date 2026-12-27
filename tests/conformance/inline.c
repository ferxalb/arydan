/* Short functions in the place of their calls. The two expansions of a program,
   that of the generator and that of the witness, are the same and valid, have
   the calls that are said here, and mean the same as the program: value, trap,
   place and module. The code of each is accepted at once. */
#include "ir/internal.h"
#include "once.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *now = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static unsigned count(const IR *p, unsigned op) {
  unsigned n = 0;
  for (unsigned k = 0; k < p->count; k++)
    n += p->ins[k].op == op;
  return n;
}
static void outcome(const Program *p, char out[64]) {
  uint64_t value;
  Error e;
  if (evaluate(p, &value, &e))
    snprintf(out, 64, "%" PRIu64, value);
  else
    snprintf(out, 64, "E%u %u %u in %u", e.code, e.at.start, e.at.end,
             e.source);
}
/* What becomes of a program: how many calls stay in it, and what it gives. */
static void checked(const Program *p, unsigned calls, const char *want) {
  Program *expanded;
  Object o;
  Error e;
  char got[64];
  REQUIRE(expand_once(p, &expanded));
  const Program *is = expanded ? expanded : p;
  if (count(&is->ir, CALL) != calls)
    fprintf(stderr, "%u calls stay and not %u\n", count(&is->ir, CALL), calls);
  REQUIRE(count(&is->ir, CALL) == calls);
  outcome(p, got);
  if (want && strcmp(got, want))
    fprintf(stderr, "%s and not %s\n", got, want);
  REQUIRE(!want || !strcmp(got, want));
  if (expanded) {
    char again[64];
    outcome(expanded, again);
    REQUIRE(!strcmp(got, again));
  }
  static const char *const targets[] = {"x86_64-linux", "x86_64-macos",
                                        "aarch64-macos"};
  for (unsigned k = 0; k < 3; k++) {
    REQUIRE(emit_once(p, find_target(targets[k]), &o, &e));
    free_object(&o);
  }
  free(expanded);
}
static Program *built(const char *const *text, unsigned n) {
  Source all[2];
  static const char *const names[] = {"root", "m"};
  Error e;
  now = text[0];
  REQUIRE(n <= 2);
  for (unsigned k = 0; k < n; k++)
    all[k] =
        (Source){names[k], (const unsigned char *)text[k], strlen(text[k])};
  Program *p = compile_modules(all, n, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
static void one(const char *text, unsigned calls, const char *want) {
  Program *p = built(&text, 1);
  checked(p, calls, want);
  release(p);
}
/* A body of `n` steps, which is put in up to 12. */
static void length(unsigned n, unsigned calls) {
  char text[512], want[32];
  size_t at = (size_t)snprintf(text, sizeof text, "fn f(a:u64)->u64{~a");
  for (unsigned k = 1; k < n; k++)
    at += (size_t)snprintf(text + at, sizeof text - at, "^a");
  snprintf(text + at, sizeof text - at, "} fn main()->u64{f(5)}");
  snprintf(want, sizeof want, "%" PRIu64,
           n % 2 ? ~UINT64_C(5) : ~UINT64_C(5) ^ 5);
  one(text, calls, want);
}
/* Calls of a body of 12 steps until the function that calls is full, after
   which the others stay. */
static void full(void) {
  enum { CALLS = 400, BODY = 12 };
  static char text[1 << 14];
  size_t at = (size_t)snprintf(text, sizeof text,
                               "fn f(a:u64)->u64{~a^a^a^a^a^a^a^a^a^a^a^a}"
                               "fn main()->u64{let v=1");
  for (unsigned k = 0; k < CALLS; k++)
    at += (size_t)snprintf(text + at, sizeof text - at, " let v%u=f(v)", k);
  snprintf(text + at, sizeof text - at, " v}");
  const char *source = text;
  Program *p = built(&source, 1), *expanded;
  /* v and the calls, each of which adds 11. */
  const unsigned size = p->ir.f[1].end - p->ir.f[1].first,
                 fit = (OPS - size) / (BODY - 1);
  REQUIRE(size == CALLS + 1 && fit < CALLS);
  checked(p, CALLS - fit, "1");
  REQUIRE(expand_once(p, &expanded) && expanded);
  const Function *f = &expanded->ir.f[1];
  REQUIRE(f->end - f->first <= OPS && f->end - f->first + BODY - 1 > OPS);
  free(expanded);
  release(p);
}
/* As many calls as fill a program: it gains until it is as long as a program
   may be, less than one body, and the calls after that stay. */
static void filled(void) {
  enum { PARTS = 35, EACH = 32, CALLS = 262, BODY = 12, ROOM = 1 << 16 };
  static char text[PARTS + 1][ROOM], names[PARTS + 1][8];
  static Source all[PARTS + 1];
  size_t at = 0;
  Error e;
  now = "a program of the largest size";
  for (unsigned m = 1; m <= PARTS; m++) {
    size_t to = (size_t)snprintf(text[m], ROOM,
                                 "fn f(a:u64)->u64{~a^a^a^a^a^a^a^a^a^a^a^a}");
    for (unsigned k = 0; k < EACH; k++) {
      to += (size_t)snprintf(text[m] + to, ROOM - to,
                             "pub fn g%u(a:u64)->u64{let mut v=a ", k);
      for (unsigned n = 0; n < CALLS; n++)
        to += (size_t)snprintf(text[m] + to, ROOM - to, "v=f(v) ");
      to += (size_t)snprintf(text[m] + to, ROOM - to, "v}");
    }
    REQUIRE(to < ROOM);
    snprintf(names[m], sizeof names[m], "m%u", m);
    all[m] = (Source){names[m], (const unsigned char *)text[m], to};
    at += (size_t)snprintf(text[0] + at, ROOM - at, "import m%u\n", m);
  }
  at += (size_t)snprintf(text[0] + at, ROOM - at, "fn main()->u64{m1::g0(3)}");
  all[0] = (Source){"root", (const unsigned char *)text[0], at};
  Program *p = compile_modules(all, PARTS + 1, &e), *expanded;
  REQUIRE(p && expand_once(p, &expanded) && expanded);
  const uint32_t gained = expanded->ir.count - p->ir.count,
                 calls = count(&p->ir, CALL);
  REQUIRE(calls == PARTS * EACH * CALLS + 1);
  REQUIRE(expanded->ir.count <= PROGRAM_OPS &&
          expanded->ir.count + BODY - 1 > PROGRAM_OPS);
  REQUIRE(count(&expanded->ir, CALL) == calls - gained / (BODY - 1));
  free(expanded);
  release(p);
}
#define MAIN(x) " fn main()->u64{" x "}"
int main(void) {
  /* As a value, an argument, in each other, and as the end of a function. */
  one("fn f(a:u64,b:u64)->u64{a*b+1}" MAIN("f(f(2,3),f(4,5))+f(1,1)"), 0,
      "150");
  one("fn f(a:u64)->u64{a+1} fn g(a:u64)->u64{f(a)*f(a+1)}" MAIN("g(g(1))"), 0,
      "56");
  one("fn f(a:u64)->u64{a+1}" MAIN("let mut i=0 while f(i)<9{i=f(i)} i"), 0,
      "8");
  one("fn n(a:bool)->bool{!a} fn l(a:i8,b:i8)->bool{a<b}"
      "fn c(a:i8)->i32{cast(i32,a)*100}" MAIN(
          "if n(l(3,-4)){return cast(u64,c(7))} 0"),
      0, "700");
  /* Which stay: without a parameter, with a slot, a second block or storage,
     one that gives back its parameter, or gives nothing. */
  one("fn f()->u64{3+4}" MAIN("f()"), 1, "7");
  one("fn f(a:u64)->u64{let mut b=a b+1}" MAIN("f(3)"), 1, "4");
  one("fn f(a:u64)->u64{if a>1{return 5} 6}" MAIN("f(3)"), 1, "5");
  one("fn f(a:bool)->bool{a&&!a}" MAIN("if f(true){return 1} 2"), 1, "2");
  one("fn f(a:u64[])->u64{len(a)+1}" MAIN("let x=[1,2] f(x)"), 1, "3");
  one("fn f(a:u64)->u64{let b=[a,2] b[1]}" MAIN("f(3)"), 1, "2");
  one("fn f(a:u64)->u64{a}" MAIN("f(3)"), 1, "3");
  one("fn f(a:u64)->u64{let b=a+1 a}" MAIN("f(3)"), 1, "3");
  one("struct S{a:u64} fn f(a:S,b:u64)->u64{b+1}" MAIN("f(S{a:1},2)"), 1, "3");
  /* One that gives a value from before its end goes. */
  one("fn f(a:u64)->u64{let b=a+1 let c=a*2 b}" MAIN("f(3)"), 0, "4");
  one("fn f(a:u64){let b=a+1}" MAIN("f(3) 4"), 1, "4");
  one("struct S{a:u64} fn f(a:S)->u64{a.a+1}" MAIN("f(S{a:1})"), 1, "2");
  one("enum E:u8{A=1,B=2} fn f(a:E)->bool{a==E::A}" MAIN(
          "if f(E::B){return 1} 2"),
      1, "2");
  one("struct S{a:u64} fn f(a:u64)->S{S{a:a}}" MAIN("f(3).a"), 1, "3");
  /* One that calls such a function stays, and takes others in. */
  one("fn f(a:u64)->u64{let mut b=a b+1} fn g(a:u64)->u64{a*2}"
      "fn h(a:u64)->u64{f(g(a))}" MAIN("h(3)"),
      2, "7");
  length(1, 0);
  length(11, 0);
  length(12, 0);
  length(13, 1);
  /* Together they may be too long. The inner one is put in all the same. */
  one("fn f(a:u64)->u64{~a^a^a^a^a^a} fn g(a:u64)->u64{f(f(a))}" MAIN("g(5)"),
      0, "18446744073709551615");
  one("fn f(a:u64)->u64{~a^a^a^a^a^a} fn g(a:u64)->u64{f(f(a))^a}" MAIN("g(5)"),
      1, "18446744073709551610");
  full();
  filled();
  /* A trap is where the function says, and the first one comes first. */
  one("fn f(a:u64,b:u64)->u64{a/b-a}" MAIN("f(6,0)+1/0"), 0, "E402 24 25 in 0");
  one("fn f(a:u64,b:u64)->u64{a/b-a}" MAIN("f(6,2)"), 0, "E401 26 27 in 0");
  one("fn f(a:u8)->u8{a+1}" MAIN("let b=f(cast(u8,1/0)) 2"), 0, NULL);
  one("fn f(a:u8)->u8{a+1}" MAIN("cast(u64,f(255u8))"), 0, "E401 16 17 in 0");
  /* Steps of a body whose values are known, at both sides of each trap. */
  static const char *const types[] = {"u8", "u16", "u32", "u64"};
  for (unsigned k = 0; k < 4; k++) {
    const unsigned bits = 8u << k;
    const uint64_t most = UINT64_MAX >> (64 - bits);
    const struct {
      const char *op;
      uint64_t a, b;
      bool goes;
      uint64_t is;
    } steps[] = {{"+", most - 1, 1, true, most},
                 {"+", most, 1, false, 0},
                 {"+", most, most, false, 0},
                 {"-", 5, 5, true, 0},
                 {"-", 5, 6, false, 0},
                 {"-", 0, most, false, 0},
                 {"<<", 1, bits - 1, true, most / 2 + 1},
                 {"<<", 2, bits - 1, false, 0},
                 {"<<", 1, bits, false, 0},
                 {"<<", 0, bits, false, 0},
                 {"<<", most, 0, true, most},
                 {">>", most, bits - 1, true, 1},
                 {">>", most, bits, false, 0},
                 {">>", most, 0, true, most}};
    for (unsigned n = 0; n < sizeof steps / sizeof *steps; n++) {
      char text[256], want[32];
      const char *t = types[k],
                 *by = steps[n].op[1] ? "u64" : t; /* what is counted by */
      snprintf(text, sizeof text,
               "fn f(a:%s,b:%s)->%s{a%sb} fn main()->u64{cast(u64,f(%" PRIu64
               "%s,%" PRIu64 "%s))}",
               t, by, t, steps[n].op, steps[n].a, t, steps[n].b, by);
      snprintf(want, sizeof want, "%" PRIu64, steps[n].is);
      one(text, 0, steps[n].goes ? want : NULL);
      const char *source = text;
      Program *p = built(&source, 1), *expanded;
      char got[64];
      outcome(p, got);
      REQUIRE((got[0] == 'E') == !steps[n].goes);
      REQUIRE(expand_once(p, &expanded) && expanded);
      const Function *f = &expanded->ir.f[1];
      unsigned kept = 0;
      for (unsigned at = f->first; at < f->end; at++)
        kept += expanded->ir.ins[at].op != CONSTANT &&
                expanded->ir.ins[at].op != CAST;
      REQUIRE(kept == !steps[n].goes);
      free(expanded);
      release(p);
    }
  }
  /* Only in its own module, whose source its traps are in. */
  static const char *const two[] = {
      "import m fn h(a:u64)->u64{a+1}" MAIN("m::f(h(0))"),
      "fn g(a:u64)->u64{a-1} pub fn f(a:u64)->u64{g(a)-1}"};
  Program *p = built(two, 2);
  checked(p, 1, "E401 47 48 in 1");
  release(p);
  static const char *const through[] = {
      "import m fn h(a:u64)->u64{m::f(a)+1}" MAIN("h(3)"),
      "pub fn f(a:u64)->u64{a*2}"};
  p = built(through, 2);
  checked(p, 2, "7");
  release(p);
  printf("short functions: checked\n");
  return 0;
}
