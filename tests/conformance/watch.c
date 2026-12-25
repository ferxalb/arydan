/* The deadline of benchmarks/watch.c. The process that asks for it may have been
   started with SIGALRM and SIGCHLD ignored or blocked, and what it starts may
   never end. Nothing may be left of that, a grandchild included. Each case runs in
   a process of its own, since signals are what it changes. */
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 700
#include "../../benchmarks/watch.h"
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "%s, %s: %s\n", state, scene, #x);                       \
      _exit(1);                                                                \
    }                                                                          \
  } while (0)
enum { SOON = 200, LONG = 60000, WAKES = 10000, CASE_LIMIT = 20 };
static const char *state, *scene;
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static void forever(void) {
  for (;;)
    pause();
}
/* Whether every process that holds the other end has ended. */
static bool silent(int end) {
  char byte;
  struct pollfd p = {.fd = end, .events = POLLIN};
  int ready;
  while ((ready = poll(&p, 1, 5000)) < 0 && errno == EINTR)
    ; /* the signal of a process that ended may come late */
  return ready == 1 && read(end, &byte, 1) == 0;
}
static bool childless(void) {
  return waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD;
}
static void in_time(void) {
  Watch w = {0};
  struct rusage used = {0};
  int which = -1;
  for (unsigned round = 0; round < 50; round++) { /* a wake that is lost waits */
    double from = now();
    for (unsigned k = 0; k < WATCHED; k++)
      if (!watch_start(&w, LONG))
        _exit(0);
    REQUIRE(watch_start(&w, LONG) == -1);
    REQUIRE(watch_end(&w, &which, &used) == WATCH_DONE);
    REQUIRE(now() - from < (double)WAKES);
    REQUIRE(childless());
  }
  REQUIRE(used.ru_maxrss > 0);
}
static void late(void) {
  Watch w = {0};
  struct rusage used;
  int which = -1, end[2];
  REQUIRE(!pipe(end));
  double from = now();
  if (!watch_start(&w, SOON))
    _exit(0); /* one that ends does not help the others */
  if (!watch_start(&w, SOON)) {
    if (!fork()) { /* a compiler starts processes too */
      alarm(CASE_LIMIT);
      forever();
    }
    forever();
  }
  if (!watch_start(&w, SOON))
    forever();
  close(end[1]);
  REQUIRE(watch_end(&w, &which, &used) == WATCH_LATE);
  REQUIRE(now() - from >= (double)SOON);
  REQUIRE(childless());
  REQUIRE(silent(end[0]));
}
static void failing(void) {
  Watch w = {0};
  struct rusage used;
  int which = -1, end[2];
  REQUIRE(!pipe(end));
  double from = now();
  if (!watch_start(&w, LONG))
    forever();
  if (!watch_start(&w, LONG))
    _exit(3);
  if (!watch_start(&w, LONG))
    forever();
  close(end[1]);
  REQUIRE(watch_end(&w, &which, &used) == WATCH_FAILED && which == 1);
  REQUIRE(now() - from < (double)WAKES);
  REQUIRE(childless());
  REQUIRE(silent(end[0]));
}
/* Without the parent. The alarm has to outlive execve. */
static void alone(void) {
  Watch w = {0};
  pid_t child = watch_start(&w, 0);
  if (!child) {
    char *arguments[] = {"/bin/sleep", "60", NULL}, *none[] = {NULL};
    execve(arguments[0], arguments, none);
    _exit(127);
  }
  int status;
  while (waitpid(child, &status, 0) < 0)
    REQUIRE(errno == EINTR);
  REQUIRE(WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM);
}
int main(void) {
  static const char *const states[] = {"plain", "ignored", "blocked", "both"};
  static const struct {
    const char *name;
    void (*run)(void);
  } scenes[] = {{"in time", in_time},
                {"late", late},
                {"failing", failing},
                {"alone", alone}};
  for (unsigned s = 0; s < 4; s++)
    for (unsigned k = 0; k < sizeof scenes / sizeof *scenes; k++) {
      state = states[s], scene = scenes[k].name;
      pid_t one = fork();
      REQUIRE(one >= 0);
      if (!one) {
        static const int numbers[] = {SIGALRM, SIGCHLD};
        sigset_t set;
        sigemptyset(&set);
        for (unsigned j = 0; j < 2; j++) {
          signal(numbers[j], s & 1 ? SIG_IGN : SIG_DFL);
          sigaddset(&set, numbers[j]);
        }
        REQUIRE(!sigprocmask(s & 2 ? SIG_BLOCK : SIG_UNBLOCK, &set, NULL));
        REQUIRE(watch_open());
        scenes[k].run();
        _exit(0);
      }
      int status = 0;
      double until = now() + 1e3 * (double)CASE_LIMIT;
      while (!waitpid(one, &status, WNOHANG)) {
        if (now() > until) {
          kill(one, SIGKILL);
          fprintf(stderr, "%s, %s: no end\n", state, scene);
          return 1;
        }
        nanosleep(&(struct timespec){0, 5000000}, NULL);
      }
      if (status) {
        fprintf(stderr, "%s, %s: status %d\n", state, scene, status);
        return 1;
      }
    }
  puts("16 cases of processes that end, fail or have to be ended");
  return 0;
}
