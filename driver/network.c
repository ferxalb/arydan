#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "network.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#ifdef __APPLE__
#include <sys/event.h>
#endif
#include <time.h>
#include <unistd.h>
enum { BACKLOG = 128, SECOND = 1000000000, MILLISECOND = 1000000 };
/* The descriptor of each place that the interpreter gave a socket. */
static int descriptor[SOCKETS];
static NetAnswer failed(int error) {
  NetOutcome what = NET_FAILED;
  if (error == EAGAIN || error == EWOULDBLOCK || error == EINPROGRESS ||
      error == EALREADY || error == ECONNABORTED)
    what = NET_AGAIN;
  else if (error == EPIPE || error == ECONNRESET)
    what = NET_CLOSED;
  else if (error == ETIMEDOUT)
    what = NET_EXPIRED;
  else if (error == ECONNREFUSED)
    what = NET_REFUSED;
  else if (error == EADDRINUSE)
    what = NET_IN_USE;
  else if (error == EMFILE || error == ENFILE || error == ENOBUFS ||
           error == ENOMEM)
    what = NET_EXHAUSTED;
  return (NetAnswer){what, 0};
}
/* The error of an attempt that leaves no socket behind. There is nothing to
   wait for then, whatever the system says. */
static NetAnswer lost(int error) {
  const NetAnswer said = failed(error);
  return said.outcome == NET_AGAIN ? (NetAnswer){NET_FAILED, 0} : said;
}
static NetAnswer dropped(int fd, int error) {
  close(fd);
  return lost(error);
}
static uint64_t now(void *context) {
  (void)context;
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t))
    return 0;
  return (uint64_t)t.tv_sec * SECOND + (uint64_t)t.tv_nsec;
}
static bool prepared(int fd) {
  return !fcntl(fd, F_SETFD, FD_CLOEXEC) && !fcntl(fd, F_SETFL, O_NONBLOCK);
}
static struct sockaddr_in named(uint64_t endpoint) {
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)endpoint);
  a.sin_addr.s_addr = htonl((uint32_t)(endpoint >> 16));
  return a;
}
static int opened(void) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd >= 0 && !prepared(fd)) {
    const int error = errno;
    close(fd);
    errno = error;
    return -1;
  }
  return fd;
}
static NetAnswer start_listening(void *context, unsigned place,
                                 uint64_t endpoint) {
  (void)context;
  const int fd = opened(), yes = 1;
  if (fd < 0)
    return lost(errno);
  struct sockaddr_in a = named(endpoint);
  socklen_t n = sizeof a;
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) ||
      bind(fd, (const struct sockaddr *)&a, sizeof a) || listen(fd, BACKLOG) ||
      getsockname(fd, (struct sockaddr *)&a, &n))
    return dropped(fd, errno);
  descriptor[place] = fd;
  return (NetAnswer){NET_OK, ntohs(a.sin_port)};
}
/* Asks after a connection that was begun: 0, EINPROGRESS or its error. macOS
   says EISCONN to a second connect after a refusal too, so there the socket is
   asked once it is ready. Nothing else reads its error. */
static int progress(int fd, const struct sockaddr_in *a) {
#ifdef __APPLE__
  struct pollfd p = {fd, POLLOUT, 0};
  int error = 0;
  socklen_t n = sizeof error;
  (void)a;
  if (poll(&p, 1, 0) < 1)
    return EINPROGRESS;
  return getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &n) ? errno : error;
#else
  return connect(fd, (const struct sockaddr *)a, sizeof *a) ? errno : 0;
#endif
}
/* macOS drops a connection that accept has no descriptor for, so whether there
   is one is asked before. A queue is the cheapest thing that needs all that a
   socket does. Another process can still take the last one in between. */
static bool room(void) {
#ifdef __APPLE__
  const int fd = kqueue();
  return fd >= 0 && !close(fd);
#else
  return true;
#endif
}
/* The same call begins a connection and asks after it. */
static NetAnswer reach(void *context, unsigned place, uint64_t endpoint,
                       bool begun) {
  (void)context;
  const int fd = begun ? descriptor[place] : opened();
  if (fd < 0)
    return lost(errno);
  const struct sockaddr_in a = named(endpoint);
  const int error = begun ? progress(fd, &a)
                    : connect(fd, (const struct sockaddr *)&a, sizeof a)
                        ? errno
                        : 0;
  if (error && error != EISCONN) {
    if (error != EINPROGRESS && error != EALREADY && error != EINTR)
      return dropped(fd, error);
    descriptor[place] = fd;
    return (NetAnswer){NET_AGAIN, 0};
  }
  descriptor[place] = fd;
  return (NetAnswer){NET_OK, 0};
}
static NetAnswer take(void *context, unsigned listener, unsigned place) {
  (void)context;
  int fd;
  if (!room())
    return failed(errno);
  do
    fd = accept(descriptor[listener], NULL, NULL);
  while (fd < 0 && errno == EINTR);
  if (fd < 0)
    return failed(errno);
  if (!prepared(fd))
    return dropped(fd, errno);
  descriptor[place] = fd;
  return (NetAnswer){NET_OK, 0};
}
static NetAnswer receive(void *context, unsigned place, unsigned char *to,
                         size_t n) {
  (void)context;
  ssize_t moved;
  do
    moved = read(descriptor[place], to, n);
  while (moved < 0 && errno == EINTR);
  return moved < 0 ? failed(errno) : (NetAnswer){NET_OK, (uint64_t)moved};
}
static NetAnswer give(void *context, unsigned place, const unsigned char *from,
                      size_t n) {
  (void)context;
  ssize_t moved;
  do
    moved = write(descriptor[place], from, n);
  while (moved < 0 && errno == EINTR);
  return moved < 0 ? failed(errno) : (NetAnswer){NET_OK, (uint64_t)moved};
}
/* Waits in steps that `poll` can state, each rounded up so that it does not end
   before the deadline. */
static NetAnswer await(void *context, NetAsk *asked, unsigned count,
                       uint64_t deadline) {
  enum { STEP = 1000000 };
  struct pollfd ready[SOCKETS];
  if (count > SOCKETS)
    return (NetAnswer){NET_FAILED, 0};
  for (unsigned k = 0; k < count; k++) {
    const bool in = asked[k].wants & NET_TO_RECEIVE,
               out = asked[k].wants & NET_TO_SEND;
    ready[k] =
        (struct pollfd){descriptor[asked[k].place],
                        (short)((in ? POLLIN : 0) | (out ? POLLOUT : 0)), 0};
  }
  for (;;) {
    const uint64_t at = now(context), left = deadline > at ? deadline - at : 0,
                   steps = left / MILLISECOND + (left % MILLISECOND != 0);
    const int n = poll(ready, count, (int)(steps < STEP ? steps : STEP));
    if (n > 0) {
      for (unsigned k = 0; k < count; k++) {
        const short is = ready[k].revents;
        asked[k].ready =
            is & (POLLERR | POLLHUP | POLLNVAL)
                ? asked[k].wants
                : (unsigned char)((is & POLLIN ? NET_TO_RECEIVE : 0) |
                                  (is & POLLOUT ? NET_TO_SEND : 0));
      }
      return (NetAnswer){NET_OK, (uint64_t)n};
    }
    if (n < 0 && errno != EINTR)
      return failed(errno);
    if (!n && steps < STEP)
      return (NetAnswer){NET_EXPIRED, 0};
  }
}
/* Never repeated: the descriptor is gone, whatever this says. */
static NetAnswer end(void *context, unsigned place) {
  (void)context;
  return (NetAnswer){close(descriptor[place]) ? NET_FAILED : NET_OK, 0};
}
const Net host_network_access = {.now = now,
                                 .listen = start_listening,
                                 .connect = reach,
                                 .accept = take,
                                 .receive = receive,
                                 .send = give,
                                 .wait = await,
                                 .close = end};
