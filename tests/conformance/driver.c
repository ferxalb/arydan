/* The POSIX driver against a stand-in compiler: this program itself, built as
   HOST_CC with a one second deadline. The optimization level argument, which
   the driver passes through, selects the behavior. */
#define _POSIX_C_SOURCE 200809L
#include "erydan/ery.h"
#include <dirent.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
bool native(const Program *, const char *, char *level);

static void pause_ms(long ms) {
  nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000}, NULL);
}
static int produce(void) {
  FILE *f = fopen("program", "w");
  return !f || fputs("built", f) < 0 || fclose(f) ? 1 : 0;
}
/* Runs as the compiler, in the driver's private scratch directory. */
static int compiler(const char *how) {
  if (!strcmp(how, "ok"))
    return produce();
  if (!strcmp(how, "fail"))
    return 1;
  if (!strcmp(how, "crash"))
    return raise(SIGKILL);
  if (!strcmp(how, "talk")) {
    for (int fd = 3; fd < 32; fd++)
      if (write(fd, "x", 1) < 0) {
      }
    pause_ms(50);
    return produce();
  }
  if (!strcmp(how, "closed")) {
    for (int fd = 3; fd < 32; fd++)
      close(fd);
    pause_ms(100);
    return produce();
  }
  pid_t child = fork();
  if (child < 0)
    return 1;
  if (!strcmp(how, "stray")) {
    if (!child) {
      pause_ms(3000);
      _exit(0);
    }
    return produce();
  }
  /* "hang": both outlive the deadline unless the driver kills the group. */
  if (!child) {
    pause_ms(2000);
    FILE *f = fopen("../survived", "w");
    if (f)
      fclose(f);
    _exit(0);
  }
  pause_ms(30000);
  return 1;
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static unsigned scratch(void) {
  DIR *d = opendir(".");
  REQUIRE(d);
  unsigned found = 0;
  for (struct dirent *e = readdir(d); e; e = readdir(d))
    found += !strncmp(e->d_name, ".ery-", 5);
  REQUIRE(!closedir(d));
  return found;
}
static double build(const Program *p, const char *how, bool expected) {
  char level[16];
  REQUIRE(strlen(how) < sizeof level);
  strcpy(level, how);
  unlink("driver-output");
  double start = now();
  REQUIRE(native(p, "driver-output", level) == expected);
  double taken = now() - start;
  REQUIRE((access("driver-output", F_OK) == 0) == expected);
  REQUIRE(scratch() == 0);
  return taken;
}
int main(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[1], "-std=c17"))
    return compiler(argv[2]);
  const char *source = "fn main()->u64{1}";
  Error e;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  REQUIRE(p);
  unlink("survived");
  build(p, "ok", true);
  build(p, "fail", false);
  build(p, "crash", false);
  build(p, "talk", true);
  build(p, "closed", true);
  /* A descendant that stays behind does not hold the result back. */
  REQUIRE(build(p, "stray", true) < .9);
  double taken = build(p, "hang", false);
  REQUIRE(taken >= .9 && taken < 10);
  pause_ms(2500);
  REQUIRE(access("survived", F_OK) != 0);
  /* An existing destination is never replaced. */
  FILE *f = fopen("driver-output", "w");
  REQUIRE(f && fputs("kept", f) >= 0 && !fclose(f));
  char ok[] = "ok", read[8] = {0};
  REQUIRE(!native(p, "driver-output", ok) && scratch() == 0);
  f = fopen("driver-output", "r");
  REQUIRE(f && fgets(read, sizeof read, f) && !fclose(f));
  REQUIRE(!strcmp(read, "kept"));
  REQUIRE(!unlink("driver-output"));
  release(p);
  return 0;
}
