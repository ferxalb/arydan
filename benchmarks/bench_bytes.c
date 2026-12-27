/* Focused benchmark comparing Erydan native SSE2/AVX2 byte operations against
   equivalent Clang++ -std=c++20 -O3 references (benchmarks/bytes_cpp.cpp).
   Covers short/boundary/large buffers, early/missing matches, unaligned inputs,
   warmups, alternating order, independent verification, compile/witness time,
   text size, spills and peak RSS.

   Rates are decimal: bytes per nanosecond are GB/s, 10^9 bytes. A call that ends
   at the third byte moves no such amount, so it has a time and no rate. The
   cases up to 64 KiB use the same bytes again and stay in the caches. The last
   one walks through 32 MiB by slices of 1 MiB, the most a buffer of Erydan can
   hold, which shows what memory gives.

   bench_bytes CPP_DYLIB [ROUNDS] */
#define _DEFAULT_SOURCE
#include "../tests/differential/run.h"
#include "backend/native/native.h"
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

enum {
  MAX_ROUNDS = 15,
  MAX_BUF = 65536 + 64,
  PIECE = 1 << 20,
  PIECES = 32,
  FAR = PIECE * PIECES
};

static void die(const char *what) {
  fprintf(stderr, "bench_bytes: %s\n", what);
  exit(1);
}
static double now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static int cmp_double(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

typedef struct {
  double started, stage[STAGES];
  int current;
} Timing;

static void on_stage(void *ctx, Stage s) {
  Timing *t = ctx;
  double now = now_ns();
  if (t->current >= 0 && t->current < STAGES)
    t->stage[t->current] += now - t->started;
  t->current = (int)s;
  t->started = now;
}

typedef uint64_t (*ScanFn)(const uint8_t *, uint64_t, uint8_t, uint64_t);
typedef uint64_t (*CmpFn)(const uint8_t *, uint64_t, const uint8_t *, uint64_t);
typedef uint64_t (*PutFn)(uint8_t *, uint64_t, uint64_t, const uint8_t *,
                          uint64_t);

#if RUNS_NATIVE
static uint64_t ref_find(const uint8_t *p, uint64_t n, uint8_t t,
                         uint64_t from) {
  for (uint64_t i = from; i < n; i++)
    if (p[i] == t)
      return i;
  return n;
}
static uint64_t ref_count(const uint8_t *p, uint64_t n, uint8_t t,
                          uint64_t from) {
  uint64_t c = 0;
  for (uint64_t i = from; i < n; i++)
    c += p[i] == t;
  return c;
}
static uint64_t ref_eq(const uint8_t *a, uint64_t an, const uint8_t *b,
                       uint64_t bn) {
  if (an != bn)
    return 0;
  for (uint64_t i = 0; i < an; i++)
    if (a[i] != b[i])
      return 0;
  return 1;
}
static uint64_t ref_prefix(const uint8_t *a, uint64_t an, const uint8_t *b,
                           uint64_t bn) {
  if (bn > an)
    return 0;
  for (uint64_t i = 0; i < bn; i++)
    if (a[i] != b[i])
      return 0;
  return 1;
}

/* Extracts the exact native machine code for each bulk op from compiled Erydan
   std::text functions (exercising the real compiler + witness pipeline). */
static void extract_op(const char *name, const char *src, unsigned fn_idx,
                       Loaded *out, double *compile_ms, double *witness_ms,
                       uint32_t *spills) {
  Error e;
  Object o;
  double t0 = now_ns();
  Program *p = compile((const unsigned char *)src, strlen(src), &e);
  if (!p)
    die(e.message);
  Timing tm = {.started = now_ns(), .current = -1};
  Observer ob = {.begin = on_stage, .context = &tm};
  if (!emit_observed(p, find_target("x86_64-linux"), &o, &e, &ob))
    die(e.message);
  double t1 = now_ns();
  *compile_ms = (t1 - t0) / 1e6;
  *witness_ms = tm.stage[STAGE_CHECK] / 1e6;
  *spills = ob.spilled;
  if (!run_load(out, &o, NULL, 0))
    die("run_load failed");
  printf("op %-8s  compile %6.3f ms  witness %6.3f ms  spills %u  text %zu B\n",
         name, *compile_ms, *witness_ms, *spills, out->size);
  (void)fn_idx;
  free_object(&o);
  release(p);
}

int main(int argc, char **argv) {
  if (argc < 2)
    die("usage: bench_bytes CPP_DYLIB [ROUNDS]");
  unsigned rounds = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 7;
  if (!rounds || rounds > MAX_ROUNDS)
    die("invalid rounds (1..15)");
  alarm(60);

  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!lib)
    die(dlerror());
  ScanFn cpp_find = NULL, cpp_count = NULL;
  CmpFn cpp_eq = NULL, cpp_prefix = NULL;
  PutFn cpp_put = NULL;
  void *s1 = dlsym(lib, "cpp_find_byte"), *s2 = dlsym(lib, "cpp_count_byte"),
       *s3 = dlsym(lib, "cpp_eq_bytes"), *s4 = dlsym(lib, "cpp_prefix_bytes"),
       *s5 = dlsym(lib, "cpp_put_bytes");
  if (!s1 || !s2 || !s3 || !s4 || !s5)
    die("missing C++ symbols");
  memcpy(&cpp_find, &s1, sizeof s1);
  memcpy(&cpp_count, &s2, sizeof s2);
  memcpy(&cpp_eq, &s3, sizeof s3);
  memcpy(&cpp_prefix, &s4, sizeof s4);
  memcpy(&cpp_put, &s5, sizeof s5);

  static Loaded l_find, l_count, l_eq, l_pfx, l_put;
  double cm, wm;
  uint32_t sp;
  extract_op("find",
             "import std::text fn f(b:u8[],t:u8,from:u64)->u64{"
             "text::find_byte(b,t,from).index} fn main()->u64{0}",
             0, &l_find, &cm, &wm, &sp);
  extract_op("count",
             "import std::text fn f(b:u8[],t:u8,from:u64)->u64{"
             "text::count_byte(b,t,from)} fn main()->u64{0}",
             0, &l_count, &cm, &wm, &sp);
  extract_op("equals",
             "import std::text fn f(a:u8[],b:u8[])->u64{"
             "if text::equals(a,b){return 1} 0} fn main()->u64{0}",
             0, &l_eq, &cm, &wm, &sp);
  extract_op("prefix",
             "import std::text fn f(a:u8[],b:u8[])->u64{"
             "if text::starts_with(a,b){return 1} 0} fn main()->u64{0}",
             0, &l_pfx, &cm, &wm, &sp);
  extract_op("put",
             "import std::text fn f(a:mut u8[],at:u64,b:u8[])->u64{"
             "if text::put(a,at,b){return 1} 0} fn main()->u64{0}",
             0, &l_put, &cm, &wm, &sp);

  ScanFn ery_find = NULL, ery_count = NULL;
  CmpFn ery_eq = NULL, ery_pfx = NULL;
  PutFn ery_put = NULL;
  /* User function `f` is always the penultimate function, right before `main`. */
  void *ef = l_find.text + l_find.entry[l_find.functions - 2],
       *ec = l_count.text + l_count.entry[l_count.functions - 2],
       *ee = l_eq.text + l_eq.entry[l_eq.functions - 2],
       *ep = l_pfx.text + l_pfx.entry[l_pfx.functions - 2],
       *eu = l_put.text + l_put.entry[l_put.functions - 2];
  memcpy(&ery_find, &ef, sizeof ef);
  memcpy(&ery_count, &ec, sizeof ec);
  memcpy(&ery_eq, &ee, sizeof ee);
  memcpy(&ery_pfx, &ep, sizeof ep);
  memcpy(&ery_put, &eu, sizeof eu);

  static uint8_t buf_a[MAX_BUF], buf_b[MAX_BUF], buf_dst[MAX_BUF];
  for (size_t i = 0; i < MAX_BUF; i++) {
    buf_a[i] = (uint8_t)('a' + (i % 26));
    buf_b[i] = buf_a[i];
  }

  uint8_t *far = malloc(3 * (size_t)FAR);
  if (!far)
    die("no memory");
  for (size_t i = 0; i < 2 * (size_t)FAR; i++) /* every slice alike */
    far[i] = (uint8_t)('a' + (i % PIECE) % 26);
  memset(far + 2 * (size_t)FAR, 0, FAR);


  static const struct {
    const char *label;
    uint64_t len, off, mode; /* mode: 0=miss/eq, 1=early, 2=sustained */
  } cases[] = {
      {"len=0", 0, 0, 0},
      {"len=15 unalign+3", 15, 3, 0},
      {"len=16 align+0", 16, 0, 0},
      {"len=17 unalign+1", 17, 1, 0},
      {"len=31 unalign+7", 31, 7, 0},
      {"len=32 align+0", 32, 0, 0},
      {"len=33 unalign+15", 33, 15, 0},
      {"len=64 align+0", 64, 0, 0},
      {"len=65 unalign+1", 65, 1, 0},
      {"len=4096 early", 4096, 0, 1},
      {"len=4096 miss/eq", 4096, 0, 0},
      {"len=4096 unalign+13", 4096, 13, 0},
      {"len=65536 miss/eq", 65536, 0, 0},
      {"len=65536 unalign+7", 65536, 7, 0},
      {"len=65536 early", 65536, 0, 1},
      {"32 MiB by 1 MiB", PIECE, 0, 2},
  };

  printf("\n%-20s %-6s  %10s %10s  %8s %8s  %s\n", "case", "op", "ery ns",
         "cpp ns", "ery GB/s", "cpp GB/s", "ery/cpp");
  for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
    uint64_t n = cases[c].len, off = cases[c].off;
    const bool sustained = cases[c].mode == 2;
    const size_t step = sustained ? PIECE : 0;
    uint8_t *a = sustained ? far : buf_a + off,
            *b = sustained ? far + FAR : buf_b + off,
            *d = sustained ? far + 2 * (size_t)FAR : buf_dst + off;
    uint8_t target = cases[c].mode == 1 ? (uint8_t)'!' : (uint8_t)'~';
    if (cases[c].mode == 1 && n > 3) {
      a[3] = '!';
      b[3] = '?';
    }
    uint64_t iters = sustained     ? PIECES
                     : n >= 65536 ? 5000
                     : n >= 4096  ? 40000
                                  : 200000;
    uint64_t e_want_find = ref_find(a, n, target, 0),
             e_want_cnt = ref_count(a, n, (uint8_t)'a', 0),
             e_want_eq = ref_eq(a, n, b, n),
             e_want_pfx = ref_prefix(a, n, b, n > 0 ? n : 0);

    for (unsigned op = 0; op < 5; op++) {
      const char *oname = op == 0   ? "find"
                          : op == 1 ? "count"
                          : op == 2 ? "eq"
                          : op == 3 ? "prefix"
                                    : "put";
      double ts[2][MAX_ROUNDS];
      volatile uint64_t sink = 0;
      for (unsigned r = 0; r <= rounds; r++) {
        for (unsigned v = 0; v < 2; v++) {
          unsigned side = (r + v) & 1;
          uint64_t got = 0;
          const uint8_t *x = a, *y = b;
          uint8_t *z = d;
          double t0 = now_ns();
          if (op == 0) {
            ScanFn fn = side ? cpp_find : ery_find;
            for (uint64_t k = 0; k < iters; k++, x += step, y += step, z += step)
              got = fn(x, n, target, 0);
            if (got != e_want_find)
              die("find mismatch");
          } else if (op == 1) {
            ScanFn fn = side ? cpp_count : ery_count;
            for (uint64_t k = 0; k < iters; k++, x += step, y += step, z += step)
              got = fn(x, n, (uint8_t)'a', 0);
            if (got != e_want_cnt)
              die("count mismatch");
          } else if (op == 2) {
            CmpFn fn = side ? cpp_eq : ery_eq;
            for (uint64_t k = 0; k < iters; k++, x += step, y += step, z += step)
              got = fn(x, n, y, n);
            if (got != e_want_eq)
              die("eq mismatch");
          } else if (op == 3) {
            CmpFn fn = side ? cpp_prefix : ery_pfx;
            for (uint64_t k = 0; k < iters; k++, x += step, y += step, z += step)
              got = fn(x, n, y, n);
            if (got != e_want_pfx)
              die("prefix mismatch");
          } else {
            PutFn fn = side ? cpp_put : ery_put;
            for (uint64_t k = 0; k < iters; k++, x += step, y += step, z += step)
              got = fn(z, n, 0, x, n);
            if (got != 1 ||
                (n && memcmp(d, a, (size_t)n * (sustained ? PIECES : 1)) != 0))
              die("put mismatch");
          }
          double dt = (now_ns() - t0) / (double)iters;
          sink += got;
          if (r)
            ts[side][r - 1] = dt;
        }
      }
      (void)sink;
      qsort(ts[0], rounds, sizeof *ts[0], cmp_double);
      qsort(ts[1], rounds, sizeof *ts[1], cmp_double);
      double em = ts[0][rounds / 2], cm_ns = ts[1][rounds / 2];
      const double times = cm_ns > 0 ? em / cm_ns : 0.0;
      if (!n || (cases[c].mode == 1 && op != 1 && op != 4))
        printf("%-20s %-6s  %10.2f %10.2f  %8s %8s  %6.2fx\n", cases[c].label,
               oname, em, cm_ns, "-", "-", times);
      else
        printf("%-20s %-6s  %10.2f %10.2f  %8.2f %8.2f  %6.2fx\n",
               cases[c].label, oname, em, cm_ns, (double)n / em,
               (double)n / cm_ns, times);
    }
    if (cases[c].mode == 1 && n > 3) {
      a[3] = (uint8_t)('a' + (3 % 26));
      b[3] = a[3];
    }
  }
  (void)run_call;
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  printf("\npeak RSS: %ld KiB, of which the buffers are %d\n",
         ru.ru_maxrss / 1024, 3 * (FAR / 1024));
  free(far);
  return 0;
}
#else
int main(void) {
  (void)die;
  (void)now_ns;
  (void)cmp_double;
  (void)on_stage;
  die("only on x86-64");
}
#endif
