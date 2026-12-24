/* The machine code of the native backend against C at matched semantics, for
   the scalar kernels. See README.md.

   bench_native EMITTER SOURCE_DIR WORK_DIR ROUNDS CC [CC]

   Every side is a function in this process, called through a pointer with the
   same two arguments: the native code mapped by tests/differential/run.h, and
   the emitted and the handwritten C of each compiler as shared objects, at -O0
   and at -O2. No compiler sees the arguments and no process start is timed. The
   sides take turns to go first, after one round to warm up. */
#define _DEFAULT_SOURCE
#include "../tests/differential/run.h"
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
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
static const struct {
  const char *name;
  unsigned function;
  uint64_t n, seed;
} cases[] = {{"mix", 0, 10000000, 12345},
             {"gcd", 1, 750000, 7919},
             {"primes", 1, 1000000, 1},
             {"collatz", 0, 150000, 1}};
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
int main(int argc, char **argv) {
  if (argc < 6 || argc > 5 + COMPILERS)
    die("usage: bench_native EMITTER SOURCE_DIR WORK_DIR ROUNDS CC [CC]");
  unsigned rounds = (unsigned)strtoul(argv[4], NULL, 10),
           sides = 1 + (unsigned)(argc - 5) * 4;
  if (!rounds || rounds > ROUNDS || mkdir(argv[3], 0700))
    die("the work directory must not exist");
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
    Program *p = compile(source, bytes, &e);
    if (!p || !emit_native(p, find_target("x86_64-linux"), &o, &e))
      die(e.message);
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
                  "uint64_t kernel(uint64_t,uint64_t);\n"
                  "uint64_t kernel(uint64_t n,uint64_t s){return f%u(n,s);}\n",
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
      tool((char *[]){cc, "-std=c17", fast ? "-O2" : "-O0", "-fPIC", "-shared",
                      "-w", "-DBOUNDS", include, shared, "-o", object, NULL});
      void *library = dlopen(object, RTLD_NOW | RTLD_LOCAL),
           *symbol = library ? dlsym(library, "kernel") : NULL;
      if (!symbol)
        die("cannot load a unit");
      memcpy(&kernel[s], &symbol, sizeof symbol);
      const char *base = strrchr(cc, '/');
      snprintf(label[s], sizeof label[s], "%s %s, %s C", base ? base + 1 : cc,
               fast ? "-O2" : "-O0", written ? "handwritten" : "emitted");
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
           ", native text %zu B\n",
           cases[c].name, cases[c].n, cases[c].seed, want, loaded.size);
    for (unsigned s = 0; s < sides; s++) {
      qsort(spent[s], rounds, sizeof *spent[s], order);
      printf("  %-28s median %8.2f ms  min %8.2f  native/this %.2f\n", label[s],
             spent[s][rounds / 2], spent[s][0],
             spent[0][rounds / 2] / spent[s][rounds / 2]);
    }
  }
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
