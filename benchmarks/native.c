/* The machine code of the native backend against C at matched semantics, for
   every kernel, and what each kind of allocation costs. See README.md.

   bench_native EMITTER SOURCE_DIR WORK_DIR ROUNDS CC [CC]

   Every side is a function in this process, called through a pointer with the
   same two arguments: the native code mapped by tests/differential/run.h, and
   the emitted and the handwritten C of each compiler as shared objects, at -O0
   and at -O2. No compiler sees the arguments and no process start is timed. The
   sides take turns to go first, after one round to warm up. */
#define _DEFAULT_SOURCE
#include "../tests/differential/run.h"
#include "backend/native/native.h"
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum { ROUNDS = 51, COMPILERS = 2, SIDES = 1 + COMPILERS * 4 };
static void die(const char *what) {
  fprintf(stderr, "native: %s\n", what);
  exit(1);
}
static void tool(char *const argv[]) {
  pid_t child = fork();
  if (!child) {
    alarm(60);
    execv(argv[0], argv);
    _exit(127);
  }
  int status;
  if (child < 0 || waitpid(child, &status, 0) != child || status)
    die("a tool failed");
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static int order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
typedef struct {
  double started, stage[STAGES];
  int current;
} ObsTime;
static void obs_begin(void *ctx, Stage s) {
  ObsTime *t = ctx;
  double tnow = now();
  if (t->current >= 0 && t->current < STAGES)
    t->stage[t->current] += tnow - t->started;
  t->current = (int)s;
  t->started = tnow;
}
static const struct {
  const char *name;
  unsigned function;
  uint64_t n, seed;
} cases[] = {{"mix", 0, 10000000, 12345}, {"gcd", 1, 750000, 7919},
             {"primes", 1, 1000000, 1},   {"collatz", 0, 150000, 1},
             {"scan", 1, 150, 7},         {"bytes", 1, 300, 7},
             {"stencil", 0, 3000, 7},     {"lend", 1, 2000, 7},
             {"split", 1, 4000, 7},       {"churn", 0, 400000, 7},
             {"relay", 2, 1500000, 7},    {"parcel", 2, 800000, 7}};
typedef uint64_t Kernel(uint64_t, uint64_t);
#if RUNS_NATIVE
static uint64_t native(const Loaded *l, unsigned function, uint64_t n,
                       uint64_t seed) {
  uint64_t arguments[8] = {n, seed};
  Outcome o = run_call(l, l->entry[function], arguments);
  if (o.trapped || o.broken)
    die("the native code trapped");
  return o.value;
}
/* One pair of allocation and release for each iteration, in a region or owned,
   for sizes that lie in a block and for one that has a mapping of its own. */
static void allocations(unsigned rounds) {
  static const struct {
    const char *text, *name;
  } forms[] = {
      {"fn f(n:u64,m:u64)->u64{let mut i=0 while i<n{i=i+1} m}", "loop alone"},
      {"fn f(n:u64,m:u64)->u64{let mut i=0 while i<n{region{let b=alloc(m) "
       "i=i+1}} m}",
       "region and buffer"},
      {"fn f(n:u64,m:u64)->u64{let mut i=0 while i<n{let b=own(m) i=i+1} m}",
       "owned buffer"}};
  static const uint64_t sizes[] = {0, 8, 128, 129, 65536};
  enum { TIMES = 20000 };
  for (unsigned k = 0; k < sizeof forms / sizeof *forms; k++) {
    static Loaded loaded;
    char text[400];
    snprintf(text, sizeof text, "%s fn main()->u64{f(1,1)}", forms[k].text);
    Error e;
    Object o;
    Program *p = compile((const unsigned char *)text, strlen(text), &e);
    if (!p || !emit_native(p, find_target("x86_64-linux"), &o, &e) ||
        !run_load(&loaded, &o, NULL, 0))
      die("cannot build the allocations");
    free_object(&o);
    release(p);
    printf("%s, ns each:", forms[k].name);
    for (unsigned s = 0; s < sizeof sizes / sizeof *sizes; s++) {
      double spent[ROUNDS];
      for (unsigned r = 0; r < rounds; r++) {
        double a = now();
        native(&loaded, 0, TIMES, sizes[s]);
        spent[r] = (now() - a) * 1e6 / (double)TIMES;
      }
      qsort(spent, rounds, sizeof *spent, order);
      printf("  %" PRIu64 " elements %.1f", sizes[s], spent[rounds / 2]);
    }
    putchar('\n');
  }
}
int main(int argc, char **argv) {
  if (argc < 6 || argc > 5 + COMPILERS)
    die("usage: bench_native EMITTER SOURCE_DIR WORK_DIR ROUNDS CC [CC]");
  unsigned rounds = (unsigned)strtoul(argv[4], NULL, 10),
           sides = 1 + (unsigned)(argc - 5) * 4;
  if (!rounds || rounds > ROUNDS || mkdir(argv[3], 0700))
    die("the work directory must not exist");
  allocations(rounds);
  for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
    static unsigned char source[BYTES + 1];
    static Loaded loaded;
    char ery[4096], unit[4096], shared[4200];
    snprintf(ery, sizeof ery, "%s/kernels/%s.ery", argv[2], cases[c].name);
    FILE *f = fopen(ery, "rb");
    size_t bytes = f ? fread(source, 1, sizeof source, f) : 0;
    if (!f || fclose(f))
      die("cannot read a kernel");
    Error e;
    Object o;
    double tc0 = now();
    Program *p = compile(source, bytes, &e);
    ObsTime ot = {.started = now(), .current = -1};
    Observer ob = {.begin = obs_begin, .context = &ot};
    if (!p || !emit_observed(p, find_target("x86_64-linux"), &o, &e, &ob))
      die(e.message);
    double tc1 = now();
    if (!run_load(&loaded, &o, NULL, 0))
      die("cannot map the code");
    free_object(&o);
    release(p);
    snprintf(unit, sizeof unit, "%s/%s.c", argv[3], cases[c].name);
    tool((char *[]){argv[1], "--emit", ery, unit, NULL});
    Kernel *kernel[SIDES] = {0};
    char label[SIDES][64] = {"native"};
    for (unsigned s = 1; s < sides; s++) {
      char *cc = argv[5 + (s - 1) / 4];
      bool written = (s - 1) & 1, fast = (s - 1) & 2;
      char *include = malloc(8300);
      if (!include)
        die("memory");
      /* Both units have a function of their own for the kernel. */
      snprintf(shared, sizeof shared, "%s/%s-%u.c", argv[3], cases[c].name, s);
      f = fopen(shared, "wx");
      if (!f ||
          fprintf(f,
                  "#define main unit_main\n#include \"%s%s%s%s\"\n#undef main\n"
                  "#ifdef __cplusplus\nextern \"C\" {\n#endif\n"
                  "uint64_t kernel(uint64_t,uint64_t);\n"
                  "uint64_t kernel(uint64_t n,uint64_t s){return f%u(n,s);}\n"
                  "#ifdef __cplusplus\n}\n#endif\n",
                  written ? argv[2] : unit, written ? "/kernels/" : "",
                  written ? cases[c].name : "", written ? ".c" : "",
                  cases[c].function) < 0 ||
          fclose(f))
        die("cannot write a unit");
      char *object = malloc(4200);
      if (!object)
        die("memory");
      snprintf(object, 4200, "%s/%s-%u.so", argv[3], cases[c].name, s);
      snprintf(include, 8300, "-I%s", argv[2]);
      const char *base = strrchr(cc, '/');
      const char *bname = base ? base + 1 : cc;
      const bool is_cpp = strstr(bname, "++") != NULL;
      if (is_cpp && written)
        tool((char *[]){cc, "-std=c++20", "-x", "c++", fast ? "-O3" : "-O0",
                        "-fPIC", "-shared", "-w", "-DBOUNDS", include, shared,
                        "-o", object, NULL});
      else
        tool((char *[]){cc, "-std=c17", "-x", "c",
                        fast ? (is_cpp ? "-O3" : "-O2") : "-O0", "-fPIC",
                        "-shared", "-w", "-DBOUNDS", include, shared, "-o",
                        object, NULL});
      void *library = dlopen(object, RTLD_NOW | RTLD_LOCAL),
           *symbol = library ? dlsym(library, "kernel") : NULL;
      if (!symbol)
        die("cannot load a unit");
      memcpy(&kernel[s], &symbol, sizeof symbol);
      snprintf(label[s], sizeof label[s], "%s %s, %s %s", bname,
               fast ? (is_cpp ? "-O3" : "-O2") : "-O0",
               written ? "handwritten" : "emitted",
               (is_cpp && written) ? "C++" : "C");
      free(include);
      free(object);
    }
    static double spent[SIDES][ROUNDS];
    uint64_t want = 0;
    for (unsigned r = 0; r <= rounds; r++)
      for (unsigned v = 0; v < sides; v++) {
        unsigned s = (v + r) % sides;
        double a = now();
        uint64_t got =
            s ? kernel[s](cases[c].n, cases[c].seed)
              : native(&loaded, cases[c].function, cases[c].n, cases[c].seed);
        double taken = now() - a;
        if (!r && !v)
          want = got;
        if (got != want)
          die("the results differ");
        if (r)
          spent[s][r - 1] = taken;
      }
    printf("%s: n=%" PRIu64 " seed=%" PRIu64 " result=%" PRIu64
           ", text %zu B, compile %.2f ms, witness %.2f ms, spills %u/%u\n",
           cases[c].name, cases[c].n, cases[c].seed, want, loaded.size,
           tc1 - tc0, ot.stage[STAGE_CHECK], ob.spilled, ob.values);
    for (unsigned s = 0; s < sides; s++) {
      qsort(spent[s], rounds, sizeof *spent[s], order);
      printf("  %-28s median %8.2f ms  min %8.2f  native/this %.2f\n", label[s],
             spent[s][rounds / 2], spent[s][0],
             spent[0][rounds / 2] / spent[s][rounds / 2]);
    }
  }
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
  printf("peak RSS: %ld KiB\n", ru.ru_maxrss / 1024);
  return 0;
}
#else
int main(void) {
  (void)now;
  (void)order;
  (void)tool;
  (void)cases;
  die("only on Linux on x86-64");
}
#endif
