/* Compares examples/system with the same programs in C.

     bench_streams ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]

   Builds hello, copy and count natively, with the C backend and from
   streams_c.c with each compiler at -O2, and prints for each the median time of
   the build, the size of the file, the median time of a run and the peak
   resident memory of the process. copy and count read a file of 256 MiB and
   write to a file that discards, and copy also runs between two pipes.
   The peak has a floor of about 400 KiB, which the process had before it became
   the program. */
#define _GNU_SOURCE
#include "watch.h"
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* No run takes longer, its source and sink included. */
enum { DEADLINE_MS = 60000 };
enum { BUFFER = 65536, SIZE = 1 << 28, ROUNDS_LAST = 99 };
typedef enum { NOTHING, FROM_FILE, THROUGH_PIPES } Feed;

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
/* Forks. If that fails nothing that was started stays behind. */
static pid_t start(void) {
  pid_t child = watch_start(&watch, DEADLINE_MS);
  if (child < 0) {
    watch_kill(&watch);
    stop("fork");
  }
  return child;
}
static void start_program(char *const *arguments, int in, int out) {
  if (start() == 0) {
    char *environment[] = {"PATH=/usr/bin:/bin", NULL};
    if (dup2(in, 0) < 0 || dup2(out, 1) < 0)
      _exit(126);
    execve(arguments[0], arguments, environment);
    _exit(127);
  }
}
/* The time of one run in milliseconds. The status has to be 0. */
static double run(char *const *arguments, Feed feed, const char *input,
                  long *memory) {
  int in = open(feed == NOTHING ? "/dev/null" : input, O_RDONLY | O_CLOEXEC);
  int out = open("/dev/null", O_WRONLY | O_CLOEXEC);
  if (in < 0 || out < 0)
    stop("streams");
  double from = now();
  int before[2] = {in, -1}, after[2] = {-1, out};
  if (feed == THROUGH_PIPES) {
    if (pipe2(before, O_CLOEXEC) || pipe2(after, O_CLOEXEC))
      stop("pipe");
    unsigned char *buffer = malloc(BUFFER);
    if (!buffer)
      stop("memory");
    if (start() == 0) {
      close(before[0]), close(after[0]), close(after[1]);
      for (ssize_t n; (n = read(in, buffer, BUFFER)) > 0;)
        for (ssize_t w, d = 0; d < n; d += w)
          if ((w = write(before[1], buffer + d, (size_t)(n - d))) <= 0)
            _exit(1);
      _exit(0);
    }
    if (start() == 0) {
      close(before[0]), close(before[1]), close(after[1]);
      long long all = 0;
      for (ssize_t n; (n = read(after[0], buffer, BUFFER)) > 0;)
        all += n;
      _exit(all != SIZE);
    }
    free(buffer);
    close(before[1]), close(after[0]);
  }
  start_program(arguments, before[0], after[1]);
  if (feed == THROUGH_PIPES)
    close(before[0]), close(after[1]);
  struct rusage used;
  int which = 0;
  Watched end = watch_end(&watch, &which, &used);
  if (end != WATCH_DONE) {
    static const char *const piped[] = {"source", "sink"};
    fprintf(stderr, "%s", end == WATCH_LATE ? "longer than a minute: " : "");
    stop(end == WATCH_FAILED && feed == THROUGH_PIPES && which < 2
             ? piped[which]
             : arguments[0]);
  }
  double time = now() - from;
  close(in), close(out);
  *memory = used.ru_maxrss;
  return time;
}
static void input(const char *path) {
  FILE *f = fopen(path, "wbx");
  if (!f)
    stop("the work directory has to be empty");
  uint64_t x = 88172645463325252u;
  for (long k = 0; k < SIZE / 8; k++) {
    x ^= x << 13, x ^= x >> 7, x ^= x << 17;
    if (fwrite(&x, 8, 1, f) != 1)
      stop("input");
  }
  if (fclose(f))
    stop("input");
}
int main(int argc, char **argv) {
  if (argc < 6 || argc > 7)
    stop("bench_streams ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]");
  int rounds = atoi(argv[4]);
  if (rounds < 1 || rounds > ROUNDS_LAST)
    stop("rounds");
  if (!watch_open())
    stop("signals");
  static const char *const names[] = {"hello", "copy", "count"};
  static const char *const calls[] = {"hello()", "copy(buffer)",
                                      "count(buffer)"};
  char data[4096];
  snprintf(data, sizeof data, "%s/input", argv[3]);
  input(data);
  puts("program  made by    build ms   bytes  run ms  pipes ms  peak KiB");
  for (int n = 0; n < 3; n++) {
    char source[4096], own[4096], define[64];
    snprintf(source, sizeof source, "%s/examples/system/%s.ery", argv[2],
             names[n]);
    snprintf(own, sizeof own, "%s/benchmarks/streams_c.c", argv[2]);
    snprintf(define, sizeof define, "-DPROGRAM=%s", calls[n]);
    int sides = 2 + argc - 5;
    char out[4][4096];
    double build[4][ROUNDS_LAST], file[4][ROUNDS_LAST], pipes[4][ROUNDS_LAST];
    long memory[4] = {0};
    for (int r = 0; r < rounds; r++)
      for (int s = 0; s < sides; s++) {
        long ignored;
        snprintf(out[s], sizeof out[s], "%s/%s%d", argv[3], names[n], s);
        unlink(out[s]);
        char *native[] = {argv[1], "build", source, "--native",
                          "--app", "--out", out[s], NULL};
        char *emitted[] = {argv[1], "build", source, "--backend", "c",
                           "--app", "--out", out[s], NULL};
        char *hand[] = {s > 1 ? argv[3 + s] : NULL,
                        "-std=c17",
                        "-O2",
                        define,
                        own,
                        "-o",
                        out[s],
                        NULL};
        build[s][r] = run(s == 0   ? native
                          : s == 1 ? emitted
                                   : hand,
                          NOTHING, data, &ignored);
      }
    for (int r = 0; r < rounds; r++)
      for (int s = 0; s < sides; s++) {
        char *program[] = {out[s], NULL};
        long peak;
        file[s][r] = run(program, n ? FROM_FILE : NOTHING, data, &peak);
        if (peak > memory[s])
          memory[s] = peak;
        pipes[s][r] = n == 1 ? run(program, THROUGH_PIPES, data, &peak) : 0;
      }
    for (int s = 0; s < sides; s++) {
      struct stat info;
      if (stat(out[s], &info))
        stop(out[s]);
      printf("%-8s %-10s %8.2f %7lld %7.2f %9.2f %9ld\n", names[n],
             s == 0   ? "native"
             : s == 1 ? "C backend"
             : s == 2 ? "C, first"
                      : "C, second",
             median(build[s], rounds), (long long)info.st_size,
             median(file[s], rounds), median(pipes[s], rounds), memory[s]);
    }
  }
  return 0;
}
