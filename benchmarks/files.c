/* Compares the programs of examples/system that use arguments and files, and
   load.ery, with the same programs in C.

     bench_files ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]

   Builds each natively, with the C backend and from files_c.c with each
   compiler at -O2, and prints for each the median time of the build, the size
   of the file, the median time of a run and the peak resident memory of the
   process. The file that is read has 1 MiB, the most that the programs take.
   filecopy makes a new one in each run. load reads it 1,024 times. The peak has
   a floor of about 400 KiB, which the process had before it became the
   program. */
#define _GNU_SOURCE
#include "watch.h"
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { DEADLINE_MS = 60000, INPUT = 1 << 20, ROUNDS_LAST = 99, SIDES = 4 };
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static void stop(const char *what) {
  fprintf(stderr, "%s\n", what);
  exit(1);
}
static int order(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
static double median(double *v, int n) {
  qsort(v, (size_t)n, sizeof *v, order);
  return v[n / 2];
}
static Watch watch;
/* The time of one run in milliseconds. The status has to be 0. */
static double run(char *const *arguments, long *memory) {
  double from = now();
  pid_t child = watch_start(&watch, DEADLINE_MS);
  if (child < 0)
    stop("fork");
  if (child == 0) {
    char *environment[] = {"PATH=/usr/bin:/bin", NULL};
    int none = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (none < 0 || dup2(none, 0) < 0 || dup2(none, 1) < 0)
      _exit(126);
    execve(arguments[0], arguments, environment);
    _exit(127);
  }
  struct rusage used;
  int which = 0;
  Watched end = watch_end(&watch, &which, &used);
  if (end != WATCH_DONE) {
    fprintf(stderr, "%s", end == WATCH_LATE ? "longer than a minute: " : "");
    stop(arguments[0]);
  }
  double time = now() - from;
  *memory = used.ru_maxrss;
  return time;
}
static void input(void) {
  FILE *f = fopen("input", "wbx");
  if (!f)
    stop("the work directory has to be empty");
  uint64_t x = 88172645463325252u;
  for (long k = 0; k < INPUT / 8; k++) {
    x ^= x << 13, x ^= x >> 7, x ^= x << 17;
    if (fwrite(&x, 8, 1, f) != 1)
      stop("input");
  }
  if (fclose(f))
    stop("input");
}
/* One that stays valid when this process changes its directory. */
static char *absolute(const char *path) {
  char *full = realpath(path, NULL);
  if (!full)
    stop(path);
  return full;
}
typedef struct {
  const char *name, *source, *call; /* the last is a function of files_c.c */
  char *room;                       /* and this the size of its buffer */
  char *given[4];
} Program;
int main(int argc, char **argv) {
  if (argc < 6 || argc > 7)
    stop("bench_files ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]");
  const int rounds = atoi(argv[4]), sides = 2 + argc - 5;
  if (rounds < 1 || rounds > ROUNDS_LAST)
    stop("rounds");
  if (!watch_open())
    stop("signals");
  char *erydan = absolute(argv[1]), *root = absolute(argv[2]),
       *cc[] = {absolute(argv[5]), argc > 6 ? absolute(argv[6]) : NULL};
  char *work = absolute(argv[3]);
  if (chdir(work))
    stop("the work directory");
  input();
  Program programs[] = {
      {"args",
       "examples/system/args.ery",
       "args",
       "-DSIZE=WORD",
       {"one", "two words", "three", NULL}},
      {"number",
       "examples/system/number.ery",
       "number",
       "-DSIZE=64",
       {"18446744073709551000", "7", "608", NULL}},
      {"filecat",
       "examples/system/filecat.ery",
       "filecat",
       "-DSIZE=FILE_BYTES",
       {"input", NULL}},
      {"filecopy",
       "examples/system/filecopy.ery",
       "filecopy",
       "-DSIZE=FILE_BYTES",
       {"input", "copied", NULL}},
      {"load", "benchmarks/load.ery", "again", "-DSIZE=FILE_BYTES", {NULL}}};
  puts("program   made by    build ms   bytes   run ms  peak KiB");
  for (unsigned n = 0; n < sizeof programs / sizeof *programs; n++) {
    Program *p = &programs[n];
    char source[4096], own[4096], define[64], out[SIDES][4096];
    snprintf(source, sizeof source, "%s/%s", root, p->source);
    snprintf(own, sizeof own, "%s/benchmarks/files_c.c", root);
    snprintf(define, sizeof define, "-DPROGRAM=%s", p->call);
    double build[SIDES][ROUNDS_LAST], time[SIDES][ROUNDS_LAST];
    long memory[SIDES] = {0}, peak;
    for (int r = 0; r < rounds; r++)
      for (int s = 0; s < sides; s++) {
        snprintf(out[s], sizeof out[s], "%s/%s%d", work, p->name, s);
        unlink(out[s]);
        char *native[] = {erydan,          "build", source, "--native", "--app",
                          "--allow-files", "--out", out[s], NULL};
        char *emitted[] = {erydan, "build", source,          "--backend",
                           "c",    "--app", "--allow-files", "--out",
                           out[s], NULL};
        char *hand[] = {s > 1 ? cc[s - 2] : NULL,
                        "-std=c17",
                        "-O2",
                        define,
                        p->room,
                        own,
                        "-o",
                        out[s],
                        NULL};
        build[s][r] = run(s == 0 ? native : s == 1 ? emitted : hand, &peak);
      }
    for (int r = 0; r < rounds; r++)
      for (int s = 0; s < sides; s++) {
        char *program[] = {out[s],      p->given[0], p->given[1],
                           p->given[2], p->given[3], NULL};
        time[s][r] = run(program, &peak);
        if (peak > memory[s])
          memory[s] = peak;
        unlink("copied");
      }
    for (int s = 0; s < sides; s++) {
      struct stat info;
      if (stat(out[s], &info))
        stop(out[s]);
      printf("%-9s %-10s %8.2f %7lld %8.2f %9ld\n", p->name,
             s == 0   ? "native"
             : s == 1 ? "C backend"
             : s == 2 ? "C, first"
                      : "C, second",
             median(build[s], rounds), (long long)info.st_size,
             median(time[s], rounds), memory[s]);
    }
  }
  free(erydan), free(root), free(work), free(cc[0]), free(cc[1]);
  return 0;
}
