/* The POSIX driver against stand-ins for its tools: this program itself, built
   as HOST_CC and HOST_LD with a one second deadline. The optimization level,
   which the driver passes through, says how the compiler behaves, and a file
   beside the output how the linker does. Where the linker can wrap a function,
   writes that stop early or fail are tried too. */
#define _POSIX_C_SOURCE 200809L
#include "erydan/ery.h"
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#include "../../driver/build.h"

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
  REQUIRE(native(p, MODE_RESULT, "driver-output", level) == expected);
  double taken = now() - start;
  REQUIRE((access("driver-output", F_OK) == 0) == expected);
  REQUIRE(scratch() == 0);
  return taken;
}
#ifdef HOST_LD
#if WRAPS_WRITE
/* Counts down to a write of the driver that fails, or cuts each one short. */
static int until_failure, shortest;
ssize_t __real_write(int, const void *, size_t);
ssize_t __wrap_write(int, const void *, size_t);
ssize_t __wrap_write(int fd, const void *bytes, size_t n) {
  if (until_failure && !--until_failure) {
    errno = ENOSPC;
    return -1;
  }
  return __real_write(fd, bytes, shortest && n > 7 ? 7 : n);
}
#endif
/* What the linker does is written in a file beside the output. */
static int linker(char **argv) {
  static const char *const expected[] = {
      "-m",          "elf_x86_64", "-static",       "-nostdlib",       "-z",
      "noexecstack", "-z",         "separate-code", "--build-id=none", "-e",
      "_start",      "-o",         "program",       "unit.o"};
  enum { ARGUMENTS = sizeof expected / sizeof *expected };
  char how[16] = {0};
  FILE *f = fopen("../driver-how", "r");
  if (!f || !fgets(how, sizeof how, f) || fclose(f))
    return 1;
  for (int k = 0; k < ARGUMENTS; k++)
    if (!argv[k + 1] || strcmp(argv[k + 1], expected[k]))
      return 1;
  if (argv[ARGUMENTS + 1])
    return 1;
  if (!strcmp(how, "link") || !strcmp(how, "patch") || !strcmp(how, "grow")) {
    pid_t child = fork();
    if (!child) {
      argv[0] = REAL_LD; /* which may decide by its name what it is */
      execv(REAL_LD, argv);
      _exit(127);
    }
    int status;
    if (child < 0 || waitpid(child, &status, 0) != child || status)
      return 1;
    /* It keeps a way to its output, which must not be what is published. */
    if (*how == 'l') {
      unlink("../driver-twin");
      return chmod("program", 0600) || link("program", "../driver-twin");
    }
    f = fopen("program", *how == 'g' ? "ab" : "r+b");
    if (!f)
      return 1;
    if (*how == 'p') { /* one byte of the first function */
      if (fseek(f, 4096, SEEK_SET) || fputc(0x90, f) == EOF)
        return 1;
    } else if (*how == 'g' &&
               (fseek(f, 0, SEEK_END) || ftruncate(fileno(f), 8 << 20)))
      return 1;
    return fclose(f) != 0;
  }
  if (!strcmp(how, "symlink"))
    return symlink("unit.o", "program") != 0;
  if (!strcmp(how, "directory"))
    return mkdir("program", 0700) != 0;
  if (!strcmp(how, "fifo"))
    return mkfifo("program", 0600) != 0;
  if (!strcmp(how, "nothing"))
    return 0;
  return compiler(how);
}
static void link_as(const Object *o, const char *how, Linked expected) {
  FILE *f = fopen("driver-how", "w");
  REQUIRE(f && fputs(how, f) >= 0 && !fclose(f));
  unlink("driver-output");
  REQUIRE(link_native(o, "driver-output", false) == expected);
  REQUIRE((access("driver-output", F_OK) == 0) == (expected == LINK_DONE));
  if (strcmp(how, "directory"))
    REQUIRE(scratch() == 0);
  else /* only a link or a file is taken away */
    REQUIRE(!system("rm -r .ery-*"));
}
static void direct(const Program *p) {
  Object o;
  Error e;
  REQUIRE(emit_native(p, find_target("x86_64-linux"), &o, &e));
  link_as(&o, "link", LINK_DONE);
  REQUIRE(!access("driver-output", X_OK));
  struct stat published;
  REQUIRE(!stat("driver-output", &published) && published.st_nlink == 1);
  link_as(&o, "patch", LINK_REFUSED);
  link_as(&o, "ok", LINK_REFUSED);
  link_as(&o, "grow", LINK_FAILED);
  static const char *const failures[] = {"fail",    "crash",     "symlink",
                                         "nothing", "directory", "fifo"};
  for (unsigned k = 0; k < sizeof failures / sizeof *failures; k++)
    link_as(&o, failures[k], LINK_FAILED);
  link_as(&o, "hang", LINK_FAILED);
  pause_ms(2500);
  REQUIRE(access("survived", F_OK) != 0);
#if WRAPS_WRITE
  shortest = 1;
  link_as(&o, "link", LINK_DONE);
  /* The writes of the object, then those of the program. */
  unsigned failed = 0;
  for (int k = 1; k < 4000; k += k < 8 ? 1 : 61) {
    until_failure = k;
    FILE *f = fopen("driver-how", "w");
    REQUIRE(f && fputs("link", f) >= 0 && !fclose(f));
    unlink("driver-output");
    Linked linked = link_native(&o, "driver-output", false);
    REQUIRE(linked == (until_failure ? LINK_DONE : LINK_FAILED));
    REQUIRE((access("driver-output", F_OK) == 0) == (linked == LINK_DONE));
    REQUIRE(scratch() == 0);
    failed += linked != LINK_DONE;
    if (linked == LINK_DONE)
      break;
  }
  REQUIRE(failed > 10 && until_failure);
  until_failure = shortest = 0;
#endif
  /* Nothing is replaced. */
  FILE *f = fopen("driver-output", "w");
  REQUIRE(f && fputs("kept", f) >= 0 && !fclose(f));
  REQUIRE(link_native(&o, "driver-output", false) == LINK_FAILED && scratch() == 0);
  f = fopen("driver-output", "r");
  char got[8] = {0};
  REQUIRE(f && fgets(got, sizeof got, f) && !fclose(f));
  REQUIRE(!strcmp(got, "kept") && !unlink("driver-output"));
  REQUIRE(link_native(&o, "no-such-directory/output", false) == LINK_FAILED);
  unlink("driver-how");
  unlink("driver-twin");
  free_object(&o);
}
#endif
/* A program that needs no linker is a new file too, or no file at all. */
static void whole(const Program *p) {
  Object o, image;
  Error e;
  REQUIRE(emit_program(p, find_target("x86_64-linux"), MODE_RESULT, &o, &image,
                       &e));
  unlink("driver-output");
  REQUIRE(publish_program(&image, "driver-output") && scratch() == 0);
  struct stat is;
  REQUIRE(!stat("driver-output", &is) && is.st_nlink == 1 &&
          is.st_size == (off_t)image.size && !access("driver-output", X_OK));
  REQUIRE(!publish_program(&image, "driver-output") && scratch() == 0);
#if WRAPS_WRITE
  shortest = 1;
  unsigned failed = 0;
  for (int k = 1;; k += k < 8 ? 1 : 61) {
    until_failure = k;
    unlink("driver-output");
    const bool done = publish_program(&image, "driver-output");
    REQUIRE(done == (until_failure != 0));
    REQUIRE((access("driver-output", F_OK) == 0) == done && scratch() == 0);
    if (done)
      break;
    failed++;
  }
  REQUIRE(failed > 10);
  until_failure = shortest = 0;
#endif
  unlink("driver-output");
  REQUIRE(!publish_program(&image, "no-such-directory/output"));
  free_object(&o);
  free_object(&image);
}
int main(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[1], "-std=c17"))
    return compiler(argv[2]);
#ifdef HOST_LD
  if (argc > 2 && !strcmp(argv[1], "-m"))
    return linker(argv);
#endif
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
  char ok[] = "ok", got[8] = {0};
  REQUIRE(!native(p, MODE_RESULT, "driver-output", ok) && scratch() == 0);
  f = fopen("driver-output", "r");
  REQUIRE(f && fgets(got, sizeof got, f) && !fclose(f));
  REQUIRE(!strcmp(got, "kept"));
  REQUIRE(!unlink("driver-output"));
  whole(p);
#ifdef HOST_LD
  direct(p);
#endif
  release(p);
  return 0;
}
