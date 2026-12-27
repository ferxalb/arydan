/* Measurements for the ARM Lab, whole processes on one host.
   tooling/arm_lab.cmake prepares the programs and judges what this prints.

     arm_bench run ROUNDS WARMUPS EXPECTED_FILE INPUT_FILE LABEL=PROGRAM...
     arm_bench time -- COMMAND...
     arm_bench witness SOURCE TARGET

   run: every program reads INPUT_FILE as its standard input and must write the
   same bytes and end with 0, in every run. The bytes must also be those of
   EXPECTED_FILE, which comes from an engine that is not measured. The programs
   run one at a time and each round starts with another one. The first program
   is the reference of the ratios. time: one command, such as a compiler.
   witness: what the native backend spends on SOURCE for TARGET, in this
   process, which needs no host of that target. Each prints one line of JSON. */
#define _DEFAULT_SOURCE
#include "backend/native/native.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum {
  MOST_ROUNDS = 101,
  MOST_SIDES = 6,
  MOST_OUTPUT = 4096,
  DEADLINE = 60,
  SPREAD_LIMIT = 50 /* permille of the median, between the quartiles */
};
static void die(const char *what) {
  fprintf(stderr, "arm_bench: %s\n", what);
  exit(1);
}
static uint64_t now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t))
    die("no clock");
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
typedef struct {
  uint64_t ns, cpu_ns, rss_kib;
  size_t bytes;
  int status;
} Sample;
/* Runs argv with `input` as its standard input, and keeps what it writes. */
static Sample spawn(char *const argv[], const char *input, unsigned char *out) {
  int pipes[2];
  if (pipe(pipes))
    die("no pipe");
  const uint64_t started = now();
  const pid_t child = fork();
  if (child < 0)
    die("no process");
  if (!child) {
    const int in = open(input, O_RDONLY);
    if (in < 0 || dup2(in, 0) < 0 || dup2(pipes[1], 1) < 0)
      _exit(126);
    close(in);
    close(pipes[0]);
    close(pipes[1]);
    alarm(DEADLINE);
    execvp(argv[0], argv);
    _exit(127);
  }
  close(pipes[1]);
  Sample s = {0};
  unsigned char spare[512];
  for (;;) {
    const bool room = s.bytes < MOST_OUTPUT;
    const ssize_t n = read(pipes[0], room ? out + s.bytes : spare,
                           room ? MOST_OUTPUT - s.bytes : sizeof spare);
    if (n <= 0)
      break;
    if (room)
      s.bytes += (size_t)n;
  }
  close(pipes[0]);
  struct rusage used;
  int status;
  if (wait4(child, &status, 0, &used) != child)
    die("lost a process");
  s.ns = now() - started;
  s.status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  s.cpu_ns =
      ((uint64_t)used.ru_utime.tv_sec + (uint64_t)used.ru_stime.tv_sec) *
          1000000000u +
      ((uint64_t)used.ru_utime.tv_usec + (uint64_t)used.ru_stime.tv_usec) *
          1000u;
#ifdef __APPLE__
  s.rss_kib = (uint64_t)used.ru_maxrss / 1024u; /* bytes there */
#else
  s.rss_kib = (uint64_t)used.ru_maxrss;
#endif
  return s;
}
static int order(const void *a, const void *b) {
  const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}
static uint64_t at(const uint64_t *sorted, unsigned n, unsigned percent) {
  return sorted[(uint64_t)(n - 1) * percent / 100];
}
static size_t contents(const char *path, unsigned char *out) {
  FILE *f = fopen(path, "rb");
  if (!f)
    die("cannot read the expectation");
  const size_t n = fread(out, 1, MOST_OUTPUT, f);
  if (ferror(f) || fclose(f) || !n || n == MOST_OUTPUT)
    die("cannot read the expectation");
  return n;
}
/* A whole number from 1 to MOST_ROUNDS, with nothing before or behind it. */
static unsigned count_of(const char *text) {
  char *end;
  errno = 0;
  const unsigned long n = strtoul(text, &end, 10);
  if (*text < '0' || *text > '9' || *end || errno || !n || n > MOST_ROUNDS)
    die("counts of rounds and warmups are from 1 to 101");
  return (unsigned)n;
}
static void run(int argc, char **argv) {
  if (argc < 7 || argc > 6 + MOST_SIDES)
    die("usage: run ROUNDS WARMUPS EXPECTED INPUT LABEL=PROGRAM...");
  const unsigned rounds = count_of(argv[2]), warmups = count_of(argv[3]),
                 sides = (unsigned)(argc - 6);
  unsigned char want[MOST_OUTPUT], got[MOST_OUTPUT];
  const size_t wanted = contents(argv[4], want);
  char *program[MOST_SIDES];
  static uint64_t ns[MOST_SIDES][MOST_ROUNDS], cpu[MOST_SIDES][MOST_ROUNDS],
      ratio[MOST_SIDES][MOST_ROUNDS];
  uint64_t rss[MOST_SIDES] = {0};
  for (unsigned s = 0; s < sides; s++) {
    program[s] = strchr(argv[6 + s], '=');
    if (!program[s])
      die("a side is LABEL=PROGRAM");
    *program[s]++ = 0;
    if (strpbrk(argv[6 + s], "\"\\"))
      die("a label has no quote or backslash");
  }
  for (unsigned r = 0; r < warmups + rounds; r++)
    for (unsigned v = 0; v < sides; v++) {
      const unsigned s = (v + r) % sides;
      char *const command[] = {program[s], NULL};
      const Sample x = spawn(command, argv[5], got);
      if (x.status || x.bytes != wanted || memcmp(got, want, wanted)) {
        fprintf(stderr, "arm_bench: %s ended with %d or wrote other bytes\n",
                argv[6 + s], x.status);
        exit(1);
      }
      if (r < warmups)
        continue;
      ns[s][r - warmups] = x.ns;
      cpu[s][r - warmups] = x.cpu_ns;
      if (x.rss_kib > rss[s])
        rss[s] = x.rss_kib;
    }
  for (unsigned s = 0; s < sides; s++)
    for (unsigned r = 0; r < rounds; r++)
      ratio[s][r] = ns[s][r] * 1000u / (ns[0][r] ? ns[0][r] : 1);
  bool stable = rounds >= 7;
  printf("{\"rounds\":%u,\"warmups\":%u,\"sides\":{", rounds, warmups);
  for (unsigned s = 0; s < sides; s++) {
    qsort(ns[s], rounds, sizeof **ns, order);
    qsort(cpu[s], rounds, sizeof **cpu, order);
    qsort(ratio[s], rounds, sizeof **ratio, order);
    const uint64_t median = at(ns[s], rounds, 50),
                   spread = (at(ns[s], rounds, 75) - at(ns[s], rounds, 25)) *
                            1000u / (median ? median : 1);
    stable = stable && spread <= SPREAD_LIMIT;
    printf("%s\"%s\":{\"median_ns\":%" PRIu64 ",\"min_ns\":%" PRIu64
           ",\"p90_ns\":%" PRIu64 ",\"max_ns\":%" PRIu64
           ",\"spread_permille\":%" PRIu64 ",\"cpu_median_ns\":%" PRIu64
           ",\"peak_rss_kib\":%" PRIu64 ",\"ratio_permille\":%" PRIu64 "}",
           s ? "," : "", argv[6 + s], median, ns[s][0], at(ns[s], rounds, 90),
           ns[s][rounds - 1], spread, at(cpu[s], rounds, 50), rss[s],
           at(ratio[s], rounds, 50));
  }
  printf("},\"stable\":%s}\n", stable ? "true" : "false");
}
static void timed(int argc, char **argv) {
  if (argc < 4 || strcmp(argv[2], "--"))
    die("usage: time -- COMMAND...");
  unsigned char out[MOST_OUTPUT];
  const Sample x = spawn(argv + 3, "/dev/null", out);
  printf("{\"ns\":%" PRIu64 ",\"cpu_ns\":%" PRIu64 ",\"peak_rss_kib\":%" PRIu64
         ",\"status\":%d}\n",
         x.ns, x.cpu_ns, x.rss_kib, x.status);
  exit(x.status ? 1 : 0);
}
typedef struct {
  uint64_t started, spent[STAGES];
  int current;
} Clock;
static void stage(void *context, Stage s) {
  Clock *c = context;
  const uint64_t t = now();
  if (c->current >= 0 && c->current < STAGES)
    c->spent[c->current] += t - c->started;
  c->current = (int)s;
  c->started = t;
}
static void witness(int argc, char **argv) {
  if (argc != 4)
    die("usage: witness SOURCE TARGET");
  static unsigned char source[1 << 20];
  FILE *f = fopen(argv[2], "rb");
  if (!f)
    die("cannot read the source");
  const size_t bytes = fread(source, 1, sizeof source, f);
  if (ferror(f) || fclose(f) || bytes == sizeof source)
    die("cannot read the source");
  const Target *target = find_target(argv[3]);
  if (!target)
    die("unknown target");
  Error e;
  const uint64_t before = now();
  Program *p = compile(source, bytes, &e);
  const uint64_t front = now() - before;
  if (!p)
    die(e.message);
  Clock clock = {.current = -1};
  Observer observer = {.begin = stage, .context = &clock};
  Object object;
  const uint64_t emitting = now();
  if (!emit_observed_mode(p, target, MODE_APPLICATION, &object, &e, &observer))
    die(e.message);
  printf("{\"frontend_ns\":%" PRIu64 ",\"emit_ns\":%" PRIu64
         ",\"witness_ns\":%" PRIu64 ",\"object_bytes\":%zu"
         ",\"values\":%u,\"spilled\":%u,\"repeated_functions\":%u}\n",
         front, now() - emitting, clock.spent[STAGE_CHECK], object.size,
         (unsigned)observer.values, (unsigned)observer.spilled,
         (unsigned)observer.repeated);
  free_object(&object);
  release(p);
}
int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  if (argc > 1 && !strcmp(argv[1], "run"))
    run(argc, argv);
  else if (argc > 1 && !strcmp(argv[1], "time"))
    timed(argc, argv);
  else if (argc > 1 && !strcmp(argv[1], "witness"))
    witness(argc, argv);
  else
    die("usage: run, time or witness");
  return fflush(stdout) ? 1 : 0;
}
