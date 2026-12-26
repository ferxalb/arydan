/* examples/system/server.ery in C, for benchmarks/http.c: the same places,
   buffers, system calls, limits and answers, and the same grammar. It passes
   tests/differential/client.c. Linux only. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
enum { PLACES = 63, ROOM = 8192, REPLY = 512, FIELDS = 64 };
#define PATIENCE UINT64_C(5000000000)
typedef enum { OK, PARTIAL, INVALID, LARGE, CODING, VERSION } Status;
typedef enum { OTHER, GET, HEAD, OPTIONS } Method;
typedef struct {
  Status status;
  Method method;
  bool close;
  size_t target, target_end, head;
  uint64_t body;
} Request;
static Request refused(Status s) {
  return (Request){.status = s, .close = true};
}
static Request unfinished(size_t have) {
  return refused(have >= ROOM ? LARGE : PARTIAL);
}
static bool is_token(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
         c == '!' || (c >= 35 && c <= 39) || c == '*' || c == '+' || c == '^' ||
         c == '`' || c == '|' || c == '~';
}
static bool is_text(unsigned char c) {
  return (c >= 32 && c != 127) || c == '\t';
}
static bool is_blank(unsigned char c) { return c == ' ' || c == '\t'; }
static bool is_named(const char *a, size_t n, const char *lower) {
  if (n != strlen(lower))
    return false;
  for (size_t i = 0; i < n; i++) {
    const char c = a[i] >= 'A' && a[i] <= 'Z' ? (char)(a[i] + 32) : a[i];
    if (c != lower[i])
      return false;
  }
  return true;
}
static bool has_option(const char *v, size_t n, const char *lower) {
  bool found = false;
  size_t from = 0;
  for (size_t i = 0; i <= n; i++)
    if (i == n || v[i] == ',') {
      size_t low = from, high = i;
      while (low < high && is_blank((unsigned char)v[low]))
        low++;
      while (high > low && is_blank((unsigned char)v[high - 1]))
        high--;
      found |= is_named(v + low, high - low, lower);
      from = i + 1;
    }
  return found;
}
typedef struct {
  unsigned hosts, lengths, codings;
  uint64_t body;
  bool close, keep, valid;
} Fields;
static void field(Fields *f, const char *name, size_t n, const char *value,
                  size_t m) {
  if (is_named(name, n, "host")) {
    f->hosts++;
    for (size_t i = 0; i < m; i++) {
      const unsigned char c = (unsigned char)value[i];
      if (c <= 32 || c >= 127 || c == ',' || c == '/')
        f->valid = false;
    }
  } else if (is_named(name, n, "content-length")) {
    if (!m || m > 18 || f->lengths)
      f->valid = false;
    f->body = 0;
    for (size_t i = 0; i < m && f->valid; i++) {
      if (value[i] < '0' || value[i] > '9')
        f->valid = false;
      else
        f->body = f->body * 10 + (uint64_t)(value[i] - '0');
    }
    f->lengths++;
  } else if (is_named(name, n, "transfer-encoding"))
    f->codings++;
  else if (is_named(name, n, "connection")) {
    f->close |= has_option(value, m, "close");
    f->keep |= has_option(value, m, "keep-alive");
  }
}
static Request parse(const char *b, size_t n) {
  size_t i = 0;
  while (i < n && i < 32 && is_token((unsigned char)b[i]))
    i++;
  if (i == n)
    return unfinished(n);
  if (!i || b[i] != ' ')
    return refused(INVALID);
  Request r = {.status = OK};
  r.method = i == 3 && !memcmp(b, "GET", 3)       ? GET
             : i == 4 && !memcmp(b, "HEAD", 4)    ? HEAD
             : i == 7 && !memcmp(b, "OPTIONS", 7) ? OPTIONS
                                                  : OTHER;
  r.target = ++i;
  while (i < n && b[i] > 32 && b[i] < 127 && b[i] != '#')
    i++;
  if (r.target < n && b[r.target] != '/' &&
      (b[r.target] != '*' || r.method != OPTIONS))
    return refused(INVALID);
  if (i > r.target + 1 && b[r.target] == '*')
    return refused(INVALID);
  if (i == n)
    return unfinished(n);
  if (i == r.target || b[i] != ' ')
    return refused(INVALID);
  r.target_end = i++;
  static const char form[] = "HTTP/d.d\r\n";
  for (size_t k = 0; k < sizeof form - 1; k++) {
    if (i + k >= n)
      return unfinished(n);
    const char c = b[i + k];
    if (form[k] == 'd' ? c < '0' || c > '9' : c != form[k])
      return refused(INVALID);
  }
  const int minor = b[i + 7] - '0';
  if (b[i + 5] != '1' || minor > 1)
    return refused(VERSION);
  i += sizeof form - 1;
  Fields f = {.valid = true};
  for (unsigned count = 0; i < n; count++) {
    if (b[i] == '\r') {
      if (i + 1 >= n)
        return unfinished(n);
      if (b[i + 1] != '\n' || f.hosts > 1 || (minor == 1 && !f.hosts))
        return refused(INVALID);
      if (f.codings)
        return refused(f.lengths || !minor ? INVALID : CODING);
      r.close = f.close || (!minor && !f.keep);
      r.head = i + 2;
      r.body = f.body;
      return r;
    }
    if (count == FIELDS)
      return refused(LARGE);
    const size_t name = i;
    while (i < n && is_token((unsigned char)b[i]))
      i++;
    if (i == n)
      return unfinished(n);
    if (i == name || b[i] != ':')
      return refused(INVALID);
    const size_t name_end = i++;
    while (i < n && is_blank((unsigned char)b[i]))
      i++;
    const size_t low = i;
    while (i < n && is_text((unsigned char)b[i]))
      i++;
    if (i == n)
      return unfinished(n);
    if (b[i] != '\r')
      return refused(INVALID);
    if (i + 1 >= n)
      return unfinished(n);
    if (b[i + 1] != '\n')
      return refused(INVALID);
    size_t high = i;
    while (high > low && is_blank((unsigned char)b[high - 1]))
      high--;
    field(&f, b + name, name_end - name, b + low, high - low);
    if (!f.valid)
      return refused(INVALID);
    i += 2;
  }
  return unfinished(n);
}
/* A connection. `ending` is 1 to close after the answer and 2 to read on for a
   while first. */
typedef struct {
  uint64_t until, skip;
  size_t have, length, sent;
  unsigned char ending, phase;
} Place;
static Place place[PLACES];
static char input[PLACES][ROOM], output[PLACES][REPLY];
static struct pollfd asked[1 + PLACES];
static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}
static void put(char *out, size_t *at, const char *text, size_t n) {
  memcpy(out + *at, text, n);
  *at += n;
}
static void put_text(char *out, size_t *at, const char *text) {
  put(out, at, text, strlen(text));
}
static void put_number(char *out, size_t *at, size_t v) {
  char digit[20];
  size_t i = sizeof digit;
  do
    digit[--i] = (char)('0' + v % 10);
  while (v /= 10);
  put(out, at, digit + i, sizeof digit - i);
}
static const char *reason(unsigned code) {
  switch (code) {
  case 200:
    return " OK";
  case 400:
    return " Bad Request";
  case 404:
    return " Not Found";
  case 405:
    return " Method Not Allowed";
  case 408:
    return " Request Timeout";
  case 413:
    return " Content Too Large";
  case 431:
    return " Request Header Fields Too Large";
  case 501:
    return " Not Implemented";
  default:
    return " HTTP Version Not Supported";
  }
}
static size_t respond(char *out, unsigned code, const char *extra,
                      const char *body, bool head, bool close) {
  size_t at = 0;
  put_text(out, &at, "HTTP/1.1 ");
  put_number(out, &at, code);
  put_text(out, &at, reason(code));
  put_text(out, &at, "\r\n");
  put_text(out, &at, extra);
  put_text(out, &at, "Content-Length: ");
  put_number(out, &at, strlen(body));
  put_text(out, &at, "\r\n");
  if (close)
    put_text(out, &at, "Connection: close\r\n");
  put_text(out, &at, "\r\n");
  if (!head)
    put_text(out, &at, body);
  return at;
}
static size_t answer(const Request *r, const char *in, char *out) {
  const size_t n = r->target_end - r->target;
  const bool head = r->method == HEAD;
  if (n != 7 || memcmp(in + r->target, "/health", 7))
    return respond(out, 404, "Content-Type: text/plain\r\n", "not found\n",
                   head, r->close);
  if (r->method != GET && !head)
    return respond(out, 405, "Allow: GET, HEAD\r\n", "", false, r->close);
  return respond(out, 200, "Content-Type: application/json\r\n",
                 "{\"status\":\"ok\"}\n", head, r->close);
}
static void refuse(Place *p, char *out, unsigned code) {
  p->length = respond(out, code, "", "", false, true);
  p->ending = 2;
}
static void drop(Place *p, char *in, size_t n) {
  p->have -= n;
  memmove(in, in + n, p->have);
}
/* False once the connection is to be closed. */
static bool proceed(Place *p, int fd, char *in, char *out, uint64_t t) {
  static const unsigned code[] = {200, 0, 400, 431, 501, 505};
  for (;;) {
    if (p->length) {
      while (p->sent < p->length) {
        ssize_t n;
        do
          n = send(fd, out + p->sent, p->length - p->sent, MSG_NOSIGNAL);
        while (n < 0 && errno == EINTR);
        if (n < 0 && errno == EAGAIN)
          return true;
        if (n <= 0)
          return false;
        p->sent += (size_t)n;
      }
      p->sent = p->length = 0;
      if (p->ending == 1)
        return false;
      if (p->ending == 2) {
        p->phase = 2;
        p->have = 0;
        p->until = t + 250000000;
        return true;
      }
    }
    if (p->skip) {
      const size_t n = p->skip < p->have ? (size_t)p->skip : p->have;
      p->skip -= n;
      drop(p, in, n);
    }
    if (!p->have)
      return true;
    const Request r = parse(in, p->have);
    if (r.status == PARTIAL)
      return true;
    if (r.status != OK)
      refuse(p, out, code[r.status]);
    else if (r.body > ROOM)
      refuse(p, out, 413);
    else {
      p->length = answer(&r, in, out);
      p->skip = r.body;
      drop(p, in, r.head);
      p->until = t + PATIENCE;
      if (r.close)
        p->ending = r.body ? 2 : 1;
    }
  }
}
static bool ready(Place *p, int fd, char *in, char *out, uint64_t t) {
  if (!p->length) {
    ssize_t n;
    do
      n = recv(fd, in + p->have, ROOM - p->have, 0);
    while (n < 0 && errno == EINTR);
    if (n < 0 && errno == EAGAIN)
      return true;
    if (n <= 0)
      return false;
    if (p->phase == 2)
      return (p->skip += (size_t)n) < 1 << 20;
    p->have += (size_t)n;
  }
  return proceed(p, fd, in, out, t);
}
static bool late(Place *p, int fd, char *in, char *out, uint64_t t) {
  if (p->phase == 2 || p->length || (!p->have && !p->skip))
    return false;
  p->skip = 0;
  refuse(p, out, 408);
  return proceed(p, fd, in, out, t);
}
static int serve(int listener, uint64_t connections, unsigned places) {
  uint64_t accepted = 0, rest = 0, t = now();
  unsigned open = 0;
  while (accepted < connections || open) {
    uint64_t soonest = UINT64_MAX;
    unsigned used = 0, free_place = places;
    for (unsigned k = 0; k < places; k++) {
      const Place *p = &place[k];
      if (!p->phase) {
        free_place = free_place == places ? k : free_place;
        continue;
      }
      used = k + 1;
      asked[1 + k].events = p->length ? POLLOUT : POLLIN;
      soonest = p->until < soonest ? p->until : soonest;
    }
    asked[0] = (struct pollfd){.fd = -1, .events = POLLIN};
    if (accepted < connections && free_place < places) {
      if (t >= rest)
        asked[0].fd = listener;
      else
        soonest = rest < soonest ? rest : soonest;
    }
    const uint64_t left = soonest > t ? soonest - t : 0;
    const struct timespec wait = {(time_t)(left / 1000000000),
                                  (long)(left % 1000000000)};
    bool blind = false;
    if (ppoll(asked, 1 + used, soonest == UINT64_MAX ? NULL : &wait, NULL) <
            0 &&
        errno != EINTR) {
      if (errno != ENOMEM)
        return 4;
      /* No memory to wait for all: a pause, and then a look at each. */
      struct pollfd one = {.fd = listener, .events = POLLOUT};
      poll(&one, 1, 10);
      blind = true;
      for (unsigned k = 0; k <= used; k++)
        asked[k].revents = asked[k].events;
    }
    t = now();
    for (unsigned k = 0; k < used; k++) {
      Place *p = &place[k];
      if (!p->phase)
        continue;
      const int fd = asked[1 + k].fd;
      bool stays =
          !asked[1 + k].revents || ready(p, fd, input[k], output[k], t);
      if (stays && (blind || !asked[1 + k].revents) && t >= p->until)
        stays = late(p, fd, input[k], output[k], t);
      if (stays)
        continue;
      close(fd);
      asked[1 + k].fd = -1;
      p->phase = 0;
      open--;
    }
    while (asked[0].fd >= 0 && asked[0].revents && accepted < connections) {
      unsigned k = 0;
      while (k < places && place[k].phase)
        k++;
      if (k == places)
        break;
      const int fd =
          accept4(listener, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
      if (fd < 0) {
        if (errno != EAGAIN && errno != EINTR)
          rest = t + 50000000;
        break;
      }
      const int yes = 1;
      setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
      place[k] = (Place){.phase = 1, .until = t + PATIENCE};
      asked[1 + k] = (struct pollfd){.fd = fd, .events = POLLIN};
      accepted++;
      open++;
    }
  }
  return 0;
}
int main(int argc, char **argv) {
  const uint64_t connections =
      argc > 2 ? strtoull(argv[2], NULL, 10) : UINT64_MAX;
  const unsigned places = argc > 3 ? (unsigned)atoi(argv[3]) : PLACES;
  if (!places || places > PLACES)
    return 2;
  signal(SIGPIPE, SIG_IGN);
  const int listener =
      socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  struct sockaddr_in at = {
      .sin_family = AF_INET,
      .sin_port = htons((uint16_t)(argc > 1 ? atoi(argv[1]) : 8080))};
  at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int yes = 1;
  socklen_t n = sizeof at;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  if (bind(listener, (const struct sockaddr *)&at, sizeof at) ||
      listen(listener, 128) ||
      getsockname(listener, (struct sockaddr *)&at, &n))
    return 3;
  for (unsigned k = 1; k <= PLACES; k++)
    asked[k].fd = -1;
  printf("listening on 127.0.0.1:%u\n", ntohs(at.sin_port));
  fflush(stdout);
  return serve(listener, connections, places);
}
