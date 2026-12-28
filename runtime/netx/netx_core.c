/* Scalable networking runtime for std::netx (EryIR 13). Shared by the
   interpreter host (driver/netx.c) and the native x86_64-macos runtime library
   (libery_netx.a).
   Enforces effective set_high_water backpressure with partial-write/retry
   readiness semantics, end-to-end connect deadlines (including async Darwin
   DNSServiceGetAddrInfo via netx_dns.c), dual-stack IPv4/IPv6, persistent
   kqueue/epoll/poll, signal shutdown, cancellation, and TLS. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "netx_internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/event.h>
#elif defined(__linux__)
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#endif

static NxSock *nx_tab;
static uint32_t nx_cap, nx_live;
static int nx_ev = -1, nx_sig_armed, nx_cancel_flag;
static uint64_t nx_conn_deadline;
static volatile sig_atomic_t nx_stop_flag;
#if defined(__linux__)
static int nx_wake = -1;
static void nx_on_sig(int sig) {
  (void)sig;
  nx_stop_flag = 1;
  if (nx_wake >= 0) {
    uint64_t v = 1;
    ssize_t r = write(nx_wake, &v, 8);
    (void)r;
  }
}
#elif !defined(__APPLE__)
static void nx_on_sig(int sig) {
  (void)sig;
  nx_stop_flag = 1;
}
#endif

uint64_t nx_now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
    return 0;
  return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}
int nx_interrupted(void) { return nx_stop_flag || nx_cancel_flag; }
uint64_t nx_pending_bytes(const NxSock *s) {
  int nw = 0;
#if defined(__APPLE__) && defined(SO_NWRITE)
  socklen_t l = sizeof nw;
  if (getsockopt(s->fd, SOL_SOCKET, SO_NWRITE, &nw, &l) == 0 && nw > 0)
    return (uint64_t)nw;
#elif defined(__linux__) && defined(TIOCOUTQ)
  if (ioctl(s->fd, TIOCOUTQ, &nw) == 0 && nw > 0)
    return (uint64_t)nw;
#else
  (void)s;
#endif
  (void)nw;
  return 0;
}
static NetAnswer nx_err(int e, uint64_t dir) {
  NetOutcome o = NET_FAILED;
  uint64_t c = 0;
  if (e == EAGAIN || e == EWOULDBLOCK || e == EINPROGRESS || e == EALREADY ||
      e == ECONNABORTED) {
    o = NET_AGAIN;
    c = dir;
  } else if (e == EPIPE || e == ECONNRESET)
    o = NET_CLOSED;
  else if (e == ETIMEDOUT)
    o = NET_EXPIRED;
  else if (e == ECONNREFUSED)
    o = NET_REFUSED;
  else if (e == EADDRINUSE)
    o = NET_IN_USE;
  else if (e == EMFILE || e == ENFILE || e == ENOBUFS || e == ENOMEM)
    o = NET_EXHAUSTED;
  return (NetAnswer){o, c};
}
static int nx_prep(int fd) {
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
static int nx_host_cstr(const unsigned char *h, size_t n, char out[256]) {
  if (n >= 256)
    return -1;
  for (size_t i = 0; i < n; i++)
    if (!h[i])
      return -1;
  if (n)
    memcpy(out, h, n);
  out[n] = 0;
  return 0;
}
static void nx_ev_register_ctrl(void) {
  if (nx_ctrl_fd < 0 || nx_ev < 0)
    return;
#if defined(__APPLE__)
  struct kevent c;
  EV_SET(&c, (uintptr_t)nx_ctrl_fd, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0,
         (void *)(uintptr_t)UINT32_MAX);
  (void)kevent(nx_ev, &c, 1, 0, 0, 0);
#elif defined(__linux__)
  struct epoll_event e = {.events = EPOLLIN | EPOLLHUP | EPOLLERR,
                          .data.u32 = UINT32_MAX};
  (void)epoll_ctl(nx_ev, EPOLL_CTL_ADD, nx_ctrl_fd, &e);
#endif
}
static int nx_ev_open(void) {
  if (nx_ev >= 0)
    return 0;
#if defined(__APPLE__)
  nx_ev = kqueue();
  if (nx_ev < 0 || fcntl(nx_ev, F_SETFD, FD_CLOEXEC) != 0) {
    if (nx_ev >= 0) {
      close(nx_ev);
      nx_ev = -1;
    }
    return -1;
  }
  struct kevent u;
  EV_SET(&u, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, 0);
  (void)kevent(nx_ev, &u, 1, 0, 0, 0);
#elif defined(__linux__)
  nx_ev = epoll_create1(EPOLL_CLOEXEC);
  if (nx_ev < 0)
    return -1;
  nx_wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (nx_wake >= 0) {
    struct epoll_event e = {.events = EPOLLIN, .data.u32 = 0};
    (void)epoll_ctl(nx_ev, EPOLL_CTL_ADD, nx_wake, &e);
  }
#endif
  nx_ev_register_ctrl();
  return 0;
}
static void nx_ev_wake(void) {
#if defined(__APPLE__)
  if (nx_ev >= 0) {
    struct kevent u;
    EV_SET(&u, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0);
    (void)kevent(nx_ev, &u, 1, 0, 0, 0);
  }
#elif defined(__linux__)
  if (nx_wake >= 0) {
    uint64_t v = 1;
    ssize_t r = write(nx_wake, &v, 8);
    (void)r;
  }
#endif
}
static int nx_ev_sync(NxSock *s, unsigned char want) {
  if (s->watch == want)
    return 0;
  if (nx_ev_open() != 0)
    return -1;
#if defined(__APPLE__)
  struct kevent ch[2];
  int m = 0;
  unsigned char d = (unsigned char)(s->watch ^ want);
  if (d & 1)
    EV_SET(&ch[m++], (uintptr_t)s->fd, EVFILT_READ,
           (want & 1) ? (EV_ADD | EV_ENABLE) : EV_DELETE, 0, 0,
           (void *)(uintptr_t)s->handle);
  if (d & 2)
    EV_SET(&ch[m++], (uintptr_t)s->fd, EVFILT_WRITE,
           (want & 2) ? (EV_ADD | EV_ENABLE) : EV_DELETE, 0, 0,
           (void *)(uintptr_t)s->handle);
  if (m > 0) {
    struct timespec z = {0, 0};
    if (kevent(nx_ev, ch, m, 0, 0, &z) < 0 && errno != ENOENT)
      return -1;
  }
#elif defined(__linux__)
  struct epoll_event e = {0};
  e.data.u32 = s->handle;
  if (want & 1)
    e.events |= EPOLLIN;
  if (want & 2)
    e.events |= EPOLLOUT;
  int op = want == 0 ? EPOLL_CTL_DEL
                     : (s->watch == 0 ? EPOLL_CTL_ADD : EPOLL_CTL_MOD);
  if (epoll_ctl(nx_ev, op, s->fd, op == EPOLL_CTL_DEL ? 0 : &e) < 0 &&
      errno != ENOENT)
    return -1;
#endif
  s->watch = want;
  return 0;
}
static NxSock *nx_get(uint64_t h) {
  uint32_t slot = (uint32_t)(h & 0xffffu);
  if (!h || h > UINT32_MAX || !slot || slot >= nx_cap)
    return NULL;
  return nx_tab[slot].active && nx_tab[slot].handle == (uint32_t)h
             ? &nx_tab[slot]
             : NULL;
}
static void nx_close_slot(NxSock *s) {
  if (!s->active)
    return;
  if (s->watch)
    (void)nx_ev_sync(s, 0);
  nx_tls_close(s);
  if (s->fd >= 0)
    close(s->fd);
  s->fd = -1;
  s->active = s->begun = s->watch = s->cancelled = s->is_tls = s->listen_tls =
      s->hw_explicit = s->stream_bits = 0;
  s->host[0] = 0;
  if (nx_live > 0)
    nx_live--;
}
void nx_reset_after_fork(void) {
  nx_tab = NULL;
  nx_cap = nx_live = 0;
  nx_ev = -1;
  nx_sig_armed = nx_cancel_flag = 0;
  nx_conn_deadline = 0;
  nx_stop_flag = 0;
#if defined(__linux__)
  nx_wake = -1;
#endif
}
void nx_cleanup(void *ctx) {
  (void)ctx;
  for (uint32_t i = 1; i < nx_cap; i++)
    if (nx_tab[i].active)
      nx_close_slot(&nx_tab[i]);
  free(nx_tab);
  nx_tab = NULL;
  nx_cap = nx_live = 0;
  nx_sig_armed = nx_cancel_flag = 0;
  nx_conn_deadline = 0;
  nx_stop_flag = 0;
#if defined(__linux__)
  if (nx_wake >= 0) {
    close(nx_wake);
    nx_wake = -1;
  }
#endif
  if (nx_ev >= 0) {
    close(nx_ev);
    nx_ev = -1;
  }
  nx_supervisor_close_child();
  nx_tls_free_globals();
}
static NxSock *nx_alloc_slot(void) {
  for (uint32_t i = 1; i < nx_cap; i++)
    if (!nx_tab[i].active) {
      NxSock *s = &nx_tab[i];
      s->gen = (s->gen & 0xfffeu) + 1u;
      if (!s->gen)
        s->gen = 1;
      s->handle = (s->gen << 16) | i;
      s->fd = -1;
      s->active = 1;
      s->high_water = 65536;
      s->hw_explicit = 0;
      s->unsettled = 0;
      nx_live++;
      return s;
    }
  if (nx_cap >= NETX_SOCKETS)
    return NULL;
  uint32_t nc = nx_cap ? nx_cap * 2 : 64;
  if (nc > NETX_SOCKETS)
    nc = NETX_SOCKETS;
  NxSock *nt = realloc(nx_tab, (size_t)nc * sizeof *nt);
  if (!nt)
    return NULL;
  memset(nt + nx_cap, 0, (size_t)(nc - nx_cap) * sizeof *nt);
  nx_tab = nt;
  uint32_t i = nx_cap ? nx_cap : 1;
  nx_cap = nc;
  NxSock *s = &nx_tab[i];
  s->gen = 1;
  s->handle = (s->gen << 16) | i;
  s->fd = -1;
  s->active = 1;
  s->high_water = 65536;
  nx_live++;
  return s;
}
NetAnswer nx_bind(void *ctx, const unsigned char *hb, size_t hn, uint64_t port,
                  uint64_t flags) {
  (void)ctx;
  int fd = -1, yes = 1, no = 0, v6 = 0, err = 0;
  if (nx_adopted_fd >= 0) {
    if ((flags & 1) && !nx_srv_ok()) {
      close(nx_adopted_fd);
      nx_adopted_fd = -1;
      return (NetAnswer){NET_INVALID, 0};
    }
    fd = nx_adopted_fd;
    v6 = nx_adopted_v6;
    nx_adopted_fd = -1;
    goto done;
  }
  char host[256];
  if (port > 65535 || nx_host_cstr(hb, hn, host) != 0)
    return (NetAnswer){NET_INVALID, 0};
  if ((flags & 1) && !nx_srv_ok())
    return (NetAnswer){NET_INVALID, 0};
  struct sockaddr_in6 a6 = {0};
  struct sockaddr_in a4 = {0};
  const struct sockaddr *sa = NULL;
  socklen_t sl = 0;
  if (!hn || !strcmp(host, "::")) {
    if (flags & 4) {
      a4.sin_family = AF_INET;
      a4.sin_port = htons((uint16_t)port);
      a4.sin_addr.s_addr = htonl(INADDR_ANY);
      sa = (const struct sockaddr *)&a4;
      sl = sizeof a4;
    } else {
      a6.sin6_family = AF_INET6;
      a6.sin6_port = htons((uint16_t)port);
      a6.sin6_addr = in6addr_any;
      sa = (const struct sockaddr *)&a6;
      sl = sizeof a6;
      v6 = 1;
    }
  } else if (inet_pton(AF_INET, host, &a4.sin_addr) == 1) {
    if (flags & 8)
      return (NetAnswer){NET_INVALID, 0};
    a4.sin_family = AF_INET;
    a4.sin_port = htons((uint16_t)port);
    sa = (const struct sockaddr *)&a4;
    sl = sizeof a4;
  } else if (inet_pton(AF_INET6, host, &a6.sin6_addr) == 1) {
    if (flags & 4)
      return (NetAnswer){NET_INVALID, 0};
    a6.sin6_family = AF_INET6;
    a6.sin6_port = htons((uint16_t)port);
    sa = (const struct sockaddr *)&a6;
    sl = sizeof a6;
    v6 = 1;
  } else {
    struct sockaddr_storage addrs[NX_MAX_ADDRS];
    socklen_t lens[NX_MAX_ADDRS];
    int count = 0;
    NetOutcome ro =
        nx_resolve_addrs(host, (uint16_t)port, flags, 0, addrs, lens, &count);
    if (ro != NET_OK || count <= 0)
      return (NetAnswer){ro == NET_OK ? NET_REFUSED : ro, 0};
    for (int i = 0; i < count; i++) {
      fd = socket(addrs[i].ss_family, SOCK_STREAM, 0);
      if (fd < 0) {
        err = errno;
        continue;
      }
      if (nx_prep(fd) != 0) {
        err = errno;
        close(fd);
        fd = -1;
        continue;
      }
      (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
      if (addrs[i].ss_family == AF_INET6 && !(flags & 8))
        (void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
      if (!bind(fd, (const struct sockaddr *)&addrs[i], lens[i]) &&
          !listen(fd, 512)) {
        v6 = addrs[i].ss_family == AF_INET6;
        break;
      }
      err = errno;
      close(fd);
      fd = -1;
    }
    if (fd < 0)
      return nx_err(err ? err : EADDRNOTAVAIL, 0);
    goto done;
  }
  fd = socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return nx_err(errno, 0);
  if (nx_prep(fd) != 0) {
    err = errno;
    close(fd);
    return nx_err(err, 0);
  }
  (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  if (v6 && !(flags & 8))
    (void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
  if (bind(fd, sa, sl) != 0 || listen(fd, 512) != 0) {
    err = errno;
    close(fd);
    return nx_err(err, 0);
  }
done:;
  NxSock *s = nx_alloc_slot();
  if (!s) {
    close(fd);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  s->fd = fd;
  s->is_v6 = (unsigned char)v6;
  s->listen_tls = (unsigned char)((flags & 1) != 0);
  if (nx_ev_sync(s, 1) != 0) {
    nx_close_slot(s);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  return (NetAnswer){NET_OK, s->handle};
}
NetAnswer nx_connect(void *ctx, const unsigned char *hb, size_t hn,
                     uint64_t port, uint64_t flags) {
  (void)ctx;
  uint64_t deadline = nx_conn_deadline;
  nx_conn_deadline = 0;
  char host[256];
  if (!hn || !port || port > 65535 || nx_host_cstr(hb, hn, host) != 0)
    return (NetAnswer){NET_INVALID, 0};
  if (deadline && nx_now() >= deadline)
    return (NetAnswer){NET_EXPIRED, 0};
  struct sockaddr_in6 a6 = {0};
  struct sockaddr_in a4 = {0};
  int fd = -1, v6 = 0, err = 0, r = 0;
  if (inet_pton(AF_INET, host, &a4.sin_addr) == 1) {
    if (flags & 8)
      return (NetAnswer){NET_INVALID, 0};
    a4.sin_family = AF_INET;
    a4.sin_port = htons((uint16_t)port);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
      return nx_err(errno, 0);
    if (nx_prep(fd) != 0) {
      err = errno;
      close(fd);
      return nx_err(err, 0);
    }
    r = connect(fd, (const struct sockaddr *)&a4, sizeof a4);
    err = r == 0 ? 0 : errno;
  } else if (inet_pton(AF_INET6, host, &a6.sin6_addr) == 1) {
    if (flags & 4)
      return (NetAnswer){NET_INVALID, 0};
    a6.sin6_family = AF_INET6;
    a6.sin6_port = htons((uint16_t)port);
    v6 = 1;
    fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd < 0)
      return nx_err(errno, 0);
    if (nx_prep(fd) != 0) {
      err = errno;
      close(fd);
      return nx_err(err, 0);
    }
    r = connect(fd, (const struct sockaddr *)&a6, sizeof a6);
    err = r == 0 ? 0 : errno;
  } else {
    struct sockaddr_storage addrs[NX_MAX_ADDRS];
    socklen_t lens[NX_MAX_ADDRS];
    int count = 0;
    NetOutcome ro = nx_resolve_addrs(host, (uint16_t)port, flags, deadline,
                                     addrs, lens, &count);
    if (ro != NET_OK || count <= 0)
      return (NetAnswer){ro == NET_OK ? NET_REFUSED : ro, 0};
    if (deadline && nx_now() >= deadline)
      return (NetAnswer){NET_EXPIRED, 0};
    for (int i = 0; i < count; i++) {
      if (deadline && nx_now() >= deadline)
        return (NetAnswer){NET_EXPIRED, 0};
      fd = socket(addrs[i].ss_family, SOCK_STREAM, 0);
      if (fd < 0) {
        err = errno;
        continue;
      }
      if (nx_prep(fd) != 0) {
        err = errno;
        close(fd);
        fd = -1;
        continue;
      }
      r = connect(fd, (const struct sockaddr *)&addrs[i], lens[i]);
      err = r == 0 ? 0 : errno;
      if (r == 0 || err == EINPROGRESS || err == EALREADY || err == EINTR) {
        v6 = addrs[i].ss_family == AF_INET6;
        break;
      }
      close(fd);
      fd = -1;
    }
    if (fd < 0)
      return nx_err(err ? err : ECONNREFUSED, 0);
  }
  if (r != 0 && err != EISCONN && err != EINPROGRESS && err != EALREADY &&
      err != EINTR) {
    close(fd);
    return nx_err(err, 0);
  }
  int in_prog = (r != 0 && err != EISCONN);
  NxSock *s = nx_alloc_slot();
  if (!s) {
    close(fd);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  s->fd = fd;
  s->is_v6 = (unsigned char)v6;
  s->begun = (unsigned char)in_prog;
  if (flags & 1) {
    s->is_tls = 1;
    if (nx_tls_attach(s, 0, host, (flags & 2) != 0) != 0) {
      nx_close_slot(s);
      return (NetAnswer){NET_FAILED, 0};
    }
  }
  if (nx_ev_sync(s, (unsigned char)(in_prog ? 2 : 1)) != 0) {
    nx_close_slot(s);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  return (NetAnswer){NET_OK, s->handle};
}
NetAnswer nx_accept(void *ctx, uint64_t lh, uint64_t flags) {
  (void)ctx;
  NxSock *ls = nx_get(lh);
  if (!ls)
    return (NetAnswer){NET_MISSING, 0};
#ifdef __APPLE__
  int probe = kqueue();
  if (probe < 0)
    return nx_err(errno, 0);
  close(probe);
#endif
  struct sockaddr_storage ss;
  socklen_t sl = sizeof ss;
  int fd;
  do
    fd = accept(ls->fd, (struct sockaddr *)&ss, &sl);
  while (fd < 0 && errno == EINTR);
  if (fd < 0)
    return nx_err(errno, 1);
  if (nx_prep(fd) != 0) {
    int e = errno;
    close(fd);
    return nx_err(e, 0);
  }
  NxSock *cs = nx_alloc_slot();
  if (!cs) {
    close(fd);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  cs->fd = fd;
  cs->is_v6 = (unsigned char)(ss.ss_family == AF_INET6);
  if (ls->listen_tls || (flags & 1)) {
    cs->is_tls = 1;
    if (nx_tls_attach(cs, 1, NULL, 0) != 0) {
      nx_close_slot(cs);
      return (NetAnswer){NET_FAILED, 0};
    }
  }
  if (nx_ev_sync(cs, 1) != 0) {
    nx_close_slot(cs);
    return (NetAnswer){NET_EXHAUSTED, 0};
  }
  return (NetAnswer){NET_OK, cs->handle};
}
NetAnswer nx_recv(void *ctx, uint64_t h, unsigned char *p, size_t n) {
  (void)ctx;
  NxSock *s = nx_get(h);
  if (!s)
    return (NetAnswer){NET_MISSING, 0};
  if (s->cancelled)
    return (NetAnswer){NET_CLOSED, 0};
  if (!n)
    return (NetAnswer){NET_OK, 0};
  if (s->is_tls)
    return nx_tls_recv(s, p, n);
  ssize_t r;
  do
    r = read(s->fd, p, n);
  while (r < 0 && errno == EINTR);
  return r < 0 ? nx_err(errno, 1) : (NetAnswer){NET_OK, (uint64_t)r};
}
NetAnswer nx_send(void *ctx, uint64_t h, const unsigned char *p, size_t n) {
  (void)ctx;
  NxSock *s = nx_get(h);
  if (!s)
    return (NetAnswer){NET_MISSING, 0};
  if (s->cancelled)
    return (NetAnswer){NET_CLOSED, 0};
  if (!n)
    return (NetAnswer){NET_OK, 0};
  if (s->high_water > 0 && !(s->is_tls && s->tls_blocked)) {
    /* The system is asked only if the answer can matter. What is queued is at
       most what it said last and all that was written since. TLS writes more
       than it is given, so there it is asked each time. */
    if (s->is_tls || s->unsettled >= s->high_water ||
        n > s->high_water - s->unsettled)
      s->unsettled = nx_pending_bytes(s);
    if (s->unsettled >= s->high_water)
      return (NetAnswer){NET_AGAIN, 2};
    uint64_t budget = s->high_water - s->unsettled;
    if (n > budget)
      n = (size_t)budget;
  }
  if (s->is_tls)
    return nx_tls_send(s, p, n);
  ssize_t r;
  do
    r = write(s->fd, p, n);
  while (r < 0 && errno == EINTR);
  if (r > 0)
    s->unsettled += (uint64_t)r;
  return r < 0 ? nx_err(errno, 2) : (NetAnswer){NET_OK, (uint64_t)r};
}
NetAnswer nx_wait(void *ctx, uint64_t deadline, unsigned char *ev, size_t n) {
  (void)ctx;
  size_t max_ev = n / 8, out_n = 0;
  if (!max_ev)
    return (NetAnswer){NET_INVALID, 0};
  if (nx_stop_flag) {
    nx_stop_flag = 0;
    memset(ev, 0, 8);
    ev[4] = 8;
    return (NetAnswer){NET_OK, 1};
  }
  if (nx_cancel_flag) {
    nx_cancel_flag = 0;
    memset(ev, 0, 8);
    ev[4] = 16;
    return (NetAnswer){NET_OK, 1};
  }
  if (nx_ev_open() != 0)
    return (NetAnswer){NET_FAILED, 0};
  uint64_t at = nx_now(), left = deadline > at ? deadline - at : 0;
  left = left / 1000000 + (left % 1000000 != 0);
  int ms = (int)(left < 1000000 ? left : 1000000);
#if defined(__APPLE__)
  struct kevent ke[128];
  int want = (int)(max_ev < 128 ? max_ev : 128);
  struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000};
  int r = kevent(nx_ev, NULL, 0, ke, want, &ts);
  if (r < 0 && errno == EINTR)
    return (NetAnswer){NET_AGAIN, 0};
  if (r < 0)
    return nx_err(errno, 0);
  if (r == 0)
    return (NetAnswer){left < 1000000 ? NET_EXPIRED : NET_AGAIN, 0};
  for (int i = 0; i < r; i++) {
    unsigned char mask = 0;
    uint32_t h = 0;
    if (ke[i].filter == EVFILT_SIGNAL)
      mask = 8;
    else if (ke[i].filter == EVFILT_USER)
      mask = 16;
    else if (ke[i].filter == EVFILT_READ &&
             (uint32_t)(uintptr_t)ke[i].udata == UINT32_MAX) {
      char drain[16];
      while (nx_ctrl_fd >= 0 && read(nx_ctrl_fd, drain, sizeof drain) > 0) {
      }
      mask = 8;
    } else {
      h = (uint32_t)(uintptr_t)ke[i].udata;
      if (ke[i].filter == EVFILT_READ)
        mask |= 1;
      if (ke[i].filter == EVFILT_WRITE)
        mask |= 2;
      if (ke[i].flags & (EV_EOF | EV_ERROR))
        mask |= 4;
    }
    ev[out_n * 8 + 0] = (unsigned char)(h & 0xff);
    ev[out_n * 8 + 1] = (unsigned char)((h >> 8) & 0xff);
    ev[out_n * 8 + 2] = (unsigned char)((h >> 16) & 0xff);
    ev[out_n * 8 + 3] = (unsigned char)((h >> 24) & 0xff);
    ev[out_n * 8 + 4] = mask;
    ev[out_n * 8 + 5] = ev[out_n * 8 + 6] = ev[out_n * 8 + 7] = 0;
    out_n++;
  }
  return (NetAnswer){NET_OK, out_n};
#elif defined(__linux__)
  struct epoll_event ee[128];
  int want = (int)(max_ev < 128 ? max_ev : 128);
  int r = epoll_wait(nx_ev, ee, want, ms);
  if (r < 0 && errno == EINTR)
    return (NetAnswer){NET_AGAIN, 0};
  if (r < 0)
    return nx_err(errno, 0);
  if (r == 0)
    return (NetAnswer){left < 1000000 ? NET_EXPIRED : NET_AGAIN, 0};
  for (int i = 0; i < r; i++) {
    uint32_t h = ee[i].data.u32;
    unsigned char mask = 0;
    if (!h) {
      uint64_t v = 0;
      while (read(nx_wake, &v, 8) > 0) {
      }
      if (nx_stop_flag) {
        nx_stop_flag = 0;
        mask = 8;
      } else
        mask = 16;
    } else if (h == UINT32_MAX) {
      char drain[16];
      while (nx_ctrl_fd >= 0 && read(nx_ctrl_fd, drain, sizeof drain) > 0) {
      }
      h = 0;
      mask = 8;
    } else {
      if (ee[i].events & EPOLLIN)
        mask |= 1;
      if (ee[i].events & EPOLLOUT)
        mask |= 2;
      if (ee[i].events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP))
        mask |= 4;
    }
    ev[out_n * 8 + 0] = (unsigned char)(h & 0xff);
    ev[out_n * 8 + 1] = (unsigned char)((h >> 8) & 0xff);
    ev[out_n * 8 + 2] = (unsigned char)((h >> 16) & 0xff);
    ev[out_n * 8 + 3] = (unsigned char)((h >> 24) & 0xff);
    ev[out_n * 8 + 4] = mask;
    ev[out_n * 8 + 5] = ev[out_n * 8 + 6] = ev[out_n * 8 + 7] = 0;
    out_n++;
  }
  return (NetAnswer){NET_OK, out_n};
#else
  struct pollfd pf[NETX_SOCKETS + 1];
  uint32_t hs[NETX_SOCKETS + 1];
  nfds_t m = 0;
  if (nx_ctrl_fd >= 0) {
    pf[m] = (struct pollfd){nx_ctrl_fd, POLLIN, 0};
    hs[m++] = UINT32_MAX;
  }
  for (uint32_t i = 1; i < nx_cap && m < NETX_SOCKETS + 1; i++)
    if (nx_tab[i].active && nx_tab[i].watch) {
      pf[m] = (struct pollfd){
          nx_tab[i].fd,
          (short)(((nx_tab[i].watch & 1) ? POLLIN : 0) |
                  ((nx_tab[i].watch & 2) ? POLLOUT : 0)),
          0};
      hs[m++] = nx_tab[i].handle;
    }
  int r = poll(pf, m, ms);
  if (r < 0 && errno == EINTR)
    return (NetAnswer){NET_AGAIN, 0};
  if (r < 0)
    return nx_err(errno, 0);
  if (r == 0)
    return (NetAnswer){left < 1000000 ? NET_EXPIRED : NET_AGAIN, 0};
  for (nfds_t i = 0; i < m && out_n < max_ev; i++)
    if (pf[i].revents) {
      unsigned char mask = 0;
      uint32_t h = hs[i];
      if (h == UINT32_MAX) {
        char drain[16];
        while (nx_ctrl_fd >= 0 && read(nx_ctrl_fd, drain, sizeof drain) > 0) {
        }
        h = 0;
        mask = 8;
      } else {
        if (pf[i].revents & POLLIN)
          mask |= 1;
        if (pf[i].revents & POLLOUT)
          mask |= 2;
        if (pf[i].revents & (POLLERR | POLLHUP | POLLNVAL))
          mask |= 4;
      }
      ev[out_n * 8 + 0] = (unsigned char)(h & 0xff);
      ev[out_n * 8 + 1] = (unsigned char)((h >> 8) & 0xff);
      ev[out_n * 8 + 2] = (unsigned char)((h >> 16) & 0xff);
      ev[out_n * 8 + 3] = (unsigned char)((h >> 24) & 0xff);
      ev[out_n * 8 + 4] = mask;
      ev[out_n * 8 + 5] = ev[out_n * 8 + 6] = ev[out_n * 8 + 7] = 0;
      out_n++;
    }
  return (NetAnswer){NET_OK, out_n};
#endif
}
NetAnswer nx_ctl(void *ctx, uint64_t cmd, uint64_t h, uint64_t arg) {
  (void)ctx;
  NxSock *s;
  switch (cmd) {
  case 0:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    nx_close_slot(s);
    return (NetAnswer){NET_OK, 0};
  case 1:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){nx_ev_sync(s, (unsigned char)(arg & 3)) == 0 ? NET_OK
                                                                    : NET_FAILED,
                       0};
  case 2: {
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    struct sockaddr_storage ss;
    socklen_t sl = sizeof ss;
    if (getsockname(s->fd, (struct sockaddr *)&ss, &sl) != 0)
      return nx_err(errno, 0);
    return (NetAnswer){
        NET_OK, ss.ss_family == AF_INET6
                    ? ntohs(((struct sockaddr_in6 *)&ss)->sin6_port)
                    : ntohs(((struct sockaddr_in *)&ss)->sin_port)};
  }
  case 3: {
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    if (!s->begun)
      return (NetAnswer){NET_OK, 0};
    struct pollfd pf = {s->fd, POLLOUT, 0};
    if (poll(&pf, 1, 0) < 1)
      return (NetAnswer){NET_AGAIN, 2};
    int e = 0;
    socklen_t el = sizeof e;
    if (getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &e, &el) != 0)
      return nx_err(errno, 0);
    if (!e) {
      s->begun = 0;
      return (NetAnswer){NET_OK, 0};
    }
    if (e == EINPROGRESS || e == EALREADY)
      return (NetAnswer){NET_AGAIN, 2};
    return nx_err(e, 0);
  }
  case 4:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return shutdown(s->fd, SHUT_WR) == 0 ? (NetAnswer){NET_OK, 0}
                                         : nx_err(errno, 0);
  case 5:
    if (nx_sig_armed)
      return (NetAnswer){NET_OK, 0};
    if (nx_ev_open() != 0)
      return (NetAnswer){NET_FAILED, 0};
#if defined(__APPLE__)
    {
      struct kevent ks[2];
      signal(SIGINT, SIG_IGN);
      signal(SIGTERM, SIG_IGN);
      EV_SET(&ks[0], SIGINT, EVFILT_SIGNAL, EV_ADD | EV_CLEAR, 0, 0, 0);
      EV_SET(&ks[1], SIGTERM, EVFILT_SIGNAL, EV_ADD | EV_CLEAR, 0, 0, 0);
      if (kevent(nx_ev, ks, 2, NULL, 0, NULL) < 0)
        return (NetAnswer){NET_FAILED, 0};
    }
#else
    signal(SIGINT, nx_on_sig);
    signal(SIGTERM, nx_on_sig);
#endif
    nx_sig_armed = 1;
    return (NetAnswer){NET_OK, 0};
  case 6:
    return (NetAnswer){NET_OK, (nx_stop_flag || nx_cancel_flag) ? 1 : 0};
  case 7:
    if (!h) {
      nx_cancel_flag = 1;
      nx_ev_wake();
      return (NetAnswer){NET_OK, 0};
    }
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    s->cancelled = 1;
    nx_ev_wake();
    return (NetAnswer){NET_OK, 0};
  case 8: {
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    if (arg < 4096)
      arg = 4096;
    if (arg > 16777216)
      arg = 16777216;
    s->high_water = (uint32_t)arg;
    s->hw_explicit = 1;
    int sb = (int)arg;
    (void)setsockopt(s->fd, SOL_SOCKET, SO_SNDBUF, &sb, sizeof sb);
    return (NetAnswer){NET_OK, 0};
  }
  case 9:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return s->is_tls ? nx_tls_handshake(s) : (NetAnswer){NET_OK, 0};
  case 10:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    if (s->is_tls)
      nx_tls_shutdown(s);
    return (NetAnswer){NET_OK, 0};
  case 11:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){NET_OK, s->is_tls};
  case 12:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){NET_OK, s->is_v6};
  case 13:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){NET_OK, s->tls_dir};
  case 14:
    return (NetAnswer){NET_OK, nx_live};
  case 15:
    return (NetAnswer){NET_OK, NETX_SOCKETS};
  case 16:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){NET_OK, nx_pending_bytes(s)};
  case 17:
    nx_conn_deadline = arg;
    return (NetAnswer){NET_OK, 0};
  case 18:
    if (arg < 500)
      arg = 500;
    if (arg > 60000)
      arg = 60000;
    nx_timeout_ms = arg;
    return (NetAnswer){NET_OK, 0};
  case 19:
    return nx_supervise(h, arg);
  case 20:
    return (NetAnswer){NET_OK, nx_supervisor_is_worker()
                                   ? (uint64_t)(nx_supervisor_worker_id() + 1)
                                   : 0};
  case 21:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    s->stream_bits = (unsigned char)(arg & 0xffu);
    return (NetAnswer){NET_OK, 0};
  case 22:
    s = nx_get(h);
    if (!s)
      return (NetAnswer){NET_MISSING, 0};
    return (NetAnswer){NET_OK, s->stream_bits};
  default:
    return (NetAnswer){NET_INVALID, 0};
  }
}
NetAnswer nx_resolve(void *ctx, const unsigned char *hb, size_t hn,
                     unsigned char *out, size_t out_n) {
  (void)ctx;
  uint64_t deadline = nx_conn_deadline;
  nx_conn_deadline = 0;
  char host[256], buf[INET6_ADDRSTRLEN];
  if (!hn || nx_host_cstr(hb, hn, host) != 0)
    return (NetAnswer){NET_INVALID, 0};
  struct sockaddr_storage addrs[NX_MAX_ADDRS];
  socklen_t lens[NX_MAX_ADDRS];
  int count = 0;
  NetOutcome ro =
      nx_resolve_addrs(host, 0, 0, deadline, addrs, lens, &count);
  if (ro != NET_OK || count <= 0)
    return (NetAnswer){ro == NET_OK ? NET_REFUSED : ro, 0};
  const void *src =
      addrs[0].ss_family == AF_INET6
          ? (const void *)&((const struct sockaddr_in6 *)&addrs[0])->sin6_addr
          : (const void *)&((const struct sockaddr_in *)&addrs[0])->sin_addr;
  if (!inet_ntop(addrs[0].ss_family, src, buf, sizeof buf))
    return (NetAnswer){NET_FAILED, 0};
  size_t len = strlen(buf);
  if (len > out_n)
    return (NetAnswer){NET_INVALID, 0};
  memcpy(out, buf, len);
  return (NetAnswer){NET_OK, len};
}
