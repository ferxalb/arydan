/* In-process measurements of one compiler or interpreter stage. One process
   gives one sample, so that compare.c can interleave two builds. Linux with a
   GNU style linker: allocations are counted through --wrap.

   core_bench --list
   core_bench SOURCE_DIR WORKLOAD STAGE MILLISECONDS
   core_bench SOURCE_DIR WORKLOAD dump

   A sample line holds: nanoseconds per operation, CPU nanoseconds per
   operation, allocations per operation, peak heap bytes of one operation, peak
   resident KiB and a digest of the observed behavior. It uses only internal
   entry points that do not expose data layout beyond ir/internal.h. */
#define _POSIX_C_SOURCE 200809L
#include "../tests/ir_tables.h"
#include "frontend/parser.h"
#include <inttypes.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t, size_t);
void *__wrap_realloc(void *, size_t);
void __wrap_free(void *);

static uint64_t allocations;
static size_t held, peak;
static void *count(void *p) {
  if (p) {
    allocations++;
    held += malloc_usable_size(p);
    if (held > peak)
      peak = held;
  }
  return p;
}
void *__wrap_malloc(size_t n) { return count(__real_malloc(n)); }
void *__wrap_calloc(size_t n, size_t m) { return count(__real_calloc(n, m)); }
void *__wrap_realloc(void *p, size_t n) {
  if (p)
    held -= malloc_usable_size(p);
  return count(__real_realloc(p, n));
}
void __wrap_free(void *p) {
  if (p)
    held -= malloc_usable_size(p);
  __real_free(p);
}

static void die(const char *what) {
  fprintf(stderr, "core_bench: %s\n", what);
  exit(1);
}

/* Workload construction. Every input is a deterministic function of the name.
 */
static char text[BYTES + 64];
static size_t length;
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text + length, sizeof text - length, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof text - length)
    die("source too long");
  length += (size_t)n;
}
static void load(const char *dir, const char *file) {
  char path[4096];
  if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, file) >= sizeof path)
    die("path too long");
  FILE *f = fopen(path, "rb");
  if (!f)
    die("cannot read source");
  length = fread(text, 1, BYTES, f);
  text[length] = 0;
  if (ferror(f) || fclose(f))
    die("cannot read source");
}
/* A benchmark kernel with its small main replaced by a measured call. */
static void kernel(const char *dir, const char *file, unsigned n,
                   unsigned seed) {
  load(dir, file);
  char *main_ = strstr(text, "fn main");
  if (!main_)
    die("kernel without main");
  length = (size_t)(main_ - text);
  say("fn main() -> u64 { kernel(%u, %u) }\n", n, seed);
}
static void small_(const char *dir) {
  (void)dir;
  say("fn main() -> u64 { let x = 6 let y = 7 x * y }\n");
}
static void nested(const char *dir) { load(dir, "examples/memory/nested.ery"); }
static void terms_(const char *dir) {
  (void)dir;
  say("fn main()->u64{1");
  for (unsigned j = 1; j < TERMS; j++)
    say("+1");
  say("}\n");
}
/* Many functions with many distinct names, each calling its predecessor. */
static void names(const char *dir) {
  (void)dir;
  for (unsigned f = 0; f < FUNCS - 1; f++) {
    say("fn function_number_%u(parameter_of_%u: u64) -> u64 {\n", f, f);
    for (unsigned v = 0; v < 13; v++)
      say(" let local_value_%u_in_function_%u = %u\n", v, f, v);
    if (f)
      say(" function_number_%u(parameter_of_%u)\n}\n", f - 1, f);
    else
      say(" parameter_of_0\n}\n");
  }
  say("fn main() -> u64 { function_number_%u(1) }\n", FUNCS - 2);
}
static void deep(const char *dir) {
  (void)dir;
  for (unsigned f = 0; f < 6; f++) {
    say("fn f%u(n: u64) -> u64 {\n let mut t = n\n", f);
    for (unsigned d = 0; d < NEST - 2; d++)
      say(" if t < %u {", 1000 + d);
    say(" t = t + 1");
    for (unsigned d = 0; d < NEST - 2; d++)
      say(" }");
    for (unsigned d = 0; d < NEST - 2; d++)
      say(" while t < %u {", d);
    say(" t = t + 1");
    for (unsigned d = 0; d < NEST - 2; d++)
      say(" }");
    say("\n t\n}\n");
  }
  say("fn main() -> u64 { f0(1) + f5(2) }\n");
}
/* About a thousand blocks: the largest control-flow graph source can state. */
static void cfg(const char *dir) {
  (void)dir;
  say("fn main() -> u64 {\n let mut t = true\n let mut n = 1\n");
  for (unsigned j = 0; j < 450; j++)
    say(" if t { t = true }\n");
  for (unsigned j = 0; j < 20; j++)
    say(" while n < 1 { n = n + 1 }\n");
  say(" n\n}\n");
}
static void arith(const char *dir) {
  kernel(dir, "benchmarks/kernels/mix.ery", 100000, 12345);
}
static void gcd(const char *dir) {
  kernel(dir, "benchmarks/kernels/gcd.ery", 10000, 7919);
}
static void primes(const char *dir) {
  kernel(dir, "benchmarks/kernels/primes.ery", 20000, 1);
}
static void collatz(const char *dir) {
  kernel(dir, "benchmarks/kernels/collatz.ery", 3000, 1);
}
static void scan(const char *dir) {
  kernel(dir, "benchmarks/kernels/scan.ery", 2, 7);
}
static void stencil(const char *dir) {
  kernel(dir, "benchmarks/kernels/stencil.ery", 50, 7);
}
static void churn(const char *dir) {
  kernel(dir, "benchmarks/kernels/churn.ery", 20000, 7);
}
static void copies(const char *dir) {
  (void)dir;
  say("fn sum(x: u64[]) -> u64 { let mut t = 0 let mut i = 0\n"
      " while i < len(x) { t = t + x[i] i = i + 1 } t }\n"
      "fn main() -> u64 { let a = array(512) let mut r = 0 let mut total = 0\n"
      " while r < 2000 { let mut b = copy(a) b[r %% 512] = r\n"
      "  total = total + sum(b[r %% 16..(r %% 16) + 4]) r = r + 1 }\n"
      " total }\n");
}
static void calls(const char *dir) {
  (void)dir;
  say("fn leaf(x: u64) -> u64 { x + 1 }\n"
      "fn mid(x: u64) -> u64 { leaf(leaf(x)) }\n"
      "fn main() -> u64 { let mut i = 0 let mut t = 0\n"
      " while i < 100000 { t = mid(t) i = i + 1 } t }\n");
}
/* An array literal near the atom limit. */
static void literals(const char *dir) {
  (void)dir;
  say("fn main()->u64{ let a=[1");
  for (unsigned j = 1; j < TERMS - 10; j++)
    say(",1");
  say("] a[0]+a[1] }\n");
}
/* The names workload with no type in any header. Every signature stays open
   until the call in main decides the whole chain. */
static void open_(const char *dir) {
  (void)dir;
  for (unsigned f = 0; f < FUNCS - 1; f++) {
    say("fn function_number_%u(parameter_of_%u) {\n", f, f);
    for (unsigned v = 0; v < 13; v++)
      say(" let local_value_%u_in_function_%u = %u\n", v, f, v);
    if (f)
      say(" function_number_%u(parameter_of_%u)\n}\n", f - 1, f);
    else
      say(" parameter_of_0\n}\n");
  }
  say("fn main() { function_number_%u(1) }\n", FUNCS - 2);
}
/* As many exclusive loans as the atom limit allows, under named slices of
   other storage that each overlap test has to pass. */
static void loans(const char *dir) {
  (void)dir;
  say("fn w(a, n) { a[0] = n n }\n"
      "fn main() { let mut a = [0] let b = [0] let mut t = 0\n");
  for (unsigned j = 0; j < 200; j++)
    say(" let s%u = b[..]\n", j);
  for (unsigned j = 0; j < 160; j++)
    say(" t = w(a[..], t)\n");
  say(" t }\n");
}
static void lending(const char *dir) {
  kernel(dir, "benchmarks/kernels/lend.ery", 20, 7);
}
/* Owned buffers that pass through a call on one side of many branches. */
static void owners(const char *dir) {
  (void)dir;
  say("fn hand(b) { b[0] = b[0] + 1 move(b) }\n"
      "fn main() { let mut a = own(1) let mut t = 0\n");
  for (unsigned j = 0; j < 100; j++)
    say(" if t < %u { a = hand(move(a)) t = t + 1 }\n", j);
  say(" t + a[0] }\n");
}
static void relay(const char *dir) {
  kernel(dir, "benchmarks/kernels/relay.ery", 20000, 7);
}
static void parcel(const char *dir) {
  kernel(dir, "benchmarks/kernels/parcel.ery", 20000, 7);
}
static void split(const char *dir) {
  kernel(dir, "benchmarks/kernels/split.ery", 20, 7);
}
/* Structs that own buffers: made, moved through a call, with a member replaced
   on one side of many branches. */
static void parts(const char *dir) {
  (void)dir;
  say("struct Leaf { n: u64, a: own u64[] }\n"
      "struct Pair { l: Leaf, b: own u8[] }\n"
      "fn leaf(n) { Leaf { n: n, a: own(1) } }\n"
      "fn hand(p: Pair) { let mut q = move(p) q.l.n = q.l.n + 1 move(q) }\n"
      "fn main() { let mut p = Pair { l: leaf(0), b: own(u8, 1) }\n"
      " let mut t = 0\n");
  for (unsigned j = 0; j < 60; j++)
    say(" if t < %u { p = hand(move(p)) t = t + 1 } else { p.l = leaf(t) }\n",
        j);
  say(" t + p.l.n + p.l.a[0] }\n");
}
/* Calls that are lent neighbouring ranges of one array, up to seven at once. */
static void ranges(const char *dir) {
  (void)dir;
  say("fn w(a, b, c, d, e, f, g, n) { a[0] = b[0] c[0] = d[0] e[0] = f[0]\n"
      " g[0] = n n }\n"
      "fn main() { let mut a = array(64) let n = 2 let m = n + 3 let mut t = "
      "0\n");
  for (unsigned j = 0; j < 24; j++)
    say(" t = w(a[..n], a[n..m], a[m..m + n], a[m + n..m + m], a[m + m..20],\n"
        "  a[20..20 + n], a[20 + m..], t)\n");
  say(" t }\n");
}
static void rejected(const char *dir) {
  cfg(dir);
  length -= strlen(" n\n}\n");
  say(" missing\n}\n");
}
/* Functions of numbers without a suffix and one use at the end: as u64 with a
   suffix there, as u8 without one, which has all of the source read again, and
   with a mismatch that the second reading does not accept either. */
static void numbers(const char *rest) {
  for (unsigned f = 0; f < 40; f++) {
    say("fn f%u(a: u64, b: u64) -> u64 {\n let mut x = 1\n", f);
    for (unsigned j = 0; j < 20; j++)
      say(" x = wrapping_add(x ^ %u, a & %u)\n", j, 7 * j);
    say(" if x < 9 { return b / 3 }\n b\n}\n");
  }
  say("fn main() -> u64 {%s 0 }\n", rest);
}
static void suffixed(const char *dir) {
  (void)dir;
  numbers(" let a: u8 = 1u8");
}
static void contextual(const char *dir) {
  (void)dir;
  numbers(" let a: u8 = 1");
}
static void mismatched(const char *dir) {
  (void)dir;
  numbers(" let a: u8 = 1 let b: u16 = a");
}
static const struct {
  const char *name;
  void (*build)(const char *);
  const char *stages;
} table[] = {
    {"small", small_, "lex parse validate compile emit eval"},
    {"nested", nested, "lex parse validate compile emit eval"},
    {"terms", terms_, "lex parse validate compile emit"},
    {"literal", literals, "parse validate compile emit eval"},
    {"names", names, "lex parse validate compile emit"},
    {"deep", deep, "lex parse validate compile emit"},
    {"cfg", cfg, "lex parse validate compile emit"},
    {"open", open_, "parse validate compile emit"},
    {"loans", loans, "parse validate compile emit eval"},
    {"rejected", rejected, "reject"},
    {"hostile", NULL, "validate"},
    {"arith", arith, "eval"},
    {"gcd", gcd, "eval"},
    {"primes", primes, "eval"},
    {"collatz", collatz, "eval"},
    {"calls", calls, "eval"},
    {"scan", scan, "eval"},
    {"stencil", stencil, "eval"},
    {"churn", churn, "eval"},
    {"copies", copies, "eval"},
    {"lend", lending, "eval"},
    {"owners", owners, "parse validate compile emit eval"},
    {"relay", relay, "eval"},
    {"parts", parts, "parse validate compile emit eval"},
    {"ranges", ranges, "parse validate compile emit eval"},
    {"parcel", parcel, "eval"},
    {"split", split, "eval"},
    {"suffixed", suffixed, "parse compile"},
    {"contextual", contextual, "parse compile"},
    {"mismatched", mismatched, "reject"},
};

/* Hostile EryIR that no frontend emits: a chain of blocks laid out against the
   direction of control, so that a sweep in block order learns one block per
   pass. */
static void reversed(IR *r) {
  ir_blank(r, OPS, 1, BLOCKS, 1, 1);
  r->bytes = 16;
  r->terms = 1;
  r->nf = 1;
  r->nb = BLOCKS;
  Span at = {0, 1};
  r->ins[r->count++] =
      (Inst){.op = CONSTANT, .type = U64, .at = at, .value = 1};
  r->blocks[0] =
      (Block){.at = at, .first = 0, .end = 1, .term = JUMP, .to = BLOCKS - 1};
  for (unsigned b = 1; b < BLOCKS; b++) {
    Block *k = &r->blocks[b];
    k->at = at;
    k->first = r->count;
    for (unsigned j = 0; j < 2; j++) {
      Inst i = {.op = EQ, .type = BOOL, .elem = U64, .at = at, .n = 2};
      r->ins[r->count++] = i;
    }
    k->end = r->count;
    k->term = b == 1 ? RETURN : JUMP;
    k->to = (uint16_t)(b - 1);
    k->value = 0;
  }
  r->f[0] = (Function){
      .name = at, .end = r->count, .block_end = BLOCKS, .returns = U64};
}

static double now(clockid_t clock) {
  struct timespec t;
  clock_gettime(clock, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static uint64_t mix(uint64_t h, uint64_t v) {
  return (h ^ v) * UINT64_C(1099511628211);
}

static IR ir;
static Program *program;
static FILE *sink;
static const char *stage;
/* One operation of the selected stage. Returns a digest of what it observed. */
static uint64_t operation(void) {
  Error e = {0};
  uint64_t h = UINT64_C(1469598103934665603);
  if (!strcmp(stage, "lex")) {
    static Parser p;
    p.ir = &ir;
    p.src = (const unsigned char *)text;
    p.length = (unsigned)length;
    p.err = &e;
    p.tok = (Span){0, 0};
    ir.bytes = (unsigned)length;
    do {
      advance(&p);
      h = mix(mix(h, p.kind), p.tok.end);
    } while (p.kind);
    return h;
  }
  if (!strcmp(stage, "parse")) {
    ir_discard(&ir);
    memset(&ir, 0, sizeof ir);
    ir.bytes = (unsigned)length;
    Source source = {.text = (const unsigned char *)text, .bytes = length};
    bool ok = parse(&ir, &source, 1, &(Dialect){0}, &e);
    return mix(mix(mix(h, ok), ir.count), ir.nb);
  }
  if (!strcmp(stage, "validate"))
    return mix(h, validate(&ir));
  if (!strcmp(stage, "compile") || !strcmp(stage, "reject")) {
    Program *p = compile((const unsigned char *)text, length, &e);
    h = mix(mix(mix(mix(h, !!p), e.code), e.at.start), e.at.end);
    if (p)
      release(p);
    return h;
  }
  if (!strcmp(stage, "emit")) {
    rewind(sink);
    if (!emit_c(program, sink) || fflush(sink))
      die("emit failed");
    return h;
  }
  uint64_t value = 0;
  bool ok = evaluate_fuel(program, UINT64_C(1) << 40, &value, &e);
  return mix(mix(mix(h, ok), value), e.code);
}

int main(int argc, char **argv) {
  unsigned n = sizeof table / sizeof *table;
  if (argc == 2 && !strcmp(argv[1], "--list")) {
    for (unsigned w = 0; w < n; w++)
      printf("%s %s\n", table[w].name, table[w].stages);
    return 0;
  }
  if (argc < 4)
    die("usage");
  unsigned w = 0;
  while (w < n && strcmp(table[w].name, argv[2]))
    w++;
  if (w == n)
    die("unknown workload");
  if (table[w].build)
    table[w].build(argv[1]);
  stage = argv[3];
  if (!strcmp(stage, "dump")) {
    fputs(text, stdout);
    return 0;
  }
  if (argc != 5)
    die("usage");
  double budget = strtod(argv[4], NULL) * 1e6;
  Error e = {0};
  if (!table[w].build)
    reversed(&ir);
  else if (!strcmp(stage, "validate")) {
    ir_discard(&ir);
    memset(&ir, 0, sizeof ir);
    ir.bytes = (unsigned)length;
    Source source = {.text = (const unsigned char *)text, .bytes = length};
    if (!parse(&ir, &source, 1, &(Dialect){0}, &e))
      die("rejected source");
  } else if (!strcmp(stage, "emit") || !strcmp(stage, "eval")) {
    program = compile((const unsigned char *)text, length, &e);
    if (!program)
      die("rejected source");
  }
  sink = fopen("/dev/null", "w");
  if (!sink)
    die("cannot open sink");
  /* The counted operation also warms the caches. */
  uint64_t before = allocations;
  size_t base = held;
  peak = held;
  uint64_t digest = operation();
  uint64_t per = allocations - before;
  size_t high = peak - base;
  uint64_t done = 0, batch = 1;
  double wall = now(CLOCK_MONOTONIC), cpu = now(CLOCK_PROCESS_CPUTIME_ID),
         spent;
  do {
    for (uint64_t k = 0; k < batch; k++)
      if (operation() != digest)
        die("unstable behavior");
    done += batch;
    spent = now(CLOCK_MONOTONIC) - wall;
    if (spent < budget / 8)
      batch *= 2;
  } while (spent < budget);
  cpu = now(CLOCK_PROCESS_CPUTIME_ID) - cpu;
  struct rusage use;
  getrusage(RUSAGE_SELF, &use);
  printf("%.1f %.1f %" PRIu64 " %zu %ld %016" PRIx64 "\n", spent / (double)done,
         cpu / (double)done, per, high, use.ru_maxrss, digest);
  return 0;
}
