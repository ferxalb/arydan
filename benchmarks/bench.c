/* Measures emitted Erydan against equivalent C on a POSIX host. See README.md.
   bench ERYDAN EMITTER CC SOURCE_DIR WORK_DIR */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _DEFAULT_SOURCE
#include "ir/internal.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { RUNS = 11, BUILDS = 5, DEADLINE = 60, REPEAT = 200, SIDES = 3 };
typedef struct {
  double ms[RUNS];
  double peak; /* MiB */
  unsigned n;
} Samples;

static void die(const char *what) {
  fprintf(stderr, "bench: %s\n", what);
  exit(1);
}
static void path(char *out, size_t cap, const char *a, const char *b,
                 const char *c) {
  if ((size_t)snprintf(out, cap, "%s%s%s", a, b, c) >= cap)
    die("path too long");
}
/* Runs argv with a deadline, captures stdout in a file and records one sample.
 */
static void run(char *const argv[], const char *out, Samples *s) {
  struct timespec a, b;
  clock_gettime(CLOCK_MONOTONIC, &a);
  pid_t child = fork();
  if (child < 0)
    die("fork");
  if (!child) {
    int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || dup2(fd, 1) < 0)
      _exit(126);
    alarm(DEADLINE);
    execv(argv[0], argv);
    _exit(127);
  }
  int status;
  struct rusage use;
  if (wait4(child, &status, 0, &use) != child || !WIFEXITED(status) ||
      WEXITSTATUS(status)) {
    fprintf(stderr, "status %d:", status);
    for (char *const *arg = argv; *arg; arg++)
      fprintf(stderr, " %s", *arg);
    fputc('\n', stderr);
    die("child failed or timed out");
  }
  clock_gettime(CLOCK_MONOTONIC, &b);
  if (!s)
    return;
#ifdef __APPLE__
  double peak = (double)use.ru_maxrss / (1024 * 1024); /* bytes */
#else
  double peak = (double)use.ru_maxrss / 1024; /* KiB */
#endif
  if (peak > s->peak)
    s->peak = peak;
  s->ms[s->n++] = (double)(b.tv_sec - a.tv_sec) * 1e3 +
                  (double)(b.tv_nsec - a.tv_nsec) / 1e6;
}
static int order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
static void report(const char *label, Samples *s) {
  printf("  %-22s raw ms:", label);
  for (unsigned i = 0; i < s->n; i++)
    printf(" %.1f", s->ms[i]);
  qsort(s->ms, s->n, sizeof *s->ms, order);
  printf("\n  %-22s median %.1f ms, min %.1f, max %.1f, peak RSS %.1f MiB\n",
         "", s->ms[s->n / 2], s->ms[0], s->ms[s->n - 1], s->peak);
}
static void read_line(const char *file, char *out, size_t cap) {
  FILE *f = fopen(file, "rb");
  if (!f || !fgets(out, (int)cap, f) || fclose(f))
    die("no output");
}
static long size(const char *file) {
  struct stat st;
  if (stat(file, &st))
    die("missing artifact");
  return (long)st.st_size;
}
static double since(const struct timespec *a) {
  struct timespec b;
  clock_gettime(CLOCK_MONOTONIC, &b);
  return (double)(b.tv_sec - a->tv_sec) * 1e3 +
         (double)(b.tv_nsec - a->tv_nsec) / 1e6;
}
/* Front end and validator alone, without process startup: means of REPEAT. */
static void in_process(const char *file) {
  static unsigned char buf[BYTES + 1];
  FILE *f = fopen(file, "rb");
  if (!f)
    die("cannot read");
  size_t n = fread(buf, 1, sizeof buf, f);
  if (fclose(f))
    die("cannot read");
  struct timespec a;
  clock_gettime(CLOCK_MONOTONIC, &a);
  for (unsigned k = 0; k < REPEAT; k++) {
    Error e;
    Program *p = compile(buf, n, &e);
    if (!p)
      die("rejected source");
    release(p);
  }
  printf("  %-22s mean %.3f ms over %d\n", "compile, in process",
         since(&a) / (double)REPEAT, REPEAT);
  Error e;
  Program *p = compile(buf, n, &e);
  if (!p)
    die("rejected source");
  clock_gettime(CLOCK_MONOTONIC, &a);
  for (unsigned k = 0; k < REPEAT; k++)
    if (!validate(&p->ir))
      die("rejected EryIR");
  printf("  %-22s mean %.3f ms over %d\n", "validate, in process",
         since(&a) / (double)REPEAT, REPEAT);
  release(p);
}
static const struct {
  const char *name, *kernel, *n, *seed;
  unsigned sides; /* 3 adds C without index checks */
} cases[] = {{"mix", "f0", "20000000", "12345", 2},
             {"gcd", "f1", "1500000", "7919", 2},
             {"primes", "f1", "2000000", "1", 2},
             {"collatz", "f0", "300000", "1", 2},
             {"scan", "f1", "2000", "7", SIDES},
             {"stencil", "f0", "50000", "7", SIDES},
             {"churn", "f0", "3000000", "7", SIDES},
             {"lend", "f1", "30000", "7", SIDES},
             {"relay", "f2", "12000000", "7", SIDES},
             {"parcel", "f2", "8000000", "7", SIDES},
             {"split", "f1", "60000", "7", SIDES},
             {"bytes", "f1", "2000", "7", SIDES}};
static const char *const side_name[SIDES] = {"erydan", "baseline", "unchecked"};

int main(int argc, char **argv) {
  if (argc != 6)
    die("usage");
  char *cli = argv[1], *emitter = argv[2], *cc = argv[3];
  const char *source = argv[4], *work = argv[5];
  if (mkdir(work, 0700) && access(work, W_OK))
    die("work directory");
  char out[4096], log[4096];
  path(log, sizeof log, work, "/", "stdout.txt");
  Samples floor = {0};
  for (unsigned k = 0; k < RUNS; k++)
    run((char *[]){"/usr/bin/true", NULL}, log, &floor);
  printf("process floor, included in every process timing below\n");
  report("/usr/bin/true", &floor);
  for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
    char ery[4096], base[4096], unit[4096], include[4096], harness[4096],
        kernel[64], exe[SIDES][4096], units[2][4200], built[4096];
    path(ery, sizeof ery, source, "/kernels/", cases[c].name);
    path(base, sizeof base, ery, ".c", "");
    path(ery + strlen(ery), sizeof ery - strlen(ery), ".ery", "", "");
    path(unit, sizeof unit, work, "/", "unit.c");
    path(include, sizeof include, "-I", source, "");
    path(harness, sizeof harness, source, "/", "harness.c");
    path(kernel, sizeof kernel, "-DKERNEL=", cases[c].kernel, "");
    path(built, sizeof built, work, "/", "product");
    run((char *[]){emitter, "--emit", ery, unit, NULL}, log, NULL);
    path(units[0], sizeof units[0], "-DUNIT=\"", unit, "\"");
    path(units[1], sizeof units[1], "-DUNIT=\"", base, "\"");
    printf("\n%s: n=%s seed=%s, source %ld B erydan, %ld B C\n", cases[c].name,
           cases[c].n, cases[c].seed, size(ery), size(base));

    Samples check = {0}, product[2] = {0};
    for (unsigned k = 0; k < BUILDS; k++) {
      run((char *[]){cli, "check", ery, "--json", NULL}, log, &check);
      for (unsigned v = 0; v < 2; v++) {
        unlink(built);
        run((char *[]){cli, "build", ery, "--backend", "c", "--out", built,
                       "--opt", v ? "2" : "0", NULL},
            log, &product[v]);
      }
    }
    in_process(ery);
    report("erydan check", &check);
    report("erydan build --opt 0", &product[0]);
    report("erydan build (O2)", &product[1]);
    printf("  %-22s %ld B\n", "erydan build artifact", size(built));

    unsigned sides = cases[c].sides < SIDES ? cases[c].sides : SIDES;
    for (unsigned o = 0; o < 2; o++) {
      char *level = o ? "-O2" : "-O0";
      Samples build[SIDES] = {0}, exec[SIDES] = {0};
      for (unsigned v = 0; v < sides; v++)
        path(exe[v], sizeof exe[v], work, "/", side_name[v]);
      for (unsigned k = 0; k < BUILDS; k++)
        for (unsigned v = 0; v < sides; v++)
          run((char *[]){cc, "-std=c17", level, include, units[v != 0], kernel,
                         v == 2 ? "-DNO_BOUNDS" : "-DBOUNDS", harness, "-o",
                         exe[v], NULL},
              log, &build[v]);
      char first[SIDES][128];
      for (unsigned k = 0; k <= RUNS; k++)
        for (unsigned v = 0; v < sides; v++) {
          unsigned side = (v + k) % sides; /* rotate which runs first */
          path(out, sizeof out, work, "/", "run.out");
          run((char *[]){exe[side], (char *)cases[c].n, (char *)cases[c].seed,
                         NULL},
              out, k ? &exec[side] : NULL); /* the first pass warms up */
          if (!k)
            read_line(out, first[side], sizeof first[side]);
        }
      for (unsigned v = 1; v < sides; v++)
        if (strcmp(first[0], first[v]))
          die("results differ");
      printf(" %s, result %s", level, first[0]);
      for (unsigned v = 0; v < sides; v++) {
        char label[64];
        path(label, sizeof label, "compile ", side_name[v], " C");
        report(label, &build[v]);
      }
      for (unsigned v = 0; v < sides; v++) {
        char label[64];
        path(label, sizeof label, "run ", side_name[v], "");
        report(label, &exec[v]);
        printf("  %-22s %ld B\n", "artifact", size(exe[v]));
      }
    }
  }
  /* Front-end latency against program size. */
  static const unsigned terms[] = {1, 32, 1024};
  for (unsigned t = 0; t < 3; t++) {
    path(out, sizeof out, work, "/", "terms.ery");
    FILE *f = fopen(out, "wb");
    if (!f)
      die("cannot write");
    fputs("fn main()->u64{1", f);
    for (unsigned j = 1; j < terms[t]; j++)
      fputs("+1", f);
    fputs("}\n", f);
    if (fclose(f))
      die("cannot write");
    Samples check = {0};
    for (unsigned k = 0; k < RUNS; k++)
      run((char *[]){cli, "check", out, "--json", NULL}, log, &check);
    printf("\ncheck, %u terms\n", terms[t]);
    in_process(out);
    report("erydan check", &check);
  }
  return 0;
}
