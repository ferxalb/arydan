/* Modules and generic functions. Expected values are worked out by hand and
   expected diagnostics come from the language documents. With `--emit PATH` it
   only writes the C of the shared program, which modules.cmake compiles and
   runs. */
#include "../ir_tables.h"
#include <stdio.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
typedef struct {
  const char *name, *text;
} File;
static Program *build(const File *f, unsigned n, Error *e) {
  static Source s[MODULES + 1];
  REQUIRE(n <= MODULES + 1);
  for (unsigned k = 0; k < n; k++)
    s[k] = (Source){f[k].name, (const unsigned char *)f[k].text,
                    strlen(f[k].text)};
  return compile_modules(s, n, e);
}
static void runs(int line, const File *f, unsigned n, uint64_t want) {
  Error e;
  uint64_t got = 0;
  Program *p = build(f, n, &e);
  if (!p || !validate(&p->ir) || !evaluate(p, &got, &e) || got != want) {
    fprintf(stderr, "line %d: E%03u %s in %u at %u, value %llu, want %llu\n",
            line, e.code, e.message ? e.message : "", e.source, e.at.start,
            (unsigned long long)got, (unsigned long long)want);
    exit(1);
  }
  release(p);
}
/* `at` is the text that the diagnostic starts at, in the source it names. */
static void refused(int line, const File *f, unsigned n, unsigned code,
                    unsigned source, const char *at) {
  Error e;
  Program *p = build(f, n, &e);
  const char *where = at ? strstr(f[source].text, at) : NULL;
  if (p || e.code != code || e.source != source ||
      (where && e.at.start != (unsigned)(where - f[source].text))) {
    fprintf(stderr, "line %d: got E%03u in %u at %u, want E%03u in %u\n", line,
            e.code, e.source, e.at.start, code, source);
    exit(1);
  }
}
#define RUNS(want, ...)                                                        \
  do {                                                                         \
    File f_[] = {__VA_ARGS__};                                                 \
    runs(__LINE__, f_, sizeof f_ / sizeof *f_, want);                          \
  } while (0)
#define REFUSED(code, source, at, ...)                                         \
  do {                                                                         \
    File f_[] = {__VA_ARGS__};                                                 \
    refused(__LINE__, f_, sizeof f_ / sizeof *f_, code, source, at);           \
  } while (0)
#define ROOT(text) {NULL, text}

/* 12 + 5 + 42 + 10 + (6 + 3) + 1 + 7 + 4 */
static const File shared[] = {
    {NULL, "import shapes import util "
           "generic fn sum(xs){let mut s=0 let mut i=0 while i<len(xs){"
           "s=s+cast(u64,xs[i]) i=i+1} s} "
           "fn main()->u64{let p=shapes::P{x:3,y:4} let a=shapes::area(p) "
           "let b=shapes::add(2u8,3u8) let c=shapes::add(40,2) "
           "let d=util::twice(5) let xs=[1u16,2u16,3u16] let ys=[1u32,2u32] "
           "let e=sum(xs[..])+sum(ys[..]) "
           "let q=shapes::pick(p,shapes::P{x:1,y:1},false) "
           "let m=util::make(3) let h=util::fill(move(m)) let k=shapes::Kind::Two "
           "a+cast(u64,b)+c+d+e+q.x+h[0]+cast(u64,cast(u8,k))*2}"},
    {"shapes", "pub struct P{x:u64,y:u64} pub enum Kind:u8{One=1,Two=2} "
               "pub fn area(p:P)->u64{p.x*p.y} pub generic fn add(a,b){a+b} "
               "pub generic fn pick(a,b,on){if on{return a} b}"},
    {"util", "import shapes "
             "pub fn twice(n:u64)->u64{shapes::add(n,n)} "
             "pub fn make(n:u64)->own u64[]{let b=own(n) move(b)} "
             "pub fn fill(b:own u64[])->own u64[]{b[0]=7 move(b)}"},
};
enum { SHARED_VALUE = 12 + 5 + 42 + 10 + 9 + 1 + 7 + 4 };

static void language(void) {
  runs(__LINE__, shared, 3, SHARED_VALUE);
  /* The order of the other sources carries no meaning. */
  File swapped[] = {shared[0], shared[2], shared[1]};
  runs(__LINE__, swapped, 3, SHARED_VALUE);
  /* Ordinary names stay ordinary: none of these words is reserved. */
  RUNS(6, ROOT("fn main()->u64{let import=1 let pub=2 let generic=3 "
               "import+pub+generic}"));
  /* An owner moves into another module and back, and is released once. */
  RUNS(9, ROOT("import m fn main()->u64{let mut a=own(2) a[0]=4 "
               "let b=m::bump(move(a)) b[0]}"),
       {"m", "pub fn bump(b:own u64[])->own u64[]{b[0]=b[0]+5 move(b)}"});
  REFUSED(226, 0, "a[0]}",
          ROOT("import m fn main()->u64{let a=own(1) let n=m::eat(move(a)) "
               "a[0]}"),
          {"m", "pub fn eat(b:own u64[])->u64{len(b)}"});
  /* An exclusive loan across modules is as exclusive as within one. */
  REFUSED(223, 0, NULL,
          ROOT("import m fn main()->u64{let mut a=[1,2] m::two(a[..],a[..]) 0}"),
          {"m", "pub fn two(a:mut u64[],b:u64[]){a[0]=b[0]}"});
  RUNS(2, ROOT("import m fn main()->u64{let mut a=[1,2] "
               "m::two(a[..1],a[1..]) a[0]}"),
       {"m", "pub fn two(a:mut u64[],b:u64[]){a[0]=b[0]}"});
  /* The same name in two modules is two types. */
  REFUSED(208, 0, "b::P{",
          ROOT("import a import b fn main()->u64{a::get(b::P{x:1})}"),
          {"a", "pub struct P{x:u64} pub fn get(p:P)->u64{p.x}"},
          {"b", "pub struct P{x:u64}"});
  RUNS(3, ROOT("import a import b fn main()->u64{a::get(a::P{x:1})+"
               "b::get(b::P{x:2})}"),
       {"a", "pub struct P{x:u64} pub fn get(p:P)->u64{p.x}"},
       {"b", "pub struct P{x:u64} pub fn get(p:P)->u64{p.x}"});
  /* One module reached twice is one module with one identity. */
  RUNS(2, ROOT("import a import b fn main()->u64{a::f(b::g())}"),
       {"a", "import c pub fn f(p:c::P)->u64{p.x+1}"},
       {"b", "import c pub fn g()->c::P{c::P{x:1}}"},
       {"c", "pub struct P{x:u64}"});
}
static void visibility(void) {
  REFUSED(231, 0, "hid()", ROOT("import m fn main()->u64{m::hid()}"),
          {"m", "fn hid()->u64{1}"});
  REFUSED(231, 0, "H}", ROOT("import m fn main()->u64{sizeof(m::H)}"),
          {"m", "struct H{x:u64}"});
  REFUSED(233, 1, "H){",
          ROOT("import m fn main()->u64{0}"),
          {"m", "struct H{x:u64} pub struct P{h:H){"});
  REFUSED(233, 1, "f(h", ROOT("import m fn main()->u64{0}"),
          {"m", "struct H{x:u64} pub fn f(h:H)->u64{h.x}"});
  REFUSED(233, 1, "g()", ROOT("import m fn main()->u64{0}"),
          {"m", "struct H{x:u64} pub fn g()->H{H{x:1}}"});
  /* A generic of another module may not hand out its private types. */
  REFUSED(233, 0, "wrap(1)", ROOT("import m fn main()->u64{m::wrap(1)}"),
          {"m", "struct H{x:u64} pub generic fn wrap(a){H{x:a}}"});
  REFUSED(205, 0, "gone", ROOT("import m fn main()->u64{m::gone()}"),
          {"m", "pub fn f()->u64{1}"});
  REFUSED(202, 0, "Gone", ROOT("import m fn main()->u64{sizeof(m::Gone)}"),
          {"m", "pub fn f()->u64{1}"});
  /* A module's imports are not passed on. */
  REFUSED(234, 0, "b::", ROOT("import a fn main()->u64{b::f()}"),
          {"a", "import b pub fn g()->u64{b::f()}"}, {"b", "pub fn f()->u64{1}"});
}
static void graph(void) {
  REFUSED(234, 0, "gone", ROOT("import gone fn main()->u64{0}"));
  REFUSED(236, 0, "m fn", ROOT("import m import m fn main()->u64{0}"),
          {"m", "pub fn f()->u64{1}"});
  REFUSED(235, 2, "a pub", ROOT("import a fn main()->u64{0}"),
          {"a", "import b pub fn f()->u64{1}"},
          {"b", "import a pub fn g()->u64{1}"});
  REFUSED(235, 1, "a pub", ROOT("import a fn main()->u64{0}"),
          {"a", "import a pub fn f()->u64{1}"});
  REFUSED(230, 1, "main", ROOT("import m fn main()->u64{0}"),
          {"m", "pub fn main()->u64{0}"});
  REFUSED(201, 0, NULL, ROOT("import m fn other()->u64{0}"),
          {"m", "pub fn f()->u64{1}"});
  REFUSED(238, 1, NULL, ROOT("fn main()->u64{0}"), {"m", "pub fn f()->u64{1}"});
  REFUSED(236, 2, NULL, ROOT("import m fn main()->u64{0}"),
          {"m", "pub fn f()->u64{1}"}, {"m", "pub fn g()->u64{1}"});
  REFUSED(236, 1, NULL, ROOT("fn main()->u64{0}"),
          {"root", "pub fn f()->u64{1}"});
  REFUSED(236, 1, NULL, ROOT("fn main()->u64{0}"),
          {"../m", "pub fn f()->u64{1}"});
  REFUSED(207, 0, "m{x", ROOT("import m struct m{x:u64} fn main()->u64{0}"),
          {"m", "pub fn f()->u64{1}"});
}
static void generics(void) {
  Error e;
  /* Three sets of types, however often each is asked for. */
  File once = ROOT("generic fn id(a){a} fn main()->u64{"
                   "let x=id(1)+id(2)+id(3) let y=id(4u8) let z=id(true) "
                   "let w=id(5u8) x+cast(u64,y)+cast(u64,w)}");
  Program *p = build(&once, 1, &e);
  REQUIRE(p && functions(p) == 4);
  release(p);
  runs(__LINE__, &once, 1, 15);
  /* Each instance keeps its own width: 200+100 is out of range only as u8. */
  RUNS(300, ROOT("generic fn add(a,b){a+b} fn main()->u64{"
                 "let y=add(200u16,100u16) let x=add(200u64,100u64) x}"));
  File narrow = ROOT("generic fn add(a,b){a+b} fn main()->u64{"
                     "cast(u64,add(200u8,100u8))}");
  p = build(&narrow, 1, &e);
  uint64_t v;
  REQUIRE(p && !evaluate(p, &v, &e) && e.code == 401);
  release(p);
  /* Annotated parameters stay annotated, and are not part of the identity. */
  RUNS(3, ROOT("generic fn f(a,b:u64){cast(u64,a)+b} fn main()->u64{"
               "f(1u8,1)+f(0u8,1)}"));
  /* One generic over another, and across modules. */
  RUNS(4, ROOT("import m generic fn four(a){m::two(a)+m::two(a)} "
               "fn main()->u64{four(2)}"),
       {"m", "pub generic fn one(a){a} pub generic fn two(a){one(a)*one(1)}"});
  /* Owners move into and out of an instance and are released once. */
  RUNS(3, ROOT("generic fn keep(b){move(b)} generic fn take(b){len(b)}"
               " fn main()->u64{let b=own(u8,3) let a=keep(move(b)) take(move(a))}"));
  REFUSED(226, 0, "a)}",
          ROOT("generic fn keep(b){let c=move(b) move(c)} fn main()->u64{"
               "let a=own(u8,1) let d=keep(move(a)) len(a)}"));
  REFUSED(232, 0, "a) a}", ROOT("generic fn id(a){a} fn f(a){id(a) a} "
                             "fn main()->u64{f(1)}"));
  REFUSED(237, 0, "f(a:u64)", ROOT("generic fn f(a:u64){a} fn main()->u64{0}"));
  REFUSED(237, 0, "main", ROOT("generic fn main(a){a}"));
  REFUSED(206, 0, NULL, ROOT("generic fn id(a){a} fn main()->u64{id(1,2)}"));
  /* A body is checked for the types it is used with. */
  REFUSED(208, 0, NULL, ROOT("generic fn not_(a){!a} fn main()->u64{not_(1)}"));
  /* No instance can call itself: only earlier names are in reach. */
  REFUSED(205, 0, "f(a)}", ROOT("generic fn f(a){f(a)} fn main()->u64{f(1)}"));
  REFUSED(205, 0, "g(a)}", ROOT("generic fn f(a){g(a)} generic fn g(a){a} "
                                "fn main()->u64{f(1)}"));
  /* The unused generic is not read, whatever its body says. */
  RUNS(0, ROOT("generic fn f(a){nonsense(a)} fn main()->u64{0}"));
}
/* `n` distinct instances of one generic of four parameters. */
static void instances(unsigned n, unsigned want) {
  static const char *const suffix[] = {"u8",  "u16", "u32", "u64",
                                       "i8",  "i16", "i32", "i64"};
  static char s[BYTES];
  size_t at = (size_t)snprintf(s, sizeof s, "generic fn f(a,b,c,d){0} ");
  unsigned made = 0, fns = 0;
  while (made < n) {
    at += (size_t)snprintf(s + at, sizeof s - at, "fn g%u(){", fns++);
    for (unsigned k = 0; k < 128 && made < n; k++, made++)
      at += (size_t)snprintf(s + at, sizeof s - at, "let x%u=f(1%s,1%s,1%s,1%s)",
                             k, suffix[made % 8], suffix[made / 8 % 8],
                             suffix[made / 64 % 8], suffix[made / 512 % 8]);
    at += (size_t)snprintf(s + at, sizeof s - at, "} ");
  }
  snprintf(s + at, sizeof s - at, "fn main()->u64{0}");
  Error e;
  File f = ROOT(s);
  Program *p = build(&f, 1, &e);
  if (want) {
    REQUIRE(!p && e.code == want);
  } else {
    REQUIRE(p && functions(p) == n + fns + 1);
    release(p);
  }
}
/* `n` generics, each calling the one before it: their instances nest. */
static void nested(unsigned n, unsigned want) {
  static char s[BYTES];
  size_t at = (size_t)snprintf(s, sizeof s, "generic fn g0(a){a} ");
  for (unsigned k = 1; k < n; k++)
    at += (size_t)snprintf(s + at, sizeof s - at, "generic fn g%u(a){g%u(a)} ",
                           k, k - 1);
  snprintf(s + at, sizeof s - at, "fn main()->u64{g%u(7)}", n - 1);
  Error e;
  File f = ROOT(s);
  Program *p = build(&f, 1, &e);
  if (want)
    REQUIRE(!p && e.code == want);
  else {
    REQUIRE(p);
    release(p);
    runs(__LINE__, &f, 1, 7);
  }
}
/* A chain of `n` functions across two modules, each calling the one before. */
static void chain(unsigned n, unsigned want) {
  static char a[BYTES], root[BYTES];
  unsigned first = n / 2;
  size_t at = (size_t)snprintf(a, sizeof a, "pub fn f0()->u64{1} ");
  for (unsigned k = 1; k < first; k++)
    at += (size_t)snprintf(a + at, sizeof a - at, "pub fn f%u()->u64{f%u()} ", k,
                           k - 1);
  at = (size_t)snprintf(root, sizeof root, "import a fn g%u()->u64{a::f%u()} ",
                        first, first - 1);
  for (unsigned k = first + 1; k < n - 1; k++)
    at += (size_t)snprintf(root + at, sizeof root - at, "fn g%u()->u64{g%u()} ",
                           k, k - 1);
  snprintf(root + at, sizeof root - at, "fn main()->u64{g%u()}", n - 2);
  File f[] = {ROOT(root), {"a", a}};
  if (want)
    refused(__LINE__, f, 2, want, 0, NULL);
  else
    runs(__LINE__, f, 2, 1);
}
/* A root that imports `n - 1` modules. */
static void many(unsigned n, unsigned want) {
  static char names[MODULES + 1][8], texts[MODULES + 1][64], root[8192];
  static File f[MODULES + 1];
  size_t at = 0;
  for (unsigned k = 1; k < n; k++) {
    snprintf(names[k], sizeof names[k], "m%u", k);
    snprintf(texts[k], sizeof texts[k], "pub fn f()->u64{%u}", k);
    f[k] = (File){names[k], texts[k]};
    at += (size_t)snprintf(root + at, sizeof root - at, "import m%u ", k);
  }
  snprintf(root + at, sizeof root - at, "fn main()->u64{m%u::f()}", n - 1);
  f[0] = (File)ROOT(root);
  if (want) {
    Error e;
    REQUIRE(!build(f, n, &e) && e.code == want);
  } else
    runs(__LINE__, f, n, n - 1);
}
static void limits(void) {
  instances(SPECIALIZATIONS, 0);
  instances(SPECIALIZATIONS + 1, 2);
  nested(NEST, 0);
  nested(NEST + 1, 2);
  chain(CALL_DEPTH, 0);
  chain(CALL_DEPTH + 1, 301);
  many(MODULES, 0);
  many(MODULES + 1, 2);
}
static void write_c(const Program *p, FILE *out) {
  rewind(out);
  REQUIRE(emit_c(p, out) && !fflush(out));
}
static void deterministic(void) {
  Error e;
  File swapped[] = {shared[0], shared[2], shared[1]};
  Program *a = build(shared, 3, &e), *b = build(shared, 3, &e),
          *c = build(swapped, 3, &e);
  FILE *x = tmpfile(), *y = tmpfile(), *z = tmpfile();
  REQUIRE(a && b && c && x && y && z);
  write_c(a, x);
  write_c(b, y);
  write_c(c, z);
  rewind(x);
  rewind(y);
  rewind(z);
  int ch;
  do {
    ch = fgetc(x);
    REQUIRE(ch == fgetc(y) && ch == fgetc(z));
  } while (ch != EOF);
  fclose(x);
  fclose(y);
  fclose(z);
  release(a);
  release(b);
  release(c);
}
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
  exit(1);
}
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(&bad, good);                                                       \
    bad.field = (val);                                                         \
    if (validate(&bad)) {                                                      \
      fprintf(stderr, "accepted mutation at line %d\n", __LINE__);             \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* Two modules and a root: c is imported by a and b but not by the root. */
static void malformed_ir(void) {
  File f[] = {
      ROOT("import a import b struct R{x:u64} fn own_()->u64{R{x:1}.x} "
           "fn main()->u64{a::f(1)+b::g(2u8)+own_()}"),
      {"a", "import c pub generic fn f(x){cast(u64,x)+c::h()}"},
      {"b", "import c pub struct S{y:u64} fn hid()->u64{S{y:1}.y} "
            "pub fn g(x:u8)->u64{cast(u64,x)+c::h()+hid()}"},
      {"c", "pub fn h()->u64{1} pub generic fn k(x){x} "
            "fn use_()->u64{k(1)+cast(u64,k(1u8))}"},
  };
  Error e;
  Program *p = build(f, 4, &e);
  REQUIRE(p);
  const IR *good = &p->ir;
  REQUIRE(validate(good) && good->nm == 4);
  static IR bad;
  /* Numbered from the root's imports: c, a, b, root. */
  unsigned root = 3, b = 2;
  REQUIRE(good->f[good->main_id].module == root);
  unsigned hid = 0, one = 0, other = 0;
  for (unsigned k = 0; k < good->nf; k++) {
    const Function *g = &good->f[k];
    if (g->module == b && !g->shared)
      hid = k;
    if (g->specialized && g->module == 0) {
      if (!one)
        one = k + 1;
      else
        other = k;
    }
  }
  REQUIRE(one && other && hid);
  one--;
  unsigned call = good->f[good->main_id].first;
  while (good->ins[call].op != CALL)
    call++;
  /* A private function of another module, and a module not imported. */
  BAD(f[good->ins[call].target].shared, false);
  BAD(mod[root].imports[0], good->mod[root].imports[0] &
                                ~(UINT64_C(1) << good->f[good->ins[call].target]
                                                     .module));
  /* An import of itself or of a later module. */
  BAD(mod[1].imports[0], good->mod[1].imports[0] | UINT64_C(1) << 1);
  BAD(mod[0].imports[0], UINT64_C(1) << 3);
  BAD(mod[1].imports[1], 1);
  /* The table itself. */
  BAD(nm, 0);
  BAD(nm, 3);
  BAD(nm, MODULES + 1);
  BAD(mod[root].bytes, good->bytes + 1);
  BAD(mod[0].bytes, BYTES + 1);
  BAD(mod[0].bytes, 1); /* its spans no longer fit */
  BAD(f[0].module, 4);
  BAD(f[0].module, 1);
  BAD(types[0].module, 4);
  BAD(main_id, 0);
  /* One name, one thing: instances differ in type and are all instances. */
  BAD(f[one].specialized, false);
  BAD(f[other].shared, !good->f[other].shared);
  BAD(f[hid].symbol, good->f[hid + 1].symbol);
  ir_copy(&bad, good);
  bad.f[other].symbol = bad.f[one].symbol;
  bad.ins[bad.f[other].first].type = bad.ins[bad.f[one].first].type;
  REQUIRE(!validate(&bad));
  /* Counts past the room of their tables. */
  BAD(nf, good->cap.f + 1);
  BAD(count, good->cap.ins + 1);
  BAD(nb, good->cap.blocks + 1);
  BAD(ns, good->cap.slots + 1);
  BAD(noperands, good->cap.operands + 1);
  BAD(count, PROGRAM_OPS + 1);
  BAD(nf, PROGRAM_FUNCS + 1);
  BAD(ins[find(good, CALL, 0)].target, good->nf);
  BAD(ins[find(good, CALL, 0)].target, UINT32_MAX);
  BAD(blocks[0].value, UINT32_MAX);
  BAD(ins[call].arg[0], UINT32_MAX);
  ir_discard(&bad);
  release(p);
}
int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[1], "--emit")) {
    Error e;
    Program *p = build(shared, 3, &e);
    FILE *out = fopen(argv[2], "w");
    REQUIRE(p && out && emit_c(p, out) && !fclose(out));
    printf("%u\n", (unsigned)SHARED_VALUE);
    release(p);
    return 0;
  }
  language();
  visibility();
  graph();
  generics();
  limits();
  deterministic();
  malformed_ir();
  puts("modules passed");
  return 0;
}
