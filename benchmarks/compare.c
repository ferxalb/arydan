/* Interleaved A/B comparison of two builds on one POSIX host.

   compare core BASE_CORE BASE_SRC NEW_CORE NEW_SRC SAMPLES MILLIS RAW_CSV
   [CASE] compare cli BASE_ERYDAN NEW_ERYDAN SOURCE_DIR WORK_DIR SAMPLES RAW_CSV

   Each sample is a fresh process. Samples alternate which side runs first and
   one unrecorded pair warms the caches. The ratio column is new over base: the
   median of paired ratios with a 95% bootstrap interval. */
#define _DEFAULT_SOURCE
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { MAX = 101, BOOT = 4000, DEADLINE = 120 };
typedef struct {
  double wall[MAX], cpu[MAX], rss[MAX];
  uint64_t allocations, heap;
  char digest[32];
} Side;

static void die(const char *what) {
  fprintf(stderr, "compare: %s\n", what);
  exit(1);
}
static uint64_t seed = 1;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static int order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
static void sorted(const double *in, double *out, unsigned n) {
  memcpy(out, in, n * sizeof *out);
  qsort(out, n, sizeof *out, order);
}
static double quantile(const double *s, unsigned n, double q) {
  double at = q * (n - 1);
  unsigned low = (unsigned)at, high = low + 1 < n ? low + 1 : low;
  return s[low] + (s[high] - s[low]) * (at - low);
}
/* Median, p95 and interquartile range relative to the median. */
static void summary(const double *v, unsigned n, double *mid, double *tail,
                    double *spread) {
  double s[MAX];
  sorted(v, s, n);
  *mid = quantile(s, n, .5);
  *tail = quantile(s, n, .95);
  *spread = *mid > 0 ? (quantile(s, n, .75) - quantile(s, n, .25)) / *mid : 0;
}
static void paired(const double *base, const double *new_, unsigned n,
                   double *mid, double *low, double *high) {
  static double boot[BOOT];
  double r[MAX], s[MAX];
  for (unsigned i = 0; i < n; i++)
    r[i] = base[i] > 0 ? new_[i] / base[i] : 1;
  sorted(r, s, n);
  *mid = quantile(s, n, .5);
  for (unsigned b = 0; b < BOOT; b++) {
    double draw[MAX];
    for (unsigned i = 0; i < n; i++)
      draw[i] = r[pick(n)];
    qsort(draw, n, sizeof *draw, order);
    boot[b] = quantile(draw, n, .5);
  }
  qsort(boot, BOOT, sizeof *boot, order);
  *low = quantile(boot, BOOT, .025);
  *high = quantile(boot, BOOT, .975);
}
/* Runs argv, capturing stdout. Reports wall and CPU milliseconds and peak KiB
   of the direct child. */
static void run(char *const argv[], char *out, size_t cap, double *wall,
                double *cpu, double *rss) {
  int fd[2];
  if (pipe(fd))
    die("pipe");
  struct timespec a, b;
  clock_gettime(CLOCK_MONOTONIC, &a);
  pid_t child = fork();
  if (child < 0)
    die("fork");
  if (!child) {
    if (dup2(fd[1], 1) < 0)
      _exit(126);
    close(fd[0]);
    close(fd[1]);
    alarm(DEADLINE);
    execv(argv[0], argv);
    _exit(127);
  }
  close(fd[1]);
  size_t used = 0;
  char sink[512];
  for (;;) {
    ssize_t got = used + 1 < cap ? read(fd[0], out + used, cap - used - 1)
                                 : read(fd[0], sink, sizeof sink);
    if (got <= 0)
      break;
    if (used + 1 < cap)
      used += (size_t)got;
  }
  out[used] = 0;
  close(fd[0]);
  int status;
  struct rusage use;
  if (wait4(child, &status, 0, &use) != child || !WIFEXITED(status) ||
      WEXITSTATUS(status) > 1)
    die(argv[0]);
  clock_gettime(CLOCK_MONOTONIC, &b);
  *wall = (double)(b.tv_sec - a.tv_sec) * 1e3 +
          (double)(b.tv_nsec - a.tv_nsec) / 1e6;
  *cpu = (double)(use.ru_utime.tv_sec + use.ru_stime.tv_sec) * 1e3 +
         (double)(use.ru_utime.tv_usec + use.ru_stime.tv_usec) / 1e3;
  *rss = (double)use.ru_maxrss;
}
static void line(const char *label, const Side *s, unsigned n,
                 const char *unit) {
  double a, b, at, bt, as, bs, ratio, low, high, ca, cb, x, y, ra, rb;
  summary(s[0].wall, n, &a, &at, &as);
  summary(s[1].wall, n, &b, &bt, &bs);
  summary(s[0].cpu, n, &ca, &x, &y);
  summary(s[1].cpu, n, &cb, &x, &y);
  summary(s[0].rss, n, &ra, &x, &y);
  summary(s[1].rss, n, &rb, &x, &y);
  paired(s[0].wall, s[1].wall, n, &ratio, &low, &high);
  printf("%-22s %s median %11.3f -> %11.3f  p95 %11.3f -> %11.3f  iqr %4.1f%% "
         "%4.1f%%  cpu %11.3f -> %11.3f  ratio %.3f [%.3f, %.3f]  rss %.0f -> "
         "%.0f KiB",
         label, unit, a, b, at, bt, 100 * as, 100 * bs, ca, cb, ratio, low,
         high, ra, rb);
  if (s[0].digest[0])
    printf("  allocs %" PRIu64 " -> %" PRIu64 "  heap %" PRIu64 " -> %" PRIu64,
           s[0].allocations, s[1].allocations, s[0].heap, s[1].heap);
  putchar('\n');
  fflush(stdout);
}
static void record(FILE *raw, const char *label, const Side *s, unsigned n) {
  for (unsigned v = 0; v < 2; v++)
    for (unsigned i = 0; i < n; i++)
      fprintf(raw, "%s,%s,%u,%.6f,%.6f,%.0f\n", label, v ? "new" : "base", i,
              s[v].wall[i], s[v].cpu[i], s[v].rss[i]);
}
static int core(char **argv, const char *only) {
  char *bin[2] = {argv[2], argv[4]}, *src[2] = {argv[3], argv[5]};
  unsigned n = (unsigned)strtoul(argv[6], NULL, 10);
  char *millis = argv[7];
  FILE *raw = fopen(argv[8], "w");
  if (!raw || n < 2 || n > MAX)
    die("arguments");
  fputs("case,side,sample,wall_ns_per_op,cpu_ns_per_op,peak_rss_kib\n", raw);
  static char list[4096];
  double w, c, r;
  run((char *[]){bin[1], "--list", NULL}, list, sizeof list, &w, &c, &r);
  char *rest = list, *row;
  while ((row = strtok_r(rest, "\n", &rest))) {
    char *words = row, *name = strtok_r(words, " ", &words), *stage;
    while ((stage = strtok_r(words, " ", &words))) {
      char label[128];
      snprintf(label, sizeof label, "%s/%s", name, stage);
      if (!strstr(label, only))
        continue;
      static Side s[2];
      memset(s, 0, sizeof s);
      for (unsigned k = 0; k <= n; k++)
        for (unsigned j = 0; j < 2; j++) {
          unsigned v = (j + k) % 2;
          char out[256], digest[32];
          run((char *[]){bin[v], src[v], name, stage, millis, NULL}, out,
              sizeof out, &w, &c, &r);
          double ns, cpu, rss;
          uint64_t allocations, heap;
          if (sscanf(out, "%lf %lf %" SCNu64 " %" SCNu64 " %lf %31s", &ns, &cpu,
                     &allocations, &heap, &rss, digest) != 6)
            die("bad sample");
          if (!k)
            continue;
          s[v].wall[k - 1] = ns;
          s[v].cpu[k - 1] = cpu;
          s[v].rss[k - 1] = rss;
          s[v].allocations = allocations;
          s[v].heap = heap;
          memcpy(s[v].digest, digest, sizeof digest);
        }
      if (strcmp(s[0].digest, s[1].digest))
        die("behavior differs between builds");
      line(label, s, n, "ns");
      record(raw, label, s, n);
    }
  }
  return fclose(raw) ? 1 : 0;
}
static int cli(char **argv) {
  char *bin[2] = {argv[2], argv[3]};
  const char *src = argv[4], *work = argv[5];
  unsigned n = (unsigned)strtoul(argv[6], NULL, 10);
  FILE *raw = fopen(argv[7], "w");
  if (!raw || n < 2 || n > MAX)
    die("arguments");
  fputs("case,side,sample,wall_ms,cpu_ms,peak_rss_kib\n", raw);
  char answer[4096], nested[4096], built[2][4096];
  snprintf(answer, sizeof answer, "%s/examples/answer.ery", src);
  snprintf(nested, sizeof nested, "%s/examples/memory/nested.ery", src);
  for (unsigned v = 0; v < 2; v++)
    snprintf(built[v], sizeof built[v], "%s/built-%u", work, v);
  static const char *const names[] = {"cli/version", "cli/check", "cli/run",
                                      "cli/build-O0", "cli/build-O2"};
  for (unsigned t = 0; t < 5; t++) {
    static Side s[2];
    memset(s, 0, sizeof s);
    for (unsigned k = 0; k <= n; k++)
      for (unsigned j = 0; j < 2; j++) {
        unsigned v = (j + k) % 2;
        char *version[] = {bin[v], "--version", NULL};
        char *check[] = {bin[v], "check", nested, "--json", NULL};
        char *run_[] = {bin[v], "run", nested, "--json", NULL};
        char *build[] = {bin[v],  "build",  nested,  "--backend",        "c",
                         "--out", built[v], "--opt", t == 3 ? "0" : "2", NULL};
        char *const *args = t == 0   ? version
                            : t == 1 ? check
                            : t == 2 ? run_
                                     : build;
        char out[512];
        double w, c, r;
        unlink(built[v]);
        run(args, out, sizeof out, &w, &c, &r);
        if (t >= 3 && access(built[v], X_OK))
          die("build failed");
        if (!k)
          continue;
        s[v].wall[k - 1] = w;
        s[v].cpu[k - 1] = c;
        s[v].rss[k - 1] = r;
      }
    line(names[t], s, n, "ms");
    record(raw, names[t], s, n);
  }
  return fclose(raw) ? 1 : 0;
}
int main(int argc, char **argv) {
  if ((argc == 9 || argc == 10) && !strcmp(argv[1], "core"))
    return core(argv, argc == 10 ? argv[9] : "");
  if (argc == 8 && !strcmp(argv[1], "cli"))
    return cli(argv);
  die("usage");
  return 2;
}
