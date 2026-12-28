/* POSIX process supervisor for opt-in concurrent web serving (std::netx).
   Uses pre-fork bound TCP listener inheritance with independent NETX state,
   event loops, TLS contexts and memory ownership per worker process.
   Prevents zombies (reaps all children), descriptor leaks (FD_CLOEXEC and
   explicit cross-worker close), infinite restart loops (bounded per-worker
   sliding window with exponential backoff), and orphaned children (control
   pipe EOF triggers graceful worker drain if supervisor dies unexpectedly).
   Never calls CoreFoundation/Security.framework or kqueue/epoll before fork. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "netx_internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
  SUP_MAX_WORKERS = 64,
  SUP_MAX_RESTARTS = 5,
  SUP_WINDOW_MS = 10000,
  SUP_BACKOFF_BASE_MS = 100,
  SUP_BACKOFF_CAP_MS = 2000
};

int nx_ctrl_fd = -1;
int nx_adopted_fd = -1;
int nx_adopted_v6 = 0;
int nx_worker_id = -1;
uint64_t nx_timeout_ms = 5000;

static volatile sig_atomic_t sup_stop;
static volatile sig_atomic_t sup_chld;

static void sup_on_stop(int sig) {
  (void)sig;
  sup_stop = 1;
}
static void sup_on_chld(int sig) {
  (void)sig;
  sup_chld = 1;
}

static uint64_t sup_ms(void) { return nx_now() / UINT64_C(1000000); }

int nx_supervisor_is_worker(void) { return nx_worker_id >= 0; }
int nx_supervisor_worker_id(void) { return nx_worker_id; }

void nx_supervisor_close_child(void) {
  if (nx_ctrl_fd >= 0) {
    close(nx_ctrl_fd);
    nx_ctrl_fd = -1;
  }
  if (nx_adopted_fd >= 0) {
    close(nx_adopted_fd);
    nx_adopted_fd = -1;
  }
}

static int sup_prep_listen(int fd) {
  int yes = 1;
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 ||
      fcntl(fd, F_SETFL, O_NONBLOCK) != 0)
    return -1;
  (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
#ifdef SO_NOSIGPIPE
  (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
  return 0;
}

static int sup_bind_listener(uint16_t port, uint64_t flags, int is_pub,
                             int *is_v6, uint16_t *actual_port) {
  struct sockaddr_in a4 = {0};
  struct sockaddr_in6 a6 = {0};
  int yes = 1, no = 0, fd = -1;
  *is_v6 = 0;
  if (flags & 8) {
    a6.sin6_family = AF_INET6;
    a6.sin6_port = htons(port);
    a6.sin6_addr = is_pub ? in6addr_any : in6addr_loopback;
    fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd < 0)
      return -1;
    if (sup_prep_listen(fd) != 0) {
      close(fd);
      return -1;
    }
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (is_pub)
      (void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
    if (bind(fd, (const struct sockaddr *)&a6, sizeof a6) != 0 ||
        listen(fd, 512) != 0) {
      close(fd);
      return -1;
    }
    *is_v6 = 1;
  } else {
    a4.sin_family = AF_INET;
    a4.sin_port = htons(port);
    a4.sin_addr.s_addr = htonl(is_pub ? INADDR_ANY : INADDR_LOOPBACK);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
      return -1;
    if (sup_prep_listen(fd) != 0) {
      close(fd);
      return -1;
    }
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (bind(fd, (const struct sockaddr *)&a4, sizeof a4) != 0 ||
        listen(fd, 512) != 0) {
      close(fd);
      return -1;
    }
  }
  struct sockaddr_storage ss;
  socklen_t sl = sizeof ss;
  if (getsockname(fd, (struct sockaddr *)&ss, &sl) != 0) {
    close(fd);
    return -1;
  }
  *actual_port = ss.ss_family == AF_INET6
                     ? ntohs(((struct sockaddr_in6 *)&ss)->sin6_port)
                     : ntohs(((struct sockaddr_in *)&ss)->sin_port);
  return fd;
}

typedef struct {
  pid_t pid;
  int ctrl_w;
  uint64_t restarts[SUP_MAX_RESTARTS];
  unsigned nrestarts;
  uint64_t next_spawn_ms;
  int dead_forever;
} Worker;

static unsigned sup_recent(Worker *w, uint64_t now) {
  unsigned keep = 0;
  for (unsigned k = 0; k < w->nrestarts; k++) {
    if (now >= w->restarts[k] && now - w->restarts[k] < SUP_WINDOW_MS)
      w->restarts[keep++] = w->restarts[k];
  }
  w->nrestarts = keep;
  return keep;
}

static void sup_announce(uint16_t port, int is_tls, int is_pub,
                         uint64_t workers) {
  char line[128];
  const int n = snprintf(line, sizeof line, "listening on http%s://%s:%u (workers=%llu)\n",
                         is_tls ? "s" : "", is_pub ? "0.0.0.0" : "127.0.0.1",
                         (unsigned)port, (unsigned long long)workers);
  if (n > 0 && n < (int)sizeof line) {
    ssize_t r = write(STDOUT_FILENO, line, (size_t)n);
    (void)r;
  }
}

static int sup_spawn(Worker *slots, unsigned count, unsigned idx, int lfd,
                     int is_v6, const struct sigaction *old_int,
                     const struct sigaction *old_term,
                     const struct sigaction *old_chld) {
  int fds[2];
  if (pipe(fds) != 0)
    return -1;
  if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) != 0 ||
      fcntl(fds[1], F_SETFD, FD_CLOEXEC) != 0 ||
      fcntl(fds[0], F_SETFL, O_NONBLOCK) != 0 ||
      fcntl(fds[1], F_SETFL, O_NONBLOCK) != 0) {
    close(fds[0]);
    close(fds[1]);
    return -1;
  }
  fflush(stdout);
  fflush(stderr);
  const pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return -1;
  }
  if (pid == 0) {
    /* Child: close all supervisor write ends, keep only own read end + lfd. */
    close(fds[1]);
    for (unsigned k = 0; k < count; k++) {
      if (slots[k].ctrl_w >= 0) {
        close(slots[k].ctrl_w);
        slots[k].ctrl_w = -1;
      }
    }
    sigaction(SIGINT, old_int, NULL);
    sigaction(SIGTERM, old_term, NULL);
    sigaction(SIGCHLD, old_chld, NULL);
    nx_reset_after_fork();
    nx_ctrl_fd = fds[0];
    nx_adopted_fd = lfd;
    nx_adopted_v6 = is_v6;
    nx_worker_id = (int)idx;
    return 1; /* child */
  }
  close(fds[0]);
  slots[idx].pid = pid;
  slots[idx].ctrl_w = fds[1];
  return 0; /* parent */
}

static void sup_log_exit(unsigned idx, int status) {
  char buf[96];
  int n;
  if (WIFEXITED(status))
    n = snprintf(buf, sizeof buf, "supervisor: worker %u exited status=%d\n",
                 idx, WEXITSTATUS(status));
  else if (WIFSIGNALED(status))
    n = snprintf(buf, sizeof buf, "supervisor: worker %u killed signal=%d\n",
                 idx, WTERMSIG(status));
  else
    n = snprintf(buf, sizeof buf, "supervisor: worker %u stopped\n", idx);
  if (n > 0 && n < (int)sizeof buf) {
    ssize_t r = write(STDERR_FILENO, buf, (size_t)n);
    (void)r;
  }
}

static void sup_signal_drain(Worker *slots, unsigned count) {
  const char cmd = 'D';
  for (unsigned k = 0; k < count; k++) {
    if (slots[k].ctrl_w >= 0) {
      ssize_t r = write(slots[k].ctrl_w, &cmd, 1);
      (void)r;
    }
    if (slots[k].pid > 0)
      kill(slots[k].pid, SIGTERM);
  }
}

static void sup_cleanup_all(Worker *slots, unsigned count, int lfd,
                            const struct sigaction *old_int,
                            const struct sigaction *old_term,
                            const struct sigaction *old_chld) {
  for (unsigned k = 0; k < count; k++) {
    if (slots[k].ctrl_w >= 0) {
      close(slots[k].ctrl_w);
      slots[k].ctrl_w = -1;
    }
  }
  if (lfd >= 0)
    close(lfd);
  sigaction(SIGINT, old_int, NULL);
  sigaction(SIGTERM, old_term, NULL);
  sigaction(SIGCHLD, old_chld, NULL);
}

NetAnswer nx_supervise(uint64_t workers, uint64_t packed) {
  if (workers <= 1)
    return (NetAnswer){NET_OK, 0};
  const uint64_t port = packed & 0xffffu;
  const uint64_t flags = (packed >> 16) & 0xffu;
  const int is_pub = (int)((packed >> 24) & 1u);
  if (workers > SUP_MAX_WORKERS || port > 65535)
    return (NetAnswer){NET_INVALID, 0};
  int is_v6 = 0;
  uint16_t actual_port = 0;
  const int lfd =
      sup_bind_listener((uint16_t)port, flags, is_pub, &is_v6, &actual_port);
  if (lfd < 0)
    return (NetAnswer){NET_FAILED, 0};

  const unsigned count = (unsigned)workers;
  Worker slots[SUP_MAX_WORKERS];
  for (unsigned k = 0; k < count; k++) {
    slots[k] = (Worker){.pid = -1, .ctrl_w = -1};
  }
  sup_stop = 0;
  sup_chld = 0;
  struct sigaction sa_stop = {.sa_handler = sup_on_stop},
                   sa_chld = {.sa_handler = sup_on_chld},
                   old_int, old_term, old_chld;
  sigemptyset(&sa_stop.sa_mask);
  sigemptyset(&sa_chld.sa_mask);
  sigaction(SIGINT, &sa_stop, &old_int);
  sigaction(SIGTERM, &sa_stop, &old_term);
  sigaction(SIGCHLD, &sa_chld, &old_chld);

  for (unsigned k = 0; k < count; k++) {
    const int sr =
        sup_spawn(slots, count, k, lfd, is_v6, &old_int, &old_term, &old_chld);
    if (sr == 1)
      return (NetAnswer){NET_OK, 1}; /* worker child */
    if (sr < 0) {
      sup_signal_drain(slots, count);
      for (unsigned j = 0; j < count; j++) {
        if (slots[j].pid > 0) {
          kill(slots[j].pid, SIGKILL);
          while (waitpid(slots[j].pid, NULL, 0) < 0 && errno == EINTR) {
          }
          slots[j].pid = -1;
        }
      }
      sup_cleanup_all(slots, count, lfd, &old_int, &old_term, &old_chld);
      return (NetAnswer){NET_FAILED, 0};
    }
  }
  sup_announce(actual_port, (flags & 1) != 0, is_pub, workers);

  int failed = 0;
  while (!sup_stop) {
    /* Reap any exited workers (non-blocking, zero zombies). */
    int st = 0;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
      for (unsigned k = 0; k < count; k++) {
        if (slots[k].pid != pid)
          continue;
        slots[k].pid = -1;
        if (slots[k].ctrl_w >= 0) {
          close(slots[k].ctrl_w);
          slots[k].ctrl_w = -1;
        }
        sup_log_exit(k, st);
        const uint64_t now = sup_ms();
        const unsigned recent = sup_recent(&slots[k], now);
        if (recent >= SUP_MAX_RESTARTS) {
          slots[k].dead_forever = 1;
          char msg[96];
          const int mn = snprintf(
              msg, sizeof msg,
              "supervisor: worker %u exceeded restart limit (%d in %ds)\n", k,
              SUP_MAX_RESTARTS, SUP_WINDOW_MS / 1000);
          if (mn > 0 && mn < (int)sizeof msg) {
            ssize_t r = write(STDERR_FILENO, msg, (size_t)mn);
            (void)r;
          }
        } else {
          slots[k].restarts[slots[k].nrestarts++] = now;
          uint64_t delay = (uint64_t)SUP_BACKOFF_BASE_MS
                           << (recent < 5 ? recent : 4);
          if (delay > SUP_BACKOFF_CAP_MS)
            delay = SUP_BACKOFF_CAP_MS;
          slots[k].next_spawn_ms = now + delay;
        }
        break;
      }
    }
    sup_chld = 0;
    if (sup_stop)
      break;
    unsigned alive = 0, pending = 0;
    const uint64_t now = sup_ms();
    for (unsigned k = 0; k < count; k++) {
      if (slots[k].dead_forever)
        continue;
      if (slots[k].pid > 0) {
        alive++;
      } else if (now >= slots[k].next_spawn_ms) {
        const int sr = sup_spawn(slots, count, k, lfd, is_v6, &old_int,
                                 &old_term, &old_chld);
        if (sr == 1)
          return (NetAnswer){NET_OK, 1}; /* replacement worker child */
        if (sr == 0)
          alive++;
        else {
          slots[k].next_spawn_ms = now + SUP_BACKOFF_CAP_MS;
          pending++;
        }
      } else {
        pending++;
      }
    }
    if (!alive && !pending) {
      failed = 1;
      break;
    }
    nanosleep(&(struct timespec){0, 20000000}, NULL);
  }

  /* Graceful drain: close parent listener copy, signal all workers, bound wait,
     force-kill stragglers, and reap every child. */
  sup_signal_drain(slots, count);
  uint64_t drain_ms = nx_timeout_ms;
  if (drain_ms < 1000)
    drain_ms = 1000;
  if (drain_ms > 10000)
    drain_ms = 10000;
  const uint64_t deadline = sup_ms() + drain_ms;
  for (;;) {
    unsigned remaining = 0;
    int st = 0;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
      for (unsigned k = 0; k < count; k++) {
        if (slots[k].pid == pid) {
          slots[k].pid = -1;
          if (slots[k].ctrl_w >= 0) {
            close(slots[k].ctrl_w);
            slots[k].ctrl_w = -1;
          }
          break;
        }
      }
    }
    for (unsigned k = 0; k < count; k++)
      if (slots[k].pid > 0)
        remaining++;
    if (!remaining || sup_ms() >= deadline)
      break;
    nanosleep(&(struct timespec){0, 10000000}, NULL);
  }
  for (unsigned k = 0; k < count; k++) {
    if (slots[k].pid > 0) {
      kill(slots[k].pid, SIGKILL);
      while (waitpid(slots[k].pid, NULL, 0) < 0 && errno == EINTR) {
      }
      slots[k].pid = -1;
    }
  }
  sup_cleanup_all(slots, count, lfd, &old_int, &old_term, &old_chld);
  return (NetAnswer){failed ? NET_FAILED : NET_OK, failed ? 0 : 2};
}
