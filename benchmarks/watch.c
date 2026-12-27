/* A deadline for the processes of a benchmark. See watch.h. */
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 700
#include "watch.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
/* A byte for each SIGCHLD, so that none is lost between a look and a wait. */
static int woken[2];
static void on_child(int number) {
  int before = errno;
  ssize_t ignored = write(woken[1], "", 1);
  (void)number, (void)ignored;
  errno = before;
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
/* Gives a signal an action and lets it through, whatever was inherited. */
static bool receive(int number, void (*action)(int)) {
  struct sigaction a = {.sa_handler = action, .sa_flags = SA_RESTART};
  sigset_t set;
  sigemptyset(&a.sa_mask);
  sigemptyset(&set);
  sigaddset(&set, number);
  return !sigaction(number, &a, NULL) && !sigprocmask(SIG_UNBLOCK, &set, NULL);
}
bool watch_open(void) {
  if (pipe(woken))
    return false;
  for (int k = 0; k < 2; k++)
    if (fcntl(woken[k], F_SETFD, FD_CLOEXEC) == -1 ||
        fcntl(woken[k], F_SETFL, O_NONBLOCK) == -1)
      return false;
  return receive(SIGCHLD, on_child);
}
pid_t watch_start(Watch *w, unsigned milliseconds) {
  if (w->count == WATCHED) {
    errno = EAGAIN;
    return -1;
  }
  if (!w->count)
    w->until = now() + milliseconds;
  pid_t child = fork();
  if (child < 0)
    return -1;
  if (!child) {
    setpgid(0, w->group);
    if (!receive(SIGALRM, SIG_DFL))
      _exit(126);
    alarm(milliseconds / 1000 + 2);
    return 0;
  }
  if (!w->group)
    w->group = child;
  setpgid(child, w->group); /* whoever of the two is first */
  w->pid[w->count++] = child;
  return child;
}
void watch_kill(Watch *w) {
  if (w->group > 0)
    kill(-w->group, SIGKILL);
  for (int k = 0; k < w->count; k++)
    if (w->pid[k]) {
      siginfo_t ended;
      kill(w->pid[k], SIGKILL); /* one that has no group of its own yet */
      while (waitid(P_PID, (id_t)w->pid[k], &ended, WEXITED | WNOWAIT) < 0 &&
             errno == EINTR)
        ;
    }
  /* One that was starting another when the signal came may have finished that.
     Now none of them can, and while they are not waited for the number of the
     group is nobody else's. */
  if (w->group > 0)
    kill(-w->group, SIGKILL);
  for (int k = 0; k < w->count; k++)
    if (w->pid[k])
      while (waitpid(w->pid[k], NULL, 0) < 0 && errno == EINTR)
        ;
  *w = (Watch){0};
}
Watched watch_end(Watch *w, int *which, struct rusage *used) {
  for (;;) {
    char bytes[64];
    while (read(woken[0], bytes, sizeof bytes) > 0)
      ;
    int left = 0, failed = -1;
    for (int k = w->count; k-- > 0;) {
      struct rusage u;
      int status = 0;
      if (!w->pid[k])
        continue;
      pid_t ended = wait4(w->pid[k], &status, WNOHANG, &u);
      if (!ended) {
        left++;
        continue;
      }
      if (ended == w->pid[k]) {
        w->pid[k] = 0;
        if (k == w->count - 1)
          *used = u;
      }
      if (ended < 0 || status)
        failed = k;
    }
    if (failed >= 0) {
      *which = failed;
      watch_kill(w);
      return WATCH_FAILED;
    }
    if (!left) {
      *w = (Watch){0};
      return WATCH_DONE;
    }
    double rest = w->until - now();
    if (rest <= 0) {
      watch_kill(w);
      return WATCH_LATE;
    }
    poll(&(struct pollfd){.fd = woken[0], .events = POLLIN}, 1, (int)rest + 1);
  }
}
