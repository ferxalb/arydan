#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "erydan/ery.h"
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static bool tool(const char *dir, char *level) {
  pid_t child = fork();
  if (child < 0)
    return false;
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
  for (unsigned j = 0; j < 3000; j++) {
    int status;
    pid_t r = waitpid(child, &status, WNOHANG);
    if (r == child)
      return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (r < 0 && errno != EINTR)
      return false;
    nanosleep(&(struct timespec){0, 10000000}, NULL);
  }
  kill(-child, SIGKILL);
  kill(child, SIGKILL);
  while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
  }
  return false;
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
