#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "erydan/ery.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
/* The driver test builds with a short deadline and a stand-in compiler. */
#ifndef TOOL_DEADLINE_MS
#define TOOL_DEADLINE_MS 30000
#endif
static long long milliseconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
/* Waits for the compiler until the deadline. The child and its descendants hold
   the write end of a pipe, so the last of them to exit wakes poll at once. A
   descendant that stays behind cannot delay the result: the child is checked at
   least every 10 ms. After end of file, or without a pipe, the checks back off
   from 50 us to 10 ms. */
static bool await(pid_t child, int wake) {
  long long deadline = milliseconds() + TOOL_DEADLINE_MS;
  long pause = 50000;
  do {
    int status;
    pid_t r = waitpid(child, &status, WNOHANG);
    if (r == child) {
      if (wake >= 0)
        close(wake);
      return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    if (r < 0 && errno != EINTR)
      break;
    struct pollfd ready = {wake, POLLIN, 0};
    if (wake >= 0) {
      char unused[64];
      if (poll(&ready, 1, 10) > 0 && read(wake, unused, sizeof unused) <= 0) {
        close(wake);
        wake = -1;
      }
    } else {
      nanosleep(&(struct timespec){0, pause}, NULL);
      pause = pause < 5000000 ? pause * 2 : 10000000;
    }
  } while (milliseconds() < deadline);
  if (wake >= 0)
    close(wake);
  kill(-child, SIGKILL);
  kill(child, SIGKILL);
  while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
  }
  return false;
}
static bool tool(const char *dir, char *level) {
  /* Kept above the standard streams, so that nothing writes to it by
     accident. Without it the wait still works. */
  int ends[2], wake = -1, held = -1;
  if (!pipe(ends)) {
    wake = fcntl(ends[0], F_DUPFD_CLOEXEC, 3);
    held = fcntl(ends[1], F_DUPFD, 3);
    close(ends[0]);
    close(ends[1]);
  }
  pid_t child = fork();
  if (child < 0) {
    if (wake >= 0)
      close(wake);
    if (held >= 0)
      close(held);
    return false;
  }
  if (!child) {
    if (setpgid(0, 0) || chdir(dir))
      _exit(126);
    /* These are the flags the build record reports. */
    char *args[] = {HOST_CC, "-std=c17", level, "unit.c",
                    "-o",    "program",  NULL};
    char *env[] = {"PATH=/usr/bin:/bin", "LC_ALL=C", "TMPDIR=.", NULL};
    execve(HOST_CC, args, env);
    _exit(127);
  }
  if (held >= 0)
    close(held);
  else if (wake >= 0) {
    close(wake);
    wake = -1;
  }
  return await(child, wake);
}
bool native(const Program *p, const char *out, char *level) {
  char dir[4096], src[4120], exe[4120];
  const char *slash = strrchr(out, '/');
  size_t n = slash ? (size_t)(slash - out) + 1 : 0;
  if (n > sizeof dir - sizeof ".ery-XXXXXX")
    return false;
  memcpy(dir, out, n);
  strcpy(dir + n, ".ery-XXXXXX");
  if (!mkdtemp(dir))
    return false;
  snprintf(src, sizeof src, "%s/unit.c", dir);
  snprintf(exe, sizeof exe, "%s/program", dir);
  FILE *f = fopen(src, "wx");
  bool ok = false;
  if (f) {
    ok = emit_c(p, f);
    if (fclose(f))
      ok = false;
    if (ok)
      ok = tool(dir, level) && link(exe, out) == 0;
  }
  unlink(src);
  unlink(exe);
  rmdir(dir);
  return ok;
}
