/* Memory Core: diagnostics, semantics, limits, hostile EryIR, host allocation
   failure and bounded fuzzing. */
#include "../ir_tables.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *s, Error *e) {
  return compile((const unsigned char *)s, strlen(s), e);
}
/* Evaluates and requires every host allocation to have been released. */
static bool balanced(const Program *p, uint64_t fuel, unsigned fail_at,
                     uint64_t *v, Error *e, unsigned *made) {
  Run run = {.fuel = fuel, .fail_at = fail_at};
  bool ok = evaluate_run(p, &run, v, e);
  REQUIRE(run.allocations == run.releases);
  if (made)
    *made = run.allocations;
  return ok;
}
/* before + token + after must report code exactly at token. */
static void at(int line, unsigned code, const char *before, const char *token,
               const char *after) {
  char s[2048];
  REQUIRE((size_t)snprintf(s, sizeof s, "%s%s%s", before, token, after) <
          sizeof s);
  unsigned a = (unsigned)strlen(before), b = a + (unsigned)strlen(token);
  Error e;
  Program *p = build(s, &e);
  uint64_t v;
  if (p) {
    if (balanced(p, FUEL, 0, &v, &e, NULL))
      e = (Error){0};
    release(p);
  }
  if (e.code != code || e.at.start != a || e.at.end != b) {
    fprintf(stderr, "line %d: got E%03u %u %u, want E%03u %u %u\n%s\n", line,
            e.code, e.at.start, e.at.end, code, a, b, s);
    exit(1);
  }
}
#define AT(code, before, token, after) at(__LINE__, code, before, token, after)
static void value(int line, const char *s, uint64_t want) {
  Error e;
  Program *p = build(s, &e);
  uint64_t got = 0;
  if (!p || !balanced(p, FUEL, 0, &got, &e, NULL) || got != want) {
    fprintf(stderr, "line %d: E%03u %u %u value %" PRIu64 "\n%s\n", line,
            e.code, e.at.start, e.at.end, got, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
#define M "fn main()->u64{"
#define SUM                                                                    \
  "fn sum(x:u64[])->u64{let mut t=0 let mut i=0 while i<len(x){t=t+x[i] "      \
  "i=i+1} t}"

static void semantics(void) {
  VALUE(M "let a=[4,5,6] a[0]*100+a[2]}", 406);
  VALUE(M "let a=array(5) a[0]+a[4]+len(a)}", 5);
  VALUE(M "let a=[] len(a)+len(a[..])+len(a[0..0])}", 0);
  VALUE(M "let a=array(0) let s=a[..] len(s)}", 0);
  VALUE(M "region{let b=alloc(0) let s=b[..] return len(b)+len(s[0..])}}", 0);
  VALUE(M "region{let b=alloc(3) return b[0]+b[1]+b[2]}}", 0);
  VALUE(M "let mut a=[1,2] let c=copy(a) a[0]=9 c[0]*10+a[0]}", 19);
  VALUE(M "let mut a=[1,2] let mut c=copy(a) let d=copy(c) c[1]=7 "
          "a[1]*100+c[1]*10+d[1]}",
        272);
  VALUE(M "let a=[1,2,3,4,5] let s=a[1..4] let t=s[1..] let u=s[..1] "
          "len(s)*100+t[0]*10+u[0]+len(a[5..])}",
        332);
  /* Loops re-run declarations with fresh, zeroed storage. */
  VALUE(M "let mut i=0 let mut t=0 while i<3{let mut a=array(2) t=t*10+a[0] "
          "a[0]=i+1 t=t+a[0] i=i+1} t}",
        123);
  VALUE(M "let mut i=0 let mut t=0 region{while i<3{let mut b=alloc(2) "
          "t=t*10+b[1] b[1]=5 t=t+b[1] i=i+1}} t}",
        555);
  /* Writes are allowed again once the block that held a view has ended. */
  VALUE(M "let mut a=[1] if true{let s=a[..] if s[0]!=1{return 0}} a[0]=2 "
          "a[0]}",
        2);
  /* A temporary view lasts no longer than its expression. */
  VALUE(SUM M "let mut a=[1,2,3] a[0]=sum(a[..]) a[1]=sum(a[0..2])+len(a[1..]) "
              "a[1]}",
        10);
  VALUE(SUM M "let a=[1,2] let b=[3] sum(a[..])*10+sum(b[..])}", 33);
  VALUE("fn f(x:u64[],y:u64[])->u64{x[0]+y[1]}" M "let a=[5,6] f(a[..],a[..])}",
        11);
  VALUE(SUM "fn pass(x:u64[])->u64{let y=x sum(y)+sum(x[1..])}" M
            "let a=[1,2,3] pass(a[..])}",
        11);
  /* Early return leaves nested regions, inner first. */
  VALUE("fn f(c:bool)->u64{region{let mut a=alloc(1) region{let mut b=alloc(2) "
        "if c{return 1} b[0]=1} a[0]=2 return a[0]}}" M
        "let mut i=0 let mut t=0 while i<100{t=t+f(true)*10+f(false) i=i+1} t}",
        1200);
  VALUE(M "let mut i=0 while i<5000{region{let b=alloc(1000) i=i+1+b[999]}} i}",
        5000);
  VALUE(M "let a=[1,2] let i=1 a[i]+a[i-1]*10}", 12);
}
static void traps(void) {
  AT(403, M "let a=[1,2] a", "[", "2]}");
  AT(403, M "let a=array(0) a", "[", "0]}");
  AT(403, M "let mut a=[1] a", "[", "1]=0 0}");
  AT(403, M "let a=[1,2,3] let s=a[1..2] s", "[", "1]}");
  AT(403, M "region{let b=alloc(4) return b", "[", "18446744073709551615]}}");
  AT(404, M "let a=[1,2] len(a[2", "..", "1])}");
  AT(404, M "let a=[1,2] len(a[0", "..", "3])}");
  AT(404, M "let a=[1,2] len(a[3", "..", "])}");
  AT(404, M "let a=[1,2] let s=a[0..1] len(s[0", "..", "2])}");
  /* Index, then value, then the check. */
  AT(402, M "let mut a=[1] a[5]=1", "/", "0 0}");
  AT(402, M "let mut a=[1] a[1", "/", "0]=0-1 0}");
  AT(401, M "let a=[1] a[0", "-", "1]}");
  AT(402, M "let a=[1,1", "/", "0] 0}");
}
static void budget(void) {
  /* The largest buffer, and two that fill the budget exactly. */
  VALUE(M "region{let b=alloc(1048576) return len(b)+b[1048575]}}", 1048576);
  VALUE(M
        "region{let a=alloc(1048575) let b=alloc(1) let c=alloc(0) return 1}}",
        1);
  AT(405, M "region{let b=", "alloc", "(1048577) return 1}}");
  AT(405, M "region{let a=alloc(1048576) let b=", "alloc", "(1) return 1}}");
  AT(405, M "region{let b=", "alloc", "(18446744073709551615) return 1}}");
  /* A released region returns its budget. */
  VALUE(M "region{let a=alloc(1048576)} region{let b=alloc(1048576)} 1}", 1);
  /* Allocation records are bounded too, including empty ones. */
  VALUE(M "region{let mut i=0 while i<4096{let b=alloc(0) i=i+1}} 1}", 1);
  AT(405, M "region{let mut i=0 while i<4097{let b=", "alloc",
     "(0) i=i+1}} 1}");
}
static void diagnostics(void) {
  AT(213, M "let a=[1] let b=", "a", " 0}");
  AT(213, M "let mut a=[1] ", "a", "=2 0}");
  AT(213, M "let a=[1] return ", "a", "}");
  AT(213, "fn f(x:u64)->u64{0}" M "let a=[1] f(", "a", ")}");
  AT(213, M "region{let b=alloc(1) let c=", "b", "} 0}");
  AT(103, M "region{return len(", "alloc", "(1))}}");
  AT(213, M "region{return ", "alloc", "(1)}}");
  AT(213, "fn f(x:u64[])->u64{0}" M "f(", "[", "1])}");
  AT(213, M "1+", "array", "(1)}");
  AT(213, M "return ", "copy", "(a)}");
  AT(214, M "let a=[1] let mut ", "s", "=a[..] 0}");
  AT(215, "fn f(x:u64[])->u64{", "x", "[0]=1 0}" M "0}");
  AT(215, M "let mut a=[1] let s=a[..] ", "s", "[0]=2 0}");
  AT(216, M "let mut a=[1] let s=a[..] ", "a", "[0]=2 s[0]}");
  AT(216, M "let mut a=[1] let s=a[..] if true{", "a", "[0]=2} s[0]}");
  AT(216, M "let mut a=[1] let s=a[..] let t=s[..] while false{", "a",
     "[0]=2} 0}");
  AT(216, M "let mut a=[1,2] let s=a[1..] ", "a", "[0]=s[0] 0}");
  AT(216, M "region{let mut b=alloc(1) let s=b[..] ", "b", "[0]=1} 0}");
  AT(216, M "let mut a=[1] let s=a[..] ", "a", "[0]=1}");
  AT(217, M "let b=", "alloc", "(1) 0}");
  AT(217, M "region{} let b=", "alloc", "(1) 0}");
  AT(209, M "let a=[1] ", "a", "[0]=2 0}");
  AT(209, M "region{let b=alloc(1) ", "b", "[0]=2} 0}");
  /* Nothing can carry storage out of its region. */
  AT(204, M "region{let b=alloc(1)} ", "b", "[0]}");
  AT(204, M "region{let b=alloc(1) let s=b[..]} len(", "s", ")}");
  AT(204, M "if true{let a=[1]} ", "a", "[0]}");
  AT(208, M "let mut x=0 region{let b=alloc(1) x=", "b", "[..]} x}");
  AT(208, M "region{let b=alloc(1) return ", "b", "[..]} 0}");
  AT(208, "fn f(x:u64[])->u64{", "x", "}" M "0}");
  AT(202, "fn f()->u64", "[", "]{0}" M "0}");
  AT(202, M "let x:u64", "[", "4]=0 0}");
  AT(208, M "let a=[1,", "true", "] 0}");
  AT(208, M "let a=[1] a[", "true", "]}");
  AT(208, M "let x=1 ", "x", "[0]}");
  AT(208, M "let x=1 len(", "x", ")}");
  AT(213, M "let a=[1] ", "a", "+1}");
  AT(208, M "let a=[1] a[..]", "+", "1}");
  AT(208, M "region{let b=alloc(1) let c=copy(", "b", ")} 0}");
  AT(208, "fn f(x:u64)->u64{x}" M "let a=[1] f(", "a", "[..])}");
  AT(208, "fn f(x:u64[])->u64{0}" M "f(", "1", ")}");
  AT(204, M "len(", "y", ")}");
  AT(207, M "let a=[1] let ", "a", "=2 0}");
  AT(102, M "let mut a=[1] a[0..1]", "=", "2 0}");
  AT(102, M "region ", "1", "}");
  AT(212, M "region{return 1} ", "2", "}");
  AT(212, M "region{return 1 ", "let", " b=alloc(1)} 0}");
  VALUE(M "region{return 1}}", 1);
  AT(104, M "region{} ", "}", "");
  AT(103, M "let ", "region", "=1 0}");
  AT(103, M "let ", "len", "=1 0}");
  AT(208, M "let a=[1] a[0", ".", "1]}"); /* a single dot reads a field */
}
static void compiles(int line, const char *s, unsigned code) {
  Error e;
  Program *p = build(s, &e);
  if (e.code != code || !p != (code != 0)) {
    fprintf(stderr, "line %d: got E%03u want E%03u\n", line, e.code, code);
    exit(1);
  }
  release(p);
}
static void limits(void) {
  static char s[BYTES + 1];
  /* Fixed array elements per file, through each way of making them. */
  compiles(__LINE__, M "let a=array(4096) 0}", 0);
  compiles(__LINE__, M "let a=array(4097) 0}", 2);
  compiles(__LINE__, M "let a=array(99999999999999999999999) 0}", 2);
  compiles(__LINE__, M "let a=array(2048) let b=copy(a) 0}", 0);
  compiles(__LINE__, M "let a=array(2048) let b=copy(a) let c=[1] 0}", 2);
  compiles(__LINE__, M "let a=array(4095) let c=[1] 0}", 0);
  compiles(__LINE__, M "let a=array(4095) let c=[1,2] 0}", 2);
  compiles(__LINE__, "fn f()->u64{let a=array(4096) 0}" M "let b=[1] 0}", 2);
  compiles(__LINE__,
           M "let a=[1,2] let b=copy(a) let c=copy(b) let d=array(4090) 0}", 0);
  compiles(__LINE__,
           M "let a=[1,2] let b=copy(a) let c=copy(b) let d=array(4091) 0}", 2);
  compiles(__LINE__, M "let a=array(4094) let c=[1,2] 0}", 0);
  compiles(__LINE__, M "let a=array(4094) let c=[1,2,3] 0}", 2);
  /* Region blocks per file. */
  for (unsigned extra = 0; extra < 2; extra++) {
    strcpy(s, M);
    for (unsigned j = 0; j < REGIONS + extra; j++)
      strcat(s, "region{}");
    strcat(s, "0}");
    compiles(__LINE__, s, extra ? 2 : 0);
  }
  /* Regions nest with blocks. */
  for (unsigned extra = 0; extra < 2; extra++) {
    strcpy(s, M);
    for (unsigned j = 0; j < NEST + extra; j++)
      strcat(s, "region{");
    for (unsigned j = 0; j < NEST + extra; j++)
      strcat(s, "}");
    strcat(s, "0}");
    compiles(__LINE__, s, extra ? 2 : 0);
  }
  /* Zeroing and copying cost fuel by element. */
  Error e;
  uint64_t v;
  Program *p = build(M "let a=array(100) let b=copy(a) 0}", &e);
  REQUIRE(p && balanced(p, 204, 0, &v, &e, NULL));
  REQUIRE(!balanced(p, 203, 0, &v, &e, NULL) && e.code == 3);
  release(p);
  p = build(M "region{let a=alloc(1000)} 0}", &e);
  REQUIRE(p && !balanced(p, 1000, 0, &v, &e, NULL) && e.code == 3);
  release(p);
}
/* Fails each allocation in turn. Everything else must still be released. */
static void host_failure(void) {
  const char *s =
      "fn f(n:u64)->u64{region{let a=alloc(n) region{let b=alloc(n) "
      "if n>1{return a[0]}} let c=alloc(n)} 0}" M
      "region{let z=alloc(0) let k=alloc(4) let x=f(1) let y=f(2)} 0}";
  Error e;
  uint64_t v;
  unsigned made = 0;
  Program *p = build(s, &e);
  REQUIRE(p && balanced(p, FUEL, 0, &v, &e, &made) && made == 6);
  for (unsigned k = 1; k <= made; k++) {
    unsigned before = 0;
    REQUIRE(!balanced(p, FUEL, k, &v, &e, &before));
    REQUIRE(e.code == 406 && before == k - 1);
    REQUIRE(!memcmp(s + e.at.start, "alloc", 5));
  }
  release(p);
}

/* Hostile EryIR. */
static const char *const shape =
    "fn get(x:u64[],i:u64)->u64{x[i]}" M
    "let mut a=[1,2,3] let c=copy(a) a[0]=get(a[..],1) let mut t=0 "
    "region{let mut b=alloc(3) let mut i=0 while i<len(b){b[i]=a[i]+c[i] "
    "i=i+1} region{let d=alloc(1) t=t+d[0]} let s=b[1..3] t=t+get(s,0)} "
    "if t>0{region{let e=alloc(2) t=t+len(e)}} t}";
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
  exit(1);
}
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, good);                                                              \
    bad->field = (val);                                                        \
    if (validate(bad)) {                                                       \
      fprintf(stderr, "accepted mutation at line %d\n", __LINE__);             \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void malformed_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  REQUIRE(p);
  const IR *good = &p->ir;
  IR *bad = calloc(1, sizeof *bad);
  REQUIRE(bad && validate(good) && good->nr == 3);
  unsigned array = find(good, ARRAY, 0), copy = find(good, COPY, 0),
           b = find(good, ALLOC, 0), d = find(good, ALLOC, 1),
           get = find(good, INDEX, 2), set = find(good, SET, 4),
           slice = find(good, SLICE, 1), whole = find(good, SLICE, 0),
           len = find(good, LEN, 0), enter = find(good, REGION_ENTER, 0),
           inner = find(good, REGION_EXIT, 0),
           outer = find(good, REGION_EXIT, 1), param = good->f[0].first,
           number = find(good, CONSTANT, 0), call = find(good, CALL, 0);
  REQUIRE(good->ins[b].target == 1 && good->ins[d].target == 2);
  /* Forged and mistyped handles. */
  BAD(ins[len].arg[0], (uint16_t)number);
  BAD(ins[len].arg[0], 0); /* another function */
  BAD(ins[len].arg[0], OPS - 1);
  BAD(ins[get].arg[0], (uint16_t)set);
  BAD(ins[get].arg[1], (uint16_t)b);
  BAD(ins[get].type, VIEW);
  BAD(ins[get].n, 3);
  BAD(ins[set].arg[0], (uint16_t)whole); /* write through a view */
  BAD(ins[set].arg[0], (uint16_t)param);
  BAD(ins[set].arg[2], (uint16_t)b);
  BAD(ins[set].type, U64);
  BAD(ins[slice].arg[0], (uint16_t)slice);
  BAD(ins[slice].arg[1], (uint16_t)whole);
  BAD(ins[slice].type, OWN);
  BAD(ins[call].arg[0], (uint16_t)b); /* an owner is not a view */
  BAD(ins[call].arg[0], (uint16_t)number);
  BAD(ins[param].type, OWN);
  BAD(f[1].returns, VIEW);
  BAD(slots[good->f[1].slot], VIEW);
  BAD(slots[good->f[1].slot], OWN);
  /* Arrays. */
  BAD(ins[array].value, ARRAY_CELLS + 1);
  BAD(ins[array].value, ARRAY_CELLS); /* plus its copy */
  BAD(ins[array].value, UINT64_MAX);
  BAD(ins[array].type, VIEW);
  BAD(ins[copy].arg[0], (uint16_t)copy);
  BAD(ins[copy].arg[0], (uint16_t)b); /* later */
  BAD(ins[copy].arg[0], (uint16_t)number);
  /* Regions. */
  BAD(nr, 4);
  BAD(nr, 2);
  BAD(nr, REGIONS + 1);
  BAD(ins[enter].target, 0);
  BAD(ins[enter].target, 2);
  BAD(ins[b].target, 0);
  BAD(ins[b].target, 2); /* not the innermost region */
  BAD(ins[d].target, 1);
  BAD(ins[d].arg[0], (uint16_t)b);
  BAD(ins[inner].target, 1); /* out of order */
  BAD(ins[outer].target, 2);
  BAD(ins[inner].op, REGION_ENTER);
  BAD(ins[enter].op, REGION_EXIT);
  /* Use after release: keep the region balanced but move an access past it. */
  BAD(ins[find(good, ADD, 3)].arg[0], (uint16_t)d);
  /* A missing exit reaches a return, or disagrees with the other path. */
  ir_copy(bad, good);
  bad->ins[outer] = bad->ins[number];
  REQUIRE(!validate(bad));
  ir_copy(bad, good);
  bad->ins[find(good, REGION_EXIT, 2)] = bad->ins[number];
  REQUIRE(!validate(bad));
  ir_discard(bad);
  free(bad);
  release(p);
}
/* Liveness and view freshness need particular shapes, so these are built by
   patching an operand of a program that keeps both regions balanced. */
static void stale_ir(void) {
  Error e;
  Program *p = build(M "let mut n=0 region{let b=alloc(2) n=len(b)} "
                       "let a=[7] n+len(a)}",
                     &e);
  REQUIRE(p && validate(&p->ir));
  IR *r = &p->ir;
  unsigned first = find(r, LEN, 0), second = find(r, LEN, 1),
           b = find(r, ALLOC, 0);
  REQUIRE(second > first);
  r->ins[second].arg[0] = (uint16_t)b; /* after its region has gone */
  REQUIRE(!validate(r));
  release(p);
  p = build(M "let mut a=[1] let s=len(a[..]) a[0]=2 let t=len(a[..]) s+t}",
            &e);
  REQUIRE(p && validate(&p->ir));
  r = &p->ir;
  unsigned view = find(r, SLICE, 0);
  second = find(r, LEN, 3);
  REQUIRE(r->ins[r->ins[second].arg[0]].op == SLICE);
  r->ins[second].arg[0] = (uint16_t)view; /* made before the write */
  REQUIRE(!validate(r));
  release(p);
}
static uint64_t seed = 71;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static bool expected(unsigned code) {
  return code == 3 || (code >= 401 && code <= 405);
}
/* Whatever the validator accepts must run and emit without memory errors,
   which the sanitizer build observes. */
static void random_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  Program *q = calloc(1, sizeof *q);
  FILE *sink = tmpfile();
  REQUIRE(p && q && sink);
  unsigned accepted = 0;
  for (unsigned n = 0; n < 40000; n++) {
    ir_copy(&q->ir, &p->ir);
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(r->count + 4) : pick(70000);
      switch (pick(9)) {
      case 0:
        i->op = (unsigned char)pick(BORROW + 3);
        break;
      case 1:
        i->type = (unsigned char)pick(LOAN + 2);
        break;
      case 2:
        i->n = (unsigned char)pick(5);
        break;
      case 3:
        i->target = (uint16_t)pick(6);
        break;
      case 4:
      case 5:
        i->arg[pick(3)] = (uint16_t)x;
        break;
      case 6:
        b->to = (uint16_t)pick(r->nb + 1);
        break;
      case 7:
        b->value = (uint16_t)x;
        break;
      default: {
        /* Swapping instructions disturbs region order and dominance. */
        unsigned j = pick(r->count), k = pick(r->count);
        Inst t = r->ins[j];
        r->ins[j] = r->ins[k];
        r->ins[k] = t;
      }
      }
    }
    if (validate(r)) {
      uint64_t v;
      accepted++;
      if (!balanced(q, 5000, 0, &v, &e, NULL))
        REQUIRE(expected(e.code) || lacks_arguments(q, &e));
      rewind(sink);
      REQUIRE(emit_c(q, sink));
    }
  }
  REQUIRE(accepted > 100 && accepted < 40000);
  REQUIRE(!fclose(sink));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
static void random_source(void) {
  static const char *const pieces[] = {
      " ",    "[",     "]",   "..",     "region", "alloc", "array", "len",
      "copy", "let",   "mut", "a",      "b",      "s",     "c",     "(",
      ")",    "{",     "}",   "=",      ",",      "0",     "1",     "5000",
      "if",   "while", "<",   "return", "u64",    "u64[]", ".",     "+"};
  unsigned accepted = 0;
  for (unsigned n = 0; n < 40000; n++) {
    char s[1024];
    strcpy(s, shape);
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      size_t length = strlen(s), from = pick((unsigned)length + 1),
             gone = pick(6), rest = from + gone < length ? from + gone : length;
      const char *add = pieces[pick(sizeof pieces / sizeof *pieces)];
      size_t added = strlen(add);
      REQUIRE(length + added < sizeof s);
      memmove(s + from + added, s + rest, length - rest + 1);
      memcpy(s + from, add, added);
    }
    Error e;
    Program *p = build(s, &e);
    if (p) {
      uint64_t v;
      accepted++;
      if (!balanced(p, 5000, 0, &v, &e, NULL))
        REQUIRE(expected(e.code));
      release(p);
    } else
      /* E301 would mean the frontend produced EryIR the validator refuses. */
      REQUIRE(e.code && e.code != 301 && e.at.start <= e.at.end &&
              e.at.end <= strlen(s));
  }
  REQUIRE(accepted > 100);
}
int main(void) {
  semantics();
  traps();
  budget();
  diagnostics();
  limits();
  host_failure();
  malformed_ir();
  stale_ir();
  random_ir();
  random_source();
  return 0;
}
