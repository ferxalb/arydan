/* Scaling workloads: programs of about 1,000, 10,000 and 100,000 lines in
   several modules, made the same way on every run.

   scale LINES DIRECTORY [SAMPLES [native]]

   It writes the modules into DIRECTORY, which must not exist, then compiles
   them in process SAMPLES times and prints one line of measurements: the sizes
   of the program, its instances, the median time to compile and to emit C, the
   size of that C and the peak resident memory of this process. With `native` it
   makes machine code instead of C, and tells the time of each stage. Run one
   size in each process. */
#define _DEFAULT_SOURCE
#include "backend/native/native.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
enum { PER_FUNCTION = 20, PER_MODULE = 800, SAMPLES = 101 };
static void die(const char *what) {
  fprintf(stderr, "scale: %s\n", what);
  exit(1);
}
typedef struct {
  char text[BYTES + 1];
  size_t n;
  unsigned lines;
} Page;
/* One line. The formats are constants of this file. */
#define LINE(t, ...)                                                           \
  do {                                                                         \
    int wrote_ =                                                               \
        snprintf((t)->text + (t)->n, sizeof(t)->text - (t)->n, __VA_ARGS__);   \
    if (wrote_ < 0 || (size_t)wrote_ + 1 >= sizeof(t)->text - (t)->n)          \
      die("module too large");                                                 \
    (t)->n += (size_t)wrote_;                                                  \
    (t)->text[(t)->n++] = '\n';                                                \
    (t)->lines++;                                                              \
  } while (0)
/* Functions of loops, branches and arithmetic whose values stay small, and one
   generic that is used at two widths. */
static void module(Page *t, unsigned m, unsigned functions) {
  t->n = 0;
  t->lines = 0;
  LINE(t, "import base");
  for (unsigned k = 0; k < functions; k++) {
    LINE(t, "fn f%u(a:u64,b:u64)->u64{", k);
    LINE(t, "  let mut x=a");
    LINE(t, "  let mut y=b");
    for (unsigned j = 0; j < (PER_FUNCTION - 8) / 4; j++) {
      LINE(t, "  x=(x*%u+y)%%100003", 3 + (m + k + j) % 11);
      LINE(t, "  if x>%u{y=y+1}else{y=y+2}", 1000 * (1 + j));
      LINE(t, "  let c%u=base::mix(x,y)", j);
      LINE(t, "  y=c%u%%1009", j);
    }
    LINE(t, "  let mut i=0");
    LINE(t, "  while i<4{x=(x+i)%%100003 i=i+1}");
    LINE(t, "  x+y}");
  }
  LINE(t, "generic fn twice(v){v+v}");
  LINE(t, "pub fn all(a:u64)->u64{");
  LINE(t, "  let mut s=cast(u64,twice(3u8))+twice(a)");
  for (unsigned k = 0; k < functions; k++)
    LINE(t, "  s=(s+f%u(a,%u))%%100003", k, k);
  LINE(t, "  s}");
}
static void save(const char *directory, const char *name, const Page *t) {
  char path[4096];
  if (snprintf(path, sizeof path, "%s/%s.ery", directory, name) >=
      (int)sizeof path)
    die("path too long");
  FILE *f = fopen(path, "wbx");
  if (!f || fwrite(t->text, 1, t->n, f) != t->n || fclose(f))
    die("cannot write");
}
static Source keep(const char *name, const Page *t) {
  unsigned char *copy = malloc(t->n);
  char *own = name ? strdup(name) : NULL;
  if (!copy || (name && !own))
    die("memory");
  memcpy(copy, t->text, t->n);
  return (Source){own, copy, t->n};
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
/* The time of each stage of the native backend, over all functions. */
typedef struct {
  double spent[STAGES], since;
  Stage stage;
} Clock;
static void begin(void *context, Stage stage) {
  Clock *c = context;
  double t = now();
  if (c->since > 0)
    c->spent[c->stage] += t - c->since;
  c->stage = stage;
  c->since = stage == STAGES ? 0 : t;
}
static int order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
int main(int argc, char **argv) {
  if (argc < 3 || argc > 5 || (argc == 5 && strcmp(argv[4], "native")))
    die("usage: scale LINES DIRECTORY [SAMPLES [native]]");
  unsigned lines = (unsigned)strtoul(argv[1], NULL, 10);
  unsigned samples = argc >= 4 ? (unsigned)strtoul(argv[3], NULL, 10) : 5;
  unsigned count = (lines + PER_MODULE - 1) / PER_MODULE;
  if (!lines || !samples || samples > SAMPLES || count > MODULES - 2)
    die("out of range");
  if (mkdir(argv[2], 0700))
    die("the directory must not exist");
  static Source source[MODULES];
  static Page t, root;
  unsigned total = 0, sources = 1;
  size_t bytes = 0;
  t.n = 0;
  t.lines = 0;
  LINE(&t, "pub generic fn low(a,b){if a<b{return a} b}");
  LINE(&t, "pub fn mix(a:u64,b:u64)->u64{");
  LINE(&t, "  low(a,b)+cast(u64,low(7u8,9u8))+cast(u64,low(2u16,1u16))}");
  save(argv[2], "base", &t);
  total += t.lines;
  source[sources++] = keep("base", &t);
  for (unsigned m = 0; m < count; m++) {
    unsigned wanted =
        (lines - m * PER_MODULE < PER_MODULE ? lines - m * PER_MODULE
                                             : PER_MODULE) /
        PER_FUNCTION;
    char name[16];
    snprintf(name, sizeof name, "m%u", m);
    module(&t, m, wanted ? wanted : 1);
    save(argv[2], name, &t);
    total += t.lines;
    source[sources++] = keep(name, &t);
    LINE(&root, "import m%u", m);
  }
  LINE(&root, "fn main()->u64{");
  LINE(&root, "  let mut s=1");
  for (unsigned m = 0; m < count; m++)
    LINE(&root, "  s=m%u::all(s)", m);
  LINE(&root, "  s}");
  save(argv[2], "main", &root);
  total += root.lines;
  source[0] = keep(NULL, &root);
  for (unsigned k = 0; k < sources; k++)
    bytes += source[k].bytes;
  static double compiled[SAMPLES], emitted[SAMPLES];
  unsigned made = 0, instances = 0;
  bool direct = argc == 5;
  static double stage[STAGES][SAMPLES];
  uint32_t spilled = 0, placed = 0;
  long c_bytes = 0;
  uint64_t value = 0;
  for (unsigned s = 0; s < samples; s++) {
    Error e;
    double a = now();
    Program *p = compile_modules(source, sources, &e);
    double b = now();
    if (!p) {
      fprintf(stderr, "scale: E%03u %s in source %u at %u\n", e.code, e.message,
              e.source, e.at.start);
      return 1;
    }
    compiled[s] = b - a;
    if (direct) {
      Object o;
      if (!emit_native(p, find_target("x86_64-linux"), &o, &e))
        die(e.message);
      emitted[s] = now() - b;
      c_bytes = (long)o.size;
      free_object(&o);
      /* Once more with a clock, which takes some time itself. */
      Clock clock = {.since = 0};
      Observer watch = {.begin = begin, .context = &clock};
      if (!emit_observed(p, find_target("x86_64-linux"), &o, &e, &watch))
        die(e.message);
      free_object(&o);
      for (unsigned k = 0; k < STAGES; k++)
        stage[k][s] = clock.spent[k];
      spilled = watch.spilled;
      placed = watch.values;
    } else {
      FILE *c = tmpfile();
      if (!c || !emit_c(p, c) || fflush(c))
        die("cannot emit");
      emitted[s] = now() - b;
      c_bytes = ftell(c);
      fclose(c);
    }
    if (!s) {
      made = functions(p);
      for (unsigned k = 0; k < made; k++)
        instances += signature(p, k).specialized;
    }
    release(p);
  }
  struct rusage used;
  getrusage(RUSAGE_SELF, &used);
  long peak = used.ru_maxrss;
#ifdef __APPLE__
  peak /= 1024; /* bytes there, KiB elsewhere */
#endif
  /* Interpreting comes after the memory is read, which is the compiler's. */
  Error e;
  Program *p = compile_modules(source, sources, &e);
  if (!p || !evaluate(p, &value, &e))
    die("does not run");
  release(p);
  qsort(compiled, samples, sizeof *compiled, order);
  qsort(emitted, samples, sizeof *emitted, order);
  printf("lines %u modules %u bytes %zu functions %u instances %u "
         "compile_ms %.2f emit_ms %.2f %s_bytes %ld peak_kib %ld "
         "value %" PRIu64 "\n",
         total, sources, bytes, made, instances, compiled[samples / 2],
         emitted[samples / 2], direct ? "object" : "c", c_bytes, peak, value);
  if (direct) {
    static const char *const names[STAGES] = {"analyze", "allocate", "select",
                                              "encode",  "check",    "object"};
    for (unsigned k = 0; k < STAGES; k++) {
      qsort(stage[k], samples, sizeof *stage[k], order);
      printf("%s_ms %.2f ", names[k], stage[k][samples / 2]);
    }
    printf("places %u spilled %u\n", placed, spilled);
  }
  for (unsigned k = 0; k < sources; k++) {
    free((void *)source[k].name);
    free((void *)source[k].text);
  }
  return 0;
}
