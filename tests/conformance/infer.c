/* Inference and ownership: decided types and access modes, diagnostics with
   exact spans, exclusive loans, limits, hostile EryIR and bounded fuzzing.

   infer_test [ANNOTATED_SOURCE...] */
#include "../differential/erase.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdlib.h>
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
static bool balanced(const Program *p, uint64_t fuel, uint64_t *v, Error *e) {
  Run run = {.fuel = fuel};
  bool ok = evaluate_run(p, &run, v, e);
  REQUIRE(run.allocations == run.releases);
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
    if (balanced(p, FUEL, &v, &e))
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
  if (!p || !balanced(p, FUEL, &got, &e) || got != want) {
    fprintf(stderr, "line %d: E%03u %u %u value %" PRIu64 "\n%s\n", line,
            e.code, e.at.start, e.at.end, got, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
#define M "fn main(){"
/* A signature in one line: a letter for each parameter, then the result. Lower
   case is written in the source, upper case inferred. u and b are scalars, s a
   shared and x an exclusive slice. */
static void shape_of(int line, const char *s, const char *const *want,
                     unsigned n) {
  Error e;
  Program *p = build(s, &e);
  if (!p) {
    fprintf(stderr, "line %d: E%03u %u %u\n%s\n", line, e.code, e.at.start,
            e.at.end, s);
    exit(1);
  }
  REQUIRE(functions(p) == n + 1);
  for (unsigned k = 0; k < n; k++) {
    Signature f = signature(p, k);
    char got[ARGS + 2] = {0};
    for (unsigned x = 0; x <= f.arity; x++) {
      const Parameter *a = &f.parameters[x];
      bool result = x == f.arity;
      const char *type = result ? f.returns : a->type;
      char c = type[0];
      if (!strcmp(type, "u64[]"))
        c = a->access == ACCESS_EXCLUSIVE ? 'x' : 's';
      else
        REQUIRE(result || a->access == ACCESS_COPY);
      if (result ? f.returns_inferred : a->inferred)
        c = (char)(c - 'a' + 'A');
      got[x] = c;
    }
    if (strcmp(got, want[k])) {
      fprintf(stderr, "line %d: function %u is %s, want %s\n%s\n", line, k, got,
              want[k], s);
      exit(1);
    }
  }
  release(p);
}
#define SHAPE(s, ...)                                                          \
  shape_of(__LINE__, s, (const char *const[]){__VA_ARGS__},                    \
           sizeof((const char *const[]){__VA_ARGS__}) / sizeof(char *))

static void inference(void) {
  VALUE("fn add(a, b) {\n    a + b\n}\nfn main() {\n    add(10, 20)\n}\n", 30);
  /* From the body. */
  SHAPE("fn f(a,b){a+b}" M "f(1,2)}", "UUU");
  SHAPE("fn f(a){!a}" M "if f(true){return 1} 0}", "BB");
  SHAPE("fn f(a){a<1}" M "if f(3){return 1} 0}", "UB");
  SHAPE("fn f(a){if a{return 1} 0}" M "f(true)}", "BU");
  SHAPE("fn f(a){while a{return 1} 0}" M "f(true)}", "BU");
  SHAPE("fn f(a,b){a&&b}" M "if f(true,false){return 1} 0}", "BBB");
  SHAPE("fn f(a){let x:bool=a x}" M "if f(true){return 1} 0}", "BB");
  SHAPE("fn f(a){let mut x:u64 x=a x}" M "f(1)}", "UU");
  SHAPE("fn f(a){let x=[a] x[0]}" M "f(1)}", "UU");
  SHAPE("fn f(a){region{let b=alloc(a) return len(b)}}" M "f(1)}", "UU");
  SHAPE("fn f(a){a[0]}" M "let x=[1] f(x[..])}", "SU");
  SHAPE("fn f(a){len(a)}" M "let x=[1] f(x[..])}", "SU");
  SHAPE("fn f(a,i){let s=a[i..] s[0]}" M "let x=[1] f(x[..],0)}", "SUU");
  /* From callers only, through any number of steps. */
  SHAPE("fn id(x){x}" M "id(5)}", "UU");
  SHAPE("fn id(x){x}" M "if id(true){return 1} 0}", "BB");
  SHAPE("fn a(x){x} fn b(y){a(y)} fn c(z){b(z)}" M "c(7)}", "UU", "UU", "UU");
  SHAPE("fn a(x){x} fn b(y){a(y)} fn c(z){b(z)}" M "if c(true){return 1} 0}",
        "BB", "BB", "BB");
  SHAPE("fn a(x){0} fn b(y){a(y)}" M "let v=[1] b(v[..])}", "SU", "SU");
  SHAPE("fn a(x){0} fn b(y){let t=y a(t)}" M "let v=[1] b(v[..])}", "SU", "SU");
  SHAPE("fn f(x,y){let mut r=x if true{r=y} r}" M "f(1,2)}", "UUU");
  SHAPE("fn f(x,y){let mut r=x if false{r=y} r}" M
        "if f(true,false){return 1} 0}",
        "BBB");
  /* Evidence after use. */
  SHAPE("fn f(x){let y=x let mut z=y z=3 y}" M "f(1)}", "UU");
  /* Written and inferred positions mix. */
  SHAPE("fn f(a:u64,b)->bool{a==b}" M "if f(1,1){return 1} 0}", "uUb");
  SHAPE("fn f(a:u64[],b:mut u64[])->u64{b[0]=a[0] 0}" M
        "let x=[1] let mut y=[2] f(x[..],y[..])}",
        "sxu");
  /* Eight parameters, the limit. */
  SHAPE("fn f(a,b,c,d,e,g,h,i){a+b+c+d+e+g+h+i}" M "f(1,2,3,4,5,6,7,8)}",
        "UUUUUUUUU");
  /* Exact width: an inferred parameter still holds all of u64 and still
     traps. */
  VALUE("fn f(x){x}" M "f(18446744073709551615)}", UINT64_MAX);
  AT(401, "fn f(x,y){x", "+", "y}" M "f(18446744073709551615,1)}");
  AT(401, "fn f(x,y){x", "-", "y}" M "f(1,2)}");
}
static void conflicts(void) {
  /* One signature per function: the use that disagrees is the one refused. */
  AT(208, "fn id(x){x}" M "if id(true){return id(", "1", ")} 0}");
  AT(208, "fn id(x){x}" M "let a=id(1) if ", "id", "(a){} 0}");
  AT(208, "fn f(x){let y=x+1 ", "!", "x}" M "0}");
  AT(208, "fn f(x){if x{} x", "+", "1}" M "0}");
  AT(208, "fn f(x,y){let mut r=x r=y r&&true}" M "if f(true,", "1", "){} 0}");
  AT(208, "fn f(x){if true{return 1} ", "true", "}" M "0}");
  AT(208, "fn f(x){let y:bool=x ", "x", "[0]}" M "0}");
  AT(208, "fn f(x){let n=len(x) x", "+", "n}" M "0}");
  AT(208, "fn a(x){x} fn b(y){a(y)}" M "if b(true){} a(", "3", ")}");
  /* Storage is not a value, whoever asks. */
  AT(208, "fn f(x){let n=len(x) ", "x", "}" M "0}");
  AT(208, "fn id(x){x}" M "let v=[1] id(", "v", "[..])}");
  AT(208, "fn f(x){let mut y=x 0}" M "let v=[1] f(", "v", "[..])}");
  AT(214, "fn f(x){let n=len(x) let mut ", "y", "=x 0}" M "0}");
  AT(208, "fn f(x){x[0]}" M "f(", "1", ")}");
  AT(208, M, "true", "}");
  AT(206, "fn f(x){x}" M, "f", "(1,2)}");
  AT(206, "fn ", "main", "(x){x}");
  AT(205, "fn f(x){", "f", "(x)}" M "0}");
  AT(205, M, "g", "(1)} fn g(x){x}");
}
static void unresolved(void) {
  AT(219, "fn f(", "x", "){0}" M "0}");
  AT(219, "fn f(a,", "x", "){a+1}" M "0}");
  AT(219, "fn id(", "x", "){x}" M "0}");
  AT(219, "fn a(", "x", "){x} fn b(y){a(y)}" M "0}");
  AT(219, "fn f(", "x", ",y){let mut r=x r=y r}" M "0}");
  /* Every parameter comes before its function's result, in source order. */
  AT(219, "fn f(x:u64,", "y", "){y} fn g(z){z}" M "0}");
  /* A result alone cannot stay open: something was returned. */
  VALUE("fn f(){1} fn g(){f()}" M "0}", 0);
  /* Missing main is reported first. */
  AT(201, "fn ", "f", "(x){x}");
}
static void syntax(void) {
  AT(102, "fn f(x ", "u64", "){0}" M "0}");
  AT(102, "fn f(x:mut u64", ",", "y){0}" M "0}");
  AT(102, "fn f(x:mut u64", ")", "{0}" M "0}");
  AT(202, "fn f(x:mut ", "bool", "){0}" M "0}");
  AT(103, "fn f(x:mut ", "[", "]){0}" M "0}");
  AT(103, "fn f(", "mut", " x){0}" M "0}");
  AT(103, "fn f(x,", ")", "{0}" M "0}");
  AT(103, "fn f(x:", ")", "{0}" M "0}");
  AT(207, "fn f(x,", "x", "){0}" M "0}");
  AT(202, "fn f()->", "mut_", "{0}" M "0}");
  AT(103, "fn f()->", "mut", " u64[]{0}" M "0}");
  AT(102, "fn main() ", "1", "");
  AT(103, "fn main()->", "{", "1}");
  AT(102, M "let mut x ", "x", "}");
  AT(206, "fn f(a,b,c,d,e,g,h,i,", "j", "){0}" M "0}");
}
static void ownership(void) {
  /* Access is part of what is inferred, and spreads through calls. */
  SHAPE("fn f(a){a[0]=1 0}" M "let mut x=[0] f(x[..])}", "XU");
  SHAPE("fn f(a){a[0]=1 0} fn g(b){f(b)} fn h(c){g(c[1..])}" M
        "let mut x=[0,0] h(x[..])}",
        "XU", "XU", "XU");
  SHAPE("fn f(a,b){a[0]=b[0] 0}" M "let mut x=[0] let y=[1] f(x[..],y[..])}",
        "XSU");
  SHAPE("fn r(a){a[0]} fn f(a){a[0]=1 r(a)+r(a[..])}" M
        "let mut x=[0] f(x[..])}",
        "SU", "XU");
  SHAPE("fn f(a:mut u64[])->u64{a[0]}" M "let mut x=[0] f(x[..])}", "xu");
  /* The caller sees what the callee wrote, in the part it lent. */
  VALUE("fn f(a){a[0]=7 1}" M
        "let mut x=[1,2,3] let n=f(x[1..]) x[0]*100+x[1]*10+x[2]}",
        173);
  VALUE("fn f(a){a[0]=7 len(a)}" M
        "region{let mut b=alloc(4) let n=f(b[2..]) return b[2]*10+n}}",
        72);
  VALUE("fn f(a){a[0]=a[0]+1 a[0]}" M "let mut x=[1] f(x[..])*10+f(x[..])}",
        23);
  VALUE("fn f(a){a[0]=a[0]+1 0} fn g(b){let n=f(b) let m=f(b[..]) b[0]}" M
        "let mut x=[1] g(x[..])}",
        3);
  /* Reads of the storage while a later argument is evaluated are in order. */
  VALUE("fn f(a,n){a[0]=n n}" M "let mut x=[4] f(x[..],x[0]+1)+x[0]}", 10);
  VALUE("fn s(a){a[0]} fn f(a,n){a[0]=n n}" M
        "let mut x=[4] f(x[..],s(x[..])+1)}",
        5);
  VALUE("fn f(a){a[0]=a[0]+1 0}" M "let mut x=[4,0] x[f(x[..])]=9 x[0]}", 9);
  VALUE("fn f(a){a[0]=a[0]+1 0}" M "let mut x=[4,0] x[1]=f(x[..]) x[0]}", 5);
  /* Loans across short circuit and loops. */
  VALUE("fn f(a,c){if c{a[0]=a[0]+1} true}" M
        "let mut x=[0] let mut i=0 while i<3&&(i>1||f(x[..],true))&&"
        "f(x[..],i>0||i==0){i=i+1} x[0]}",
        5);
  /* Loans end with the call, so slices and stores may follow. */
  VALUE("fn f(a){a[0]=5 0}" M "let mut x=[1] let n=f(x[..]) let s=x[..] s[0]}",
        5);
  VALUE("fn f(a){a[0]=5 0}" M
        "let mut x=[1] if true{let s=x[..] if s[0]!=1{return 0}} "
        "let n=f(x[..]) x[0]}",
        5);
  /* Distinct storage may be lent together. */
  VALUE("fn f(a,b){let t=a[0] a[0]=b[0] b[0]=t 0}" M
        "let mut x=[1] let mut y=[2] let n=f(x[..],y[..]) x[0]*10+y[0]}",
        21);
  /* Traps keep their order and span. */
  AT(404, "fn f(a){a[0]=1 0}" M "let mut x=[1] f(x[0", "..", "2])}");
  AT(404, "fn f(a){a[0]=1 0}" M "let mut x=[1] f(x[2", "..", "])}");
  AT(403, "fn f(a){a", "[", "1]=1 0}" M "let mut x=[1] f(x[..])}");
  AT(403, "fn f(a){a", "[", "0]=1 0}" M "let mut x=[1] f(x[1..])}");
  AT(402, "fn f(a,n){a[0]=n 0}" M "let mut x=[1] f(x[..],1", "/", "0)}");
}
#define W "fn w(a){a[0]=1 0} "
#define W2 "fn w(a,b){a[0]=b[0] 0} "
#define R "fn r(a){a[0]} "
static void rejected(void) {
  /* E218: something else can reach the storage during the call. */
  AT(218, W2 M "let mut x=[1] w(", "x", "[..],x[..])}");
  AT(218, W2 M "let mut x=[1,2] w(", "x", "[..1],x[1..])}"); /* disjoint */
  AT(218, "fn w(b,a){a[0]=b[0] 0}" M "let mut x=[1] w(x[..],", "x", "[..])}");
  AT(218, "fn w(a,b){a[0]=1 b[0]=1 0}" M "let mut x=[1] w(", "x",
     "[..],x[..])}");
  AT(218, W M "let mut x=[1] let s=x[..] let n=w(", "x", "[..]) s[0]}");
  AT(218, W M "let mut x=[1] let s=x[..] w(", "x", "[..])}"); /* lexical */
  AT(218, W M "let mut x=[1] let s=x[..] let t=s[..] if true{let n=w(", "x",
     "[..])} 0}");
  AT(218, W "fn f(a){let s=a w(", "a", ")}" M "let mut x=[1] f(x[..])}");
  AT(218, W "fn f(a){let s=a[..] w(", "a", "[..])}" M "0}");
  AT(218, W2 "fn f(a){w(", "a", ",a)}" M "0}");
  /* A shared slice held by an enclosing call that has yet to start. */
  AT(218, W "fn g(a,n){a[0]+n}" M "let mut x=[1] g(x[..],w(", "x", "[..]))}");
  AT(218, W "fn g(a,n){a[0]=n 0}" M "let mut x=[1] g(x[..],w(", "x", "[..]))}");
  AT(218,
     W "fn g(a,n){a[0]+n} fn h(n,m){n+m}" M "let mut x=[1] g(x[..],h(1,h(2,w(",
     "x", "[..]))))}");
  /* A finished inner call holds nothing. */
  VALUE(R W "fn g(n,a){a[0]+n}" M "let mut x=[7] g(w(x[..]),x[..])}", 1);
  VALUE(R W "fn h(n,m){n+m}" M
            "let mut x=[7] h(r(x[..]),h(w(x[..]),r(x[..])))}",
        8);
  /* E220: the storage cannot be written by the caller either. */
  AT(220, W M "let x=[1] w(", "x", "[..])}");
  AT(220, W M "let mut x=[1] let s=x[..] w(", "s", ")}");
  AT(220, W M "let mut x=[1] let s=x[..] w(", "s", "[..])}");
  AT(220, W "fn f(a:u64[]){w(", "a", ")}" M "0}");
  AT(220, W "fn f(a:u64[]){w(", "a", "[..])}" M "0}");
  AT(220, W "fn f(a){let s=a w(", "s", ")}" M "0}");
  AT(220, W M "region{let b=alloc(1) return w(", "b", "[..])}}");
  /* Stores keep their own rules through a parameter. */
  AT(215, "fn f(a:u64[]){", "a", "[0]=1 0}" M "0}");
  AT(215, "fn f(a){let s=a ", "s", "[0]=1 0}" M "0}");
  AT(216, "fn f(a){let s=a ", "a", "[0]=1 0}" M "0}");
  AT(216, "fn f(a:mut u64[]){let s=a[1..] ", "a", "[0]=1 0}" M "0}");
  AT(209, "fn f(a){", "a", "=1 0}" M "f(1)}");
  AT(208, "fn f(a){let n=a+1 ", "a", "[0]=1 0}" M "0}");
  AT(102, "fn f(a){a[0..1]", "=", "1 0}" M "0}");
  /* Loans cannot be named, stored or returned, and owners do not move. */
  AT(213, W M "let mut x=[1] w(", "x", ")}");
  AT(208, "fn f(a){a[0]=1 ", "a", "}" M "0}");
  AT(208, "fn f(a){a[0]=1 ", "a", "[..]}" M "0}");
  AT(208, "fn f(a){a[0]=1 let mut n=0 n=", "a", " n}" M "0}");
  AT(214, "fn f(a){a[0]=1 let mut ", "n", "=a 0}" M "0}");
  AT(208, "fn f(a){a[0]=1 let c=copy(", "a", ") 0}" M "0}");
  AT(204, W M "region{let mut b=alloc(1)} w(", "b", "[..])}");
}
/* Holds as many finished arguments as nesting allows. */
static void limits(void) {
  static char s[BYTES + 1];
  size_t n = 0;
#define SAY(...) n += (size_t)snprintf(s + n, sizeof s - n, __VA_ARGS__)
  SAY("fn f(a,b,c,d,e,g,h,i){a[0]+b[0]+c[0]+d[0]+e[0]+g[0]+h[0]+i}" M
      "let x=[1] ");
  for (unsigned d = 0; d < NEST; d++)
    SAY("f(x[..],x[..],x[..],x[..],x[..],x[..],x[..],");
  SAY("0");
  for (unsigned d = 0; d < NEST; d++)
    SAY(")");
  SAY("}");
  VALUE(s, 7 * NEST);
  /* Every function open, resolved only by the last call: the chain is as deep
     as the unit allows and still takes one pass. */
  n = 0;
  SAY("fn f0(a,b,c,d,e,g,h,i){a}");
  for (unsigned k = 1; k < FUNCS - 1; k++)
    SAY("fn f%u(a,b,c,d,e,g,h,i){f%u(b,c,d,e,g,h,i,a)}", k, k - 1);
  size_t head = n;
  SAY(M "f%u(1,2,3,4,5,6,7,8)}", FUNCS - 2);
  VALUE(s, (FUNCS - 2) % 8 + 1);
  n = head;
  SAY(M "f%u(1,2,3,4,5,6,true,8)}", FUNCS - 2);
  Error e;
  REQUIRE(!build(s, &e) && e.code == 208);
  n = head;
  SAY(M "0}");
  REQUIRE(!build(s, &e) && e.code == 219 && e.at.start == 6);
#undef SAY
}
static void same_as_annotated(const char *source, FILE *x, FILE *y) {
  static char s[BYTES + 1], bare[BYTES + 1];
  size_t n;
  FILE *f = fopen(source, "rb");
  REQUIRE(f && (n = fread(s, 1, BYTES, f)) && !ferror(f) && !fclose(f));
  s[n] = 0;
  memcpy(bare, s, n + 1);
  erase(bare);
  REQUIRE(!strstr(bare, "->"));
  Error e;
  Program *p = build(s, &e), *q = build(bare, &e);
  if (!p || !q || !same_c(p, q, x, y)) {
    fprintf(stderr, "%s: inference differs, E%03u %u\n", source, e.code,
            e.at.start);
    exit(1);
  }
  release(p);
  release(q);
}

/* Hostile EryIR. */
static const char *const shape =
    "fn read(a,i){a[i]} "
    "fn put(a,b,n){a[0]=b[0]+n read(a,0)} "
    "fn both(a,b){let n=put(a,b[..],1) let m=put(b[..],a,2) n*10+m} " M
    "let mut x=[1,2] let mut t=0 let mut i=0 let y=[3] "
    "while i<2{region{let mut b=alloc(2) t=t+put(b[i..],x[..],i) "
    "t=t+both(x[..],b[..])%7+put(b[..],y[..],t)} i=i+1} "
    "let s=x[..] t+read(s,0)}";
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
  exit(1);
}
#define BAD(field, val)                                                        \
  do {                                                                         \
    *bad = *good;                                                              \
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
  IR *bad = malloc(sizeof *bad);
  REQUIRE(bad && validate(good));
  unsigned a = good->f[2].first, b = a + 1, shared = good->f[1].first + 1,
           lent = find(good, BORROW, 0), set = find(good, SET, 0),
           inner = find(good, CALL, 1), next = find(good, CALL, 2),
           first = find(good, CALL, 3), number = find(good, CONSTANT, 0),
           owner = find(good, ALLOC, 0), x = find(good, ARRAY, 0),
           borrow = find(good, BORROW, 1);
  REQUIRE(good->ins[a].type == LOAN && good->ins[b].type == LOAN &&
          good->ins[shared].type == VIEW && good->ins[lent].arg[0] == b);
  /* Access is not up to the caller, nor a shared parameter to the callee. */
  BAD(ins[good->f[1].first].type, VIEW); /* it writes */
  BAD(ins[shared].type, LOAN);           /* it is given a view */
  BAD(ins[good->f[0].first].type, LOAN); /* read(s,0) lends nothing */
  BAD(ins[a].type, VIEW);
  BAD(ins[a].type, OWN);
  BAD(ins[set].arg[0], (uint16_t)shared);
  /* A loan is made only from storage the function may write. */
  BAD(ins[borrow].type, VIEW);
  BAD(ins[borrow].type, OWN);
  BAD(ins[borrow].op, SLICE);
  BAD(ins[borrow].n, 2);
  BAD(ins[borrow].arg[0], (uint16_t)borrow);
  BAD(ins[borrow].arg[0], (uint16_t)find(good, SLICE, 1));
  BAD(ins[borrow].arg[0], (uint16_t)number);
  BAD(ins[borrow].arg[1], (uint16_t)owner);
  BAD(ins[borrow].arg[2], OPS);
  /* Escapes: a loan is an argument and nothing else. */
  BAD(f[2].returns, LOAN);
  BAD(slots[good->f[3].slot], LOAN);
  BAD(ins[find(good, LEN, 1)].arg[0], (uint16_t)lent);
  BAD(ins[find(good, SLICE, 1)].arg[0], (uint16_t)borrow);
  BAD(blocks[good->f[2].block_end - 1].value, (uint16_t)a);
  /* Aliasing: no other argument from the same storage, in either order. */
  BAD(ins[inner].arg[1], good->ins[inner].arg[0]);
  BAD(ins[next].arg[1], (uint16_t)b);
  BAD(ins[next].arg[0], good->ins[inner].arg[0]);
  BAD(ins[first].arg[1], good->ins[first].arg[0]);
  /* Initialization: a loan of storage that does not exist yet. */
  BAD(ins[borrow].arg[0], (uint16_t)(find(good, ARRAY, 1) + 200));
  /* Metadata about positions that do not exist. */
  BAD(f[0].inferred, 1 << 2);
  BAD(f[0].inferred, 1 << (ARGS + 1));
  BAD(f[3].inferred, 1);
  REQUIRE(good->ins[x].op == ARRAY);
  free(bad);
  release(p);
}
/* A window made before a call that writes its storage is stale after it. */
static void stale_ir(void) {
  Error e;
  Program *p = build("fn w(a){a[0]=1 0} fn r(a){a[0]}" M
                     "let mut x=[1] let n=r(x[..]) let m=w(x[..]) r(x[..])}",
                     &e);
  REQUIRE(p && validate(&p->ir));
  IR *r = &p->ir;
  unsigned before = find(r, SLICE, 0), last = find(r, CALL, 2);
  r->ins[last].arg[0] = (uint16_t)before;
  REQUIRE(!validate(r));
  release(p);
  /* A loan ends with its call and cannot serve a second one, nor can one made
     earlier outlive a store by the owner. */
  p = build("fn w(a){a[0]=1 0}" M
            "let mut x=[1] let n=w(x[..]) x[0]=2 let m=w(x[..]) n+m}",
            &e);
  REQUIRE(p && validate(&p->ir));
  r = &p->ir;
  r->ins[find(r, CALL, 1)].arg[0] = (uint16_t)find(r, BORROW, 0);
  REQUIRE(!validate(r));
  r->ins[find(r, CALL, 0)] = r->ins[find(r, CONSTANT, 0)]; /* only the store */
  REQUIRE(!validate(r));
  release(p);
  p = build("fn w(a){a[0]=1 0}" M
            "let mut x=[1] let n=w(x[..]) let m=w(x[..]) n+m}",
            &e);
  REQUIRE(p && validate(&p->ir));
  r = &p->ir;
  r->ins[find(r, CALL, 1)].arg[0] = (uint16_t)find(r, BORROW, 0);
  REQUIRE(!validate(r)); /* only the call */
  release(p);
  /* Until its call, a loan is not a way to read, write or slice. */
  p = build("fn w(a,n){a[0]=n 0} fn r(a){a[0]}" M
            "let mut x=[1] let y=[2] w(x[..],r(y[..])+y[0])}",
            &e);
  REQUIRE(p && validate(&p->ir));
  r = &p->ir;
  unsigned loan = find(r, BORROW, 0), read = find(r, INDEX, 1),
           part = find(r, SLICE, 0);
  REQUIRE(loan < part && part < read);
  uint16_t was = r->ins[read].arg[0];
  r->ins[read].arg[0] = (uint16_t)loan;
  REQUIRE(!validate(r));
  r->ins[read].arg[0] = was;
  was = r->ins[part].arg[0];
  r->ins[part].arg[0] = (uint16_t)loan;
  REQUIRE(!validate(r));
  r->ins[part].arg[0] = was;
  REQUIRE(validate(r));
  r->ins[part].op = BORROW; /* a fresh loan where a shared slice is due */
  r->ins[part].type = LOAN;
  REQUIRE(!validate(r));
  release(p);
  /* A loan of a buffer whose region has gone. */
  p = build("fn w(a){a[0]=1 0}" M "let mut n=0 region{let mut b=alloc(1) "
            "n=w(b[..])} let mut x=[1] n+w(x[..])}",
            &e);
  REQUIRE(p && validate(&p->ir));
  r = &p->ir;
  r->ins[find(r, BORROW, 1)].arg[0] = (uint16_t)find(r, ALLOC, 0);
  REQUIRE(!validate(r));
  release(p);
}
static uint64_t seed = 97;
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
  Program *q = malloc(sizeof *q);
  FILE *sink = tmpfile();
  REQUIRE(p && q && sink);
  unsigned accepted = 0;
  for (unsigned n = 0; n < 40000; n++) {
    *q = *p;
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(r->count + 4) : pick(70000);
      switch (pick(10)) {
      case 0:
        i->op = (unsigned char)(pick(2)   ? pick(BORROW + 3)
                                : pick(2) ? BORROW
                                          : SLICE);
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
      case 6:
        i->arg[pick(3)] = (uint16_t)x;
        break;
      case 7:
        b->to = (uint16_t)pick(r->nb + 1);
        break;
      case 8:
        b->value = (uint16_t)x;
        break;
      default: {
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
      if (!balanced(q, 5000, &v, &e))
        REQUIRE(expected(e.code));
      rewind(sink);
      REQUIRE(emit_c(q, sink));
    }
  }
  REQUIRE(accepted > 100 && accepted < 40000);
  REQUIRE(!fclose(sink));
  free(q);
  release(p);
}
static void random_source(void) {
  static const char *const pieces[] = {" ",
                                       "[",
                                       "]",
                                       "..",
                                       "a",
                                       "b",
                                       "x",
                                       "y",
                                       "s",
                                       "t",
                                       "n",
                                       "(",
                                       ")",
                                       "{",
                                       "}",
                                       "=",
                                       ",",
                                       "0",
                                       "1",
                                       "a[..]",
                                       "x[..]",
                                       "b[..]",
                                       "put(a,b[..],1)",
                                       "read(a,0)",
                                       "both(a,b)",
                                       "let ",
                                       "mut ",
                                       "len(a)",
                                       "a[0]=1 ",
                                       "x[0]=1 ",
                                       ":u64",
                                       ":bool",
                                       ":u64[]",
                                       ":mut u64[]",
                                       "->u64",
                                       "->bool",
                                       "true",
                                       "!",
                                       "+",
                                       "<",
                                       "&&",
                                       "g(1)",
                                       "g(true)",
                                       "fn f(a,b){a[0]=b[0] 0} "};
  unsigned accepted = 0, unresolved_ = 0, overlaps = 0;
  for (unsigned n = 0; n < 60000; n++) {
    char s[1024];
    /* An open function that some edits happen to decide. */
    snprintf(s, sizeof s, "%s%s", n % 4 ? "" : "fn g(z){z} ", shape);
    for (unsigned edits = 1 + pick(2); edits; edits--) {
      size_t length = strlen(s), from = pick((unsigned)length + 1),
             gone = pick(2) ? 0 : pick(6),
             rest = from + gone < length ? from + gone : length;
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
      if (!balanced(p, 5000, &v, &e))
        REQUIRE(expected(e.code));
      release(p);
    } else {
      /* E301 would mean the frontend produced EryIR the validator refuses. */
      if (!e.code || e.code == 301 || e.at.start > e.at.end ||
          e.at.end > strlen(s)) {
        fprintf(stderr, "E%03u %u %u\n%s\n", e.code, e.at.start, e.at.end, s);
        exit(1);
      }
      unresolved_ += e.code == 219;
      overlaps += e.code == 218;
    }
  }
  REQUIRE(accepted > 100 && unresolved_ && overlaps);
}
int main(int argc, char **argv) {
  inference();
  conflicts();
  unresolved();
  syntax();
  ownership();
  rejected();
  limits();
  FILE *x = tmpfile(), *y = tmpfile();
  REQUIRE(x && y);
  for (int a = 1; a < argc; a++)
    same_as_annotated(argv[a], x, y);
  REQUIRE(!fclose(x) && !fclose(y));
  malformed_ir();
  stale_ir();
  random_ir();
  random_source();
  return 0;
}
