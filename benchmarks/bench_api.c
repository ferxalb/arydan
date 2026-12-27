/* macOS kqueue-based HTTP/HTTPS benchmark and functional verifier for 0.14.0.
   Measures throughput (req/s), p50/p99 latency (us), server CPU (us/req),
   and peak RSS (KiB) via wait4/getrusage. Zero external dependencies. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif

static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}
static int cmp_u64(const void *a, const void *b) {
  uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}
static pid_t spawn_server(char **argv, unsigned *port_out) {
  int pfd[2];
  if (pipe(pfd) != 0)
    return -1;
  pid_t pid = fork();
  if (pid == 0) {
    dup2(pfd[1], 1);
    close(pfd[0]);
    close(pfd[1]);
    execv(argv[0], argv);
    _exit(127);
  }
  close(pfd[1]);
  char line[128] = {0};
  for (size_t i = 0; i + 1 < sizeof line; i++) {
    if (read(pfd[0], line + i, 1) != 1 || line[i] == '\n')
      break;
  }
  close(pfd[0]);
  const char *col = strrchr(line, ':');
  if (!col) {
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return -1;
  }
  *port_out = (unsigned)strtoul(col + 1, NULL, 10);
  return pid;
}
static int connect_host(const char *host, unsigned port) {
  int fd = -1, yes = 1;
  if (strchr(host, ':')) {
    struct sockaddr_in6 a = {0};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons((uint16_t)port);
    inet_pton(AF_INET6, host, &a.sin6_addr);
    fd = socket(AF_INET6, SOCK_STREAM, 0);
    if (fd >= 0 && connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
      close(fd);
      return -1;
    }
  } else {
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, host, &a.sin_addr);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0 && connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
      close(fd);
      return -1;
    }
  }
  if (fd >= 0)
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
  return fd;
}
static int read_resp(int fd, char *buf, size_t cap) {
  size_t have = 0, head_end = 0, body_len = 0;
  for (;;) {
    ssize_t r = read(fd, buf + have, cap - have - 1);
    if (r <= 0)
      return -1;
    have += (size_t)r;
    buf[have] = 0;
    if (!head_end) {
      char *e = strstr(buf, "\r\n\r\n");
      if (e) {
        head_end = (size_t)(e - buf) + 4;
        char *cl = strstr(buf, "Content-Length: ");
        if (cl)
          body_len = strtoul(cl + 16, NULL, 10);
      }
    }
    if (head_end && have >= head_end + body_len)
      return (int)have;
  }
}
static int bench_http_mode(const char *label, char *bin, const char *host,
                           unsigned conns, unsigned active, double seconds,
                           const char *req_text) {
  char places_s[16];
  snprintf(places_s, sizeof places_s, "%u", conns);
  char *argv[] = {bin, "0", (char *)host, places_s, NULL};
  unsigned port = 0;
  pid_t pid = spawn_server(argv, &port);
  if (pid <= 0 || !port) {
    fprintf(stderr, "failed to start %s\n", label);
    return 1;
  }
  int *fds = calloc(conns, sizeof(int));
  char *rbuf = malloc(conns * 1024);
  size_t *have = calloc(conns, sizeof(size_t));
  size_t *head_end = calloc(conns, sizeof(size_t));
  size_t *body_len = calloc(conns, sizeof(size_t));
  uint64_t *sent_at = calloc(conns, sizeof(uint64_t));
  size_t req_len = strlen(req_text);
  int kq = kqueue();
  for (unsigned i = 0; i < conns; i++) {
    fds[i] = connect_host(host, port);
    if (fds[i] < 0) {
      fprintf(stderr, "connect %u failed (%s)\n", i, strerror(errno));
      kill(pid, SIGKILL);
      waitpid(pid, NULL, 0);
      return 1;
    }
    fcntl(fds[i], F_SETFL, O_NONBLOCK);
    struct kevent e;
    EV_SET(&e, (uintptr_t)fds[i], EVFILT_READ, EV_ADD, 0, 0,
           (void *)(uintptr_t)(i + 1));
    kevent(kq, &e, 1, NULL, 0, NULL);
  }
  /* Warmup 0.25s + measure */
  uint64_t start = now_ns(), warm = start + 250000000ULL,
           end = warm + (uint64_t)(seconds * 1e9);
  size_t lat_cap = 500000, lat_n = 0;
  uint64_t *lat = malloc(lat_cap * sizeof(uint64_t));
  uint64_t done = 0;
  for (unsigned i = 0; i < active; i++) {
    sent_at[i] = now_ns();
    if (write(fds[i], req_text, req_len) != (ssize_t)req_len) {
      fprintf(stderr, "initial write failed\n");
      return 1;
    }
  }
  struct kevent evs[128];
  while (now_ns() < end) {
    struct timespec ts = {0, 50000000};
    int r = kevent(kq, NULL, 0, evs, 128, &ts);
    uint64_t t = now_ns();
    for (int k = 0; k < r; k++) {
      unsigned idx = (unsigned)((uintptr_t)evs[k].udata - 1);
      char *b = rbuf + (size_t)idx * 1024;
      ssize_t n = read(fds[idx], b + have[idx], 1023 - have[idx]);
      if (n <= 0)
        continue;
      have[idx] += (size_t)n;
      b[have[idx]] = 0;
      if (!head_end[idx]) {
        char *e = strstr(b, "\r\n\r\n");
        if (e) {
          head_end[idx] = (size_t)(e - b) + 4;
          char *cl = strstr(b, "Content-Length: ");
          body_len[idx] = cl ? strtoul(cl + 16, NULL, 10) : 0;
        }
      }
      if (head_end[idx] && have[idx] >= head_end[idx] + body_len[idx]) {
        if (!strstr(b, "200 OK")) {
          fprintf(stderr, "unexpected response from %s: %.80s\n", label, b);
          kill(pid, SIGKILL);
          waitpid(pid, NULL, 0);
          return 1;
        }
        if (t >= warm) {
          done++;
          if (lat_n < lat_cap)
            lat[lat_n++] = t - sent_at[idx];
        }
        have[idx] = head_end[idx] = body_len[idx] = 0;
        if (t < end) {
          sent_at[idx] = now_ns();
          ssize_t w = write(fds[idx], req_text, req_len);
          (void)w;
        }
      }
    }
  }
  for (unsigned i = 0; i < conns; i++)
    close(fds[i]);
  close(kq);
  kill(pid, SIGTERM);
  struct rusage ru;
  int st = 0;
  wait4(pid, &st, 0, &ru);
  double cpu_us =
      ((double)ru.ru_utime.tv_sec + (double)ru.ru_stime.tv_sec) * 1e6 +
      (double)ru.ru_utime.tv_usec + (double)ru.ru_stime.tv_usec;
  long peak_kib = ru.ru_maxrss / 1024;
  qsort(lat, lat_n, sizeof(uint64_t), cmp_u64);
  double p50 = lat_n ? (double)lat[lat_n / 2] / 1000.0 : 0.0;
  double p99 = lat_n ? (double)lat[(lat_n * 99) / 100] / 1000.0 : 0.0;
  double rps = (double)done / seconds;
  printf("%-24s %4u/%-4u %10.0f req/s  p50 %6.1f us  p99 %6.1f us  CPU %5.2f "
         "us/req  peak %6ld KiB  exit=%d\n",
         label, active, conns, rps, p50, p99, done ? cpu_us / (double)done : 0,
         peak_kib, WIFEXITED(st) ? WEXITSTATUS(st) : -1);
  free(fds);
  free(rbuf);
  free(have);
  free(head_end);
  free(body_len);
  free(sent_at);
  free(lat);
  return 0;
}

static int bench_legacy_server(const char *label, char *bin, unsigned conns,
                               unsigned active, double seconds) {
  char c_s[16];
  snprintf(c_s, sizeof c_s, "%u", conns);
  char *argv[] = {bin, "0", "999999999", c_s, NULL};
  unsigned port = 0;
  pid_t pid = spawn_server(argv, &port);
  if (pid <= 0 || !port) {
    fprintf(stderr, "failed to start %s\n", label);
    return 1;
  }
  const char *req_text = "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
  size_t req_len = strlen(req_text);
  int *fds = calloc(conns, sizeof(int));
  char *rbuf = malloc(conns * 512);
  size_t *have = calloc(conns, sizeof(size_t));
  uint64_t *sent_at = calloc(conns, sizeof(uint64_t));
  int kq = kqueue();
  for (unsigned i = 0; i < conns; i++) {
    fds[i] = connect_host("127.0.0.1", port);
    if (fds[i] < 0)
      return 1;
    fcntl(fds[i], F_SETFL, O_NONBLOCK);
    struct kevent e;
    EV_SET(&e, (uintptr_t)fds[i], EVFILT_READ, EV_ADD, 0, 0,
           (void *)(uintptr_t)(i + 1));
    kevent(kq, &e, 1, NULL, 0, NULL);
  }
  const char *want =
      "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
      "16\r\n\r\n{\"status\":\"ok\"}\n";
  size_t want_len = strlen(want);
  uint64_t start = now_ns(), warm = start + 250000000ULL,
           end = warm + (uint64_t)(seconds * 1e9);
  size_t lat_cap = 500000, lat_n = 0;
  uint64_t *lat = malloc(lat_cap * sizeof(uint64_t)), done = 0;
  for (unsigned i = 0; i < active; i++) {
    sent_at[i] = now_ns();
    ssize_t w = write(fds[i], req_text, req_len);
    (void)w;
  }
  struct kevent evs[128];
  while (now_ns() < end) {
    struct timespec ts = {0, 50000000};
    int r = kevent(kq, NULL, 0, evs, 128, &ts);
    uint64_t t = now_ns();
    for (int k = 0; k < r; k++) {
      unsigned idx = (unsigned)((uintptr_t)evs[k].udata - 1);
      char *b = rbuf + (size_t)idx * 512;
      ssize_t n = read(fds[idx], b + have[idx], 511 - have[idx]);
      if (n <= 0)
        continue;
      have[idx] += (size_t)n;
      if (have[idx] >= want_len) {
        if (memcmp(b, want, want_len) != 0)
          return 1;
        if (t >= warm) {
          done++;
          if (lat_n < lat_cap)
            lat[lat_n++] = t - sent_at[idx];
        }
        have[idx] = 0;
        if (t < end) {
          sent_at[idx] = now_ns();
          ssize_t w = write(fds[idx], req_text, req_len);
          (void)w;
        }
      }
    }
  }
  for (unsigned i = 0; i < conns; i++)
    close(fds[i]);
  close(kq);
  kill(pid, SIGKILL);
  struct rusage ru;
  int st = 0;
  wait4(pid, &st, 0, &ru);
  double cpu_us =
      ((double)ru.ru_utime.tv_sec + (double)ru.ru_stime.tv_sec) * 1e6 +
      (double)ru.ru_utime.tv_usec + (double)ru.ru_stime.tv_usec;
  long peak_kib = ru.ru_maxrss / 1024;
  qsort(lat, lat_n, sizeof(uint64_t), cmp_u64);
  double p50 = lat_n ? (double)lat[lat_n / 2] / 1000.0 : 0.0;
  double p99 = lat_n ? (double)lat[(lat_n * 99) / 100] / 1000.0 : 0.0;
  double rps = (double)done / seconds;
  printf("%-24s %4u/%-4u %10.0f req/s  p50 %6.1f us  p99 %6.1f us  CPU %5.2f "
         "us/req  peak %6ld KiB\n",
         label, active, conns, rps, p50, p99, done ? cpu_us / (double)done : 0,
         peak_kib);
  free(fds);
  free(rbuf);
  free(have);
  free(sent_at);
  free(lat);
  return 0;
}

#ifdef __APPLE__
static OSStatus b_ssl_r(SSLConnectionRef c, void *d, size_t *l) {
  int fd = *(const int *)c;
  size_t want = *l;
  ssize_t r;
  do
    r = read(fd, d, want);
  while (r < 0 && errno == EINTR);
  if (r > 0) {
    *l = (size_t)r;
    return (size_t)r < want ? errSSLWouldBlock : errSecSuccess;
  }
  *l = 0;
  return r == 0 ? errSSLClosedGraceful : errSSLClosedAbort;
}
static OSStatus b_ssl_w(SSLConnectionRef c, const void *d, size_t *l) {
  int fd = *(const int *)c;
  size_t want = *l;
  ssize_t r;
  do
    r = write(fd, d, want);
  while (r < 0 && errno == EINTR);
  if (r > 0) {
    *l = (size_t)r;
    return (size_t)r < want ? errSSLWouldBlock : errSecSuccess;
  }
  *l = 0;
  return errSSLClosedAbort;
}
static int bench_https(const char *label, char *bin, char *p12, char *pw,
                       char *ca_path, double secs) {
  char *sargv[] = {bin, "0", "127.0.0.1", "64", "999999", p12, pw, NULL};
  unsigned port = 0;
  pid_t pid = spawn_server(sargv, &port);
  if (pid <= 0 || !port)
    return 1;
  FILE *cf = fopen(ca_path, "rb");
  if (!cf)
    return 1;
  unsigned char ca_pem[8192];
  size_t ca_n = fread(ca_pem, 1, sizeof ca_pem, cf);
  fclose(cf);
  (void)ca_n;
  const char *p1 = strstr((const char *)ca_pem, "-----BEGIN CERTIFICATE-----");
  const char *p2 = strstr((const char *)ca_pem, "-----END CERTIFICATE-----");
  if (!p1 || !p2)
    return 1;
  unsigned char der[4096];
  size_t m = 0, bits = 0;
  int acc = 0;
  for (const char *b64 = p1 + 27; b64 < p2; b64++) {
    unsigned char c = (unsigned char)*b64;
    int v = (c >= 'A' && c <= 'Z')   ? c - 'A'
            : (c >= 'a' && c <= 'z') ? c - 'a' + 26
            : (c >= '0' && c <= '9') ? c - '0' + 52
            : c == '+'               ? 62
            : c == '/'               ? 63
                                     : -1;
    if (v < 0)
      continue;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      der[m++] = (unsigned char)((acc >> bits) & 0xff);
    }
  }
  CFDataRef ca_data = CFDataCreate(NULL, der, (CFIndex)m);
  SecCertificateRef cert = SecCertificateCreateWithData(NULL, ca_data);
  CFRelease(ca_data);
  CFArrayRef anchors =
      CFArrayCreate(NULL, (const void **)&cert, 1, &kCFTypeArrayCallBacks);
  CFRelease(cert);
  int fd = connect_host("127.0.0.1", port);
  if (fd < 0)
    return 1;
  SSLContextRef ctx = SSLCreateContext(NULL, kSSLClientSide, kSSLStreamType);
  SSLSetIOFuncs(ctx, b_ssl_r, b_ssl_w);
  SSLSetConnection(ctx, &fd);
  SSLSetProtocolVersionMin(ctx, kTLSProtocol12);
  SSLSetPeerDomainName(ctx, "localhost", 9);
  SSLSetSessionOption(ctx, kSSLSessionOptionBreakOnServerAuth, true);
  for (;;) {
    OSStatus st = SSLHandshake(ctx);
    if (st == errSecSuccess)
      break;
    if (st == errSSLServerAuthCompleted) {
      SecTrustRef trust = NULL;
      SSLCopyPeerTrust(ctx, &trust);
      SecTrustSetAnchorCertificates(trust, anchors);
      SecTrustSetAnchorCertificatesOnly(trust, true);
      CFErrorRef err = NULL;
      Boolean ok = SecTrustEvaluateWithError(trust, &err);
      if (err)
        CFRelease(err);
      CFRelease(trust);
      if (!ok)
        return 1;
      continue;
    }
    return 1;
  }
  const char *req = "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
  size_t rlen = strlen(req);
  char buf[1024];
  uint64_t start = now_ns(), warm = start + 200000000ULL,
           end = warm + (uint64_t)(secs * 1e9);
  size_t cap = 200000, nlat = 0;
  uint64_t *lat = malloc(cap * sizeof(uint64_t)), done = 0;
  while (now_ns() < end) {
    uint64_t t0 = now_ns();
    size_t sent = 0;
    while (sent < rlen) {
      size_t put = 0;
      OSStatus st = SSLWrite(ctx, req + sent, rlen - sent, &put);
      if (st != errSecSuccess && st != errSSLWouldBlock)
        goto stop;
      sent += put;
    }
    size_t have = 0, he = 0, bl = 0;
    while (!he || have < he + bl) {
      size_t got = 0;
      OSStatus st = SSLRead(ctx, buf + have, sizeof buf - 1 - have, &got);
      if (got > 0) {
        have += got;
        buf[have] = 0;
        if (!he) {
          char *e = strstr(buf, "\r\n\r\n");
          if (e) {
            he = (size_t)(e - buf) + 4;
            char *cl = strstr(buf, "Content-Length: ");
            bl = cl ? strtoul(cl + 16, NULL, 10) : 0;
          }
        }
      } else if (st != errSSLWouldBlock)
        goto stop;
    }
    uint64_t t1 = now_ns();
    if (t0 >= warm) {
      done++;
      if (nlat < cap)
        lat[nlat++] = t1 - t0;
    }
  }
stop:;
  SSLClose(ctx);
  CFRelease(ctx);
  CFRelease(anchors);
  close(fd);
  kill(pid, SIGTERM);
  struct rusage ru;
  int st = 0;
  wait4(pid, &st, 0, &ru);
  double cpu_us =
      ((double)ru.ru_utime.tv_sec + (double)ru.ru_stime.tv_sec) * 1e6 +
      (double)ru.ru_utime.tv_usec + (double)ru.ru_stime.tv_usec;
  qsort(lat, nlat, sizeof(uint64_t), cmp_u64);
  double p50 = nlat ? (double)lat[nlat / 2] / 1000.0 : 0;
  double p99 = nlat ? (double)lat[(nlat * 99) / 100] / 1000.0 : 0;
  printf("%-24s TLS  1/1  %10.0f req/s  p50 %6.1f us  p99 %6.1f us  CPU %5.2f "
         "us/req  peak %6ld KiB  exit=%d\n",
         label, (double)done / secs, p50, p99, done ? cpu_us / (double)done : 0,
         ru.ru_maxrss / 1024, WIFEXITED(st) ? WEXITSTATUS(st) : -1);
  free(lat);
  return 0;
}
#endif
static int bench_users_json(const char *label, char *bin, unsigned users_n,
                            double secs) {
  char *sargv[] = {bin, "0", "127.0.0.1", "16", NULL};
  unsigned port = 0;
  pid_t pid = spawn_server(sargv, &port);
  if (pid <= 0 || !port)
    return 1;
  int fd = connect_host("127.0.0.1", port);
  if (fd < 0)
    return 1;
  char buf[8192], req[256], body[128];
  for (unsigned i = 1; i <= users_n; i++) {
    snprintf(body, sizeof body,
             "{\"name\":\"User%u\",\"email\":\"u%u%ce.dev\"}", i, i, '@');
    snprintf(req, sizeof req,
             "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
             "application/json\r\nContent-Length: %zu\r\n\r\n%s",
             strlen(body), body);
    write(fd, req, strlen(req));
    if (read_resp(fd, buf, sizeof buf) <= 0 || !strstr(buf, "201 Created"))
      return 1;
  }
  const char *get = "GET /users HTTP/1.1\r\nHost: localhost\r\n\r\n";
  size_t glen = strlen(get);
  uint64_t start = now_ns(), warm = start + 200000000ULL,
           end = warm + (uint64_t)(secs * 1e9);
  size_t cap = 200000, nlat = 0;
  uint64_t *lat = malloc(cap * sizeof(uint64_t)), done = 0;
  while (now_ns() < end) {
    uint64_t t0 = now_ns();
    write(fd, get, glen);
    if (read_resp(fd, buf, sizeof buf) <= 0 || !strstr(buf, "200 OK"))
      return 1;
    uint64_t t1 = now_ns();
    if (t0 >= warm) {
      done++;
      if (nlat < cap)
        lat[nlat++] = t1 - t0;
    }
  }
  close(fd);
  kill(pid, SIGTERM);
  struct rusage ru;
  int st = 0;
  wait4(pid, &st, 0, &ru);
  double cpu_us =
      ((double)ru.ru_utime.tv_sec + (double)ru.ru_stime.tv_sec) * 1e6 +
      (double)ru.ru_utime.tv_usec + (double)ru.ru_stime.tv_usec;
  qsort(lat, nlat, sizeof(uint64_t), cmp_u64);
  double p50 = nlat ? (double)lat[nlat / 2] / 1000.0 : 0;
  double p99 = nlat ? (double)lat[(nlat * 99) / 100] / 1000.0 : 0;
  printf("%-24s JSON(%2u)  %10.0f req/s  p50 %6.1f us  p99 %6.1f us  CPU %5.2f "
         "us/req  peak %6ld KiB  exit=%d\n",
         label, users_n, (double)done / secs, p50, p99,
         done ? cpu_us / (double)done : 0, ru.ru_maxrss / 1024,
         WIFEXITED(st) ? WEXITSTATUS(st) : -1);
  free(lat);
  return 0;
}
/* Everything that two servers answer to the same requests in the same order,
   each on a connection of its own, has to be the same bytes. */
typedef struct {
  char *bin;
  unsigned port;
  pid_t pid;
} Server;
static size_t whole_answer(unsigned port, const char *request, size_t n,
                           char *to, size_t room) {
  int fd = connect_host("127.0.0.1", port);
  size_t have = 0;
  ssize_t r;
  if (fd < 0)
    return SIZE_MAX;
  struct timeval limit = {2, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
  if (write(fd, request, n) != (ssize_t)n || shutdown(fd, SHUT_WR) != 0) {
    close(fd);
    return SIZE_MAX;
  }
  while (have < room && (r = read(fd, to + have, room - have)) != 0) {
    if (r < 0) {
      have = SIZE_MAX;
      break;
    }
    have += (size_t)r;
  }
  close(fd);
  return have;
}
static unsigned asked;
static bool answers_alike(const Server s[2], const char *request) {
  static char got[2][65536];
  size_t n[2];
  asked++;
  for (unsigned k = 0; k < 2; k++)
    n[k] = whole_answer(s[k].port, request, strlen(request), got[k],
                        sizeof got[k]);
  if (n[0] != SIZE_MAX && n[0] == n[1] && !memcmp(got[0], got[1], n[0]))
    return true;
  fprintf(stderr, "same: %.300s\n", request);
  for (unsigned k = 0; k < 2; k++)
    fprintf(stderr, "--- %s: %.*s\n", s[k].bin,
            n[k] == SIZE_MAX ? 9 : (int)(n[k] < 600 ? n[k] : 600),
            n[k] == SIZE_MAX ? "no answer" : got[k]);
  return false;
}
static bool posts_alike(const Server s[2], const char *type, const char *body) {
  static char request[16384];
  snprintf(request, sizeof request,
           "POST /users HTTP/1.1\r\nHost: a\r\n%s%s%sContent-Length: "
           "%zu\r\n\r\n%s",
           type ? "Content-Type: " : "", type ? type : "", type ? "\r\n" : "",
           strlen(body), body);
  return answers_alike(s, request);
}
static int compare_servers(char *a, char *b) {
  static const char *const plain[] = {
      "GET /health HTTP/1.1\r\nHost: a\r\n\r\n",
      "HEAD /health HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /health?x=/users HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /health HTTP/1.0\r\n\r\n",
      "GET /health HTTP/1.0\r\nConnection: x, Keep-Alive\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\r\nConnection: x , close\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\r\n\r\nHEAD /users HTTP/1.1\r\nHost: "
      "a\r\n\r\nGET /no HTTP/1.1\r\nHost: a\r\n\r\n",
      "PUT /health HTTP/1.1\r\nHost: a\r\n\r\n",
      "DELETE /users HTTP/1.1\r\nHost: a\r\n\r\n",
      "PATCH /users/1 HTTP/1.1\r\nHost: a\r\n\r\n",
      "PATCH /users/x HTTP/1.1\r\nHost: a\r\n\r\n",
      "OPTIONS * HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET * HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET / HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /healthy HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/ HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/1/2 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/1 HTTP/1.1\r\nHost: a\r\n\r\n",
      "HEAD /users/1 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/001?q HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/0 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/18446744073709551615 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/18446744073709551616 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /users/-1 HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET /health HTTP/1.1\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\r\nHost: a\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a,b\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a/b\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost:   a \t \r\n\r\n",
      "GET /health HTTP/1.1\r\nHost : a\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\r\nX: \x01\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\r\nX:\r\n\r\n",
      "GET /health HTTP/1.1\r\nHost: a\nX: b\r\n\r\n",
      "GET /health HTTP/2.0\r\nHost: a\r\n\r\n",
      "GET /health HTTP/1.2\r\nHost: a\r\n\r\n",
      "GET /health HTTX/1.1\r\nHost: a\r\n\r\n",
      "GET /hea#lth HTTP/1.1\r\nHost: a\r\n\r\n",
      "GET  /health HTTP/1.1\r\nHost: a\r\n\r\n",
      " GET /health HTTP/1.1\r\nHost: a\r\n\r\n",
      "POST /users HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: "
      "chunked\r\n\r\n0\r\n\r\n",
      "POST /users HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: "
      "chunked\r\nContent-Length: 1\r\n\r\n0",
      "POST /users HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: "
      "a\r\nTransfer-Encoding: b\r\n\r\n",
      "POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 1x\r\n\r\n",
      "POST /users HTTP/1.1\r\nHost: a\r\nContent-Length:\r\n\r\n",
      "POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: "
      "0000000000000000001\r\n\r\n0",
      "POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\nContent-Length: "
      "1\r\n\r\n0",
      "POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 4097\r\n\r\n",
      "GET /users HTTP/1.1\r\nHost: a\r\n\r\n"};
#define EMAIL(x) "\"email\":\"" x "\""
#define NAMED(x) "{\"name\":\"" x "\","
  static const char *const bodies[] = {
      NAMED("Ada") EMAIL("ada@x.d") "}", NAMED("Ada") EMAIL("ADA@X.D") "}",
      " { \"email\" : \"b@x.d\" , \"name\" : \"B\" } \r\n",
      NAMED("q\\\"\\\\\\/\\b\\f\\n\\r\\t") EMAIL("c@x.d") "}",
      NAMED("\\u0041\\u00e9\\u20ac\\ud83d\\ude00\\u0001") EMAIL("d@x.d") "}",
      NAMED("\\ud83d") EMAIL("e@x.d") "}",
      NAMED("\\ude00") EMAIL("e@x.d") "}",
      NAMED("\\ud83d\\u0041") EMAIL("e@x.d") "}",
      NAMED("\\u12g4") EMAIL("e@x.d") "}", NAMED("\\x") EMAIL("e@x.d") "}",
      NAMED("a\nb") EMAIL("e@x.d") "}", NAMED("") EMAIL("e@x.d") "}",
      NAMED("a") EMAIL("") "}", NAMED("a") EMAIL("@x.d") "}",
      NAMED("a") EMAIL("a@.dev") "}", NAMED("a") EMAIL("a@x.") "}",
      NAMED("a") EMAIL("a@xdev") "}", NAMED("a") EMAIL("a@b.c") "}",
      NAMED("a") EMAIL("a@b") "}", NAMED("a") EMAIL("f@x.d") ",}",
      NAMED("a") EMAIL("f@x.d") "} x", NAMED("a") EMAIL("f@x.d"),
      NAMED("a") NAMED("b") EMAIL("g@x.d") "}",
      NAMED("a") "\"name\":\"b\"," EMAIL("g@x.d") "}",
      NAMED("a") "\"other\":1," EMAIL("h@x.d") "}",
      "{\"name\":1}", "{\"email\":null}", "{\"name\":01}", "{\"name\":-}",
      "{\"name\":1.}", "{\"name\":1e+}", "{\"name\":-0.5E+9}", "{\"name\":tru}",
      "{\"name\":true}", "{\"name\":[1,{\"a\":[]},\"\\u00e9\"]}",
      "{\"name\":[1,]}", "{\"name\":{\"a\":1,}}", "{\"name\":{}}",
      "{\"name\":[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]}",
      "{\"name\":[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]"
      "}",
      "{\"n\\u0061me\":\"a\"}", "{\"name\":\"a\"}", "{" EMAIL("i@x.d") "}",
      "{}", "{,}", "{\"name\"}", "{\"name\":}", "{name:1}", "[]", "", "null",
      "{bad}"};
  Server s[2] = {{.bin = a}, {.bin = b}};
  bool alike = true;
  for (unsigned k = 0; k < 2; k++) {
    char *argv[] = {s[k].bin, "0", "::", "128", NULL};
    s[k].pid = spawn_server(argv, &s[k].port);
    alike = alike && s[k].pid > 0 && s[k].port;
  }
  for (unsigned turn = 0; alike && turn < 2; turn++) {
    for (size_t k = 0; alike && k < sizeof bodies / sizeof *bodies; k++)
      alike = posts_alike(s, "application/json", bodies[k]);
    for (size_t k = 0; alike && k < sizeof plain / sizeof *plain; k++)
      alike = answers_alike(s, plain[k]);
  }
  static const char *const types[] = {
      NULL, "text/plain", "Application/JSON; charset=utf-8", "application/jso"};
  for (size_t k = 0; alike && k < sizeof types / sizeof *types; k++)
    alike = posts_alike(s, types[k], "{}");
  /* The lengths of both strings, and more users than there may be. */
  static const unsigned lengths[][2] = {{63, 9}, {64, 9}, {65, 9},
                                        {1, 95}, {1, 96}, {1, 97}};
  char body[512], name[128], mail[128];
  for (unsigned k = 0; alike && k < 6 + 70; k++) {
    memset(name, 'n', sizeof name);
    memset(mail, 'm', sizeof mail);
    const unsigned n = k < 6 ? lengths[k][0] : 3, m = k < 6 ? lengths[k][1] : 12;
    name[n] = 0;
    memcpy(mail + m - 4, "@x.d", 5);
    mail[0] = (char)('a' + k % 26);
    mail[1] = (char)('a' + k / 26);
    snprintf(body, sizeof body, "{\"name\":\"%s\",\"email\":\"%s\"}", name, mail);
    alike = posts_alike(s, "application/json", body) &&
            (k % 10 || answers_alike(s, plain[sizeof plain / sizeof *plain - 1]));
  }
  for (unsigned k = 0; k < 2; k++)
    if (s[k].pid > 0) {
      int status = 0;
      kill(s[k].pid, SIGTERM);
      waitpid(s[k].pid, &status, 0);
      alike = alike && WIFEXITED(status) && !WEXITSTATUS(status);
    }
  if (alike)
    printf("same: %u requests, every answer the same bytes\n", asked);
  return !alike;
}
int main(int argc, char **argv) {
  if (argc < 2)
    return 2;
  signal(SIGPIPE, SIG_IGN);
  if (!strcmp(argv[1], "bench")) {
    const char *host = argc > 3 ? argv[3] : "127.0.0.1";
    unsigned conns = argc > 4 ? (unsigned)atoi(argv[4]) : 63;
    unsigned active = argc > 5 ? (unsigned)atoi(argv[5]) : conns;
    double secs = argc > 6 ? atof(argv[6]) : 1.5;
    const char *req =
        "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
    return bench_http_mode(argv[2], argv[2], host, conns, active, secs, req);
  }
  if (!strcmp(argv[1], "users")) {
    return bench_users_json(argv[2], argv[2],
                            argc > 3 ? (unsigned)atoi(argv[3]) : 10,
                            argc > 4 ? atof(argv[4]) : 2.0);
  }
#ifdef __APPLE__
  if (!strcmp(argv[1], "https")) {
    if (argc < 6)
      return 2;
    return bench_https(argv[2], argv[2], argv[3], argv[4], argv[5],
                       argc > 6 ? atof(argv[6]) : 2.0);
  }
#endif
  if (!strcmp(argv[1], "legacy")) {
    unsigned conns = argc > 3 ? (unsigned)atoi(argv[3]) : 63;
    unsigned active = argc > 4 ? (unsigned)atoi(argv[4]) : conns;
    double secs = argc > 5 ? atof(argv[5]) : 1.5;
    return bench_legacy_server(argv[2], argv[2], conns, active, secs);
  }
  if (!strcmp(argv[1], "same"))
    return argc > 3 ? compare_servers(argv[2], argv[3]) : 2;
  if (!strcmp(argv[1], "verify")) {
    char *bin = argv[2];
    char *sargv[] = {bin, "0", "::", "256", NULL};
    unsigned port = 0;
    pid_t pid = spawn_server(sargv, &port);
    if (pid <= 0 || !port)
      return 1;
    char buf[4096];
    /* IPv6 ::1 GET /health */
    int fd = connect_host("::1", port);
    if (fd < 0) {
      fprintf(stderr, "verify: ipv6 connect failed (%s)\n", strerror(errno));
      kill(pid, SIGKILL);
      return 1;
    }
    const char *r1 = "GET /health HTTP/1.1\r\nHost: [::1]\r\n\r\n";
    write(fd, r1, strlen(r1));
    int n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "200 OK") || !strstr(buf, "{\"status\":\"ok\"}") ||
        !strstr(buf, "X-Request-Id:")) {
      fprintf(stderr, "verify: health failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Persistent keep-alive: GET /users empty */
    const char *r2 = "GET /users HTTP/1.1\r\nHost: localhost\r\n\r\n";
    write(fd, r2, strlen(r2));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "{\"users\":[]}")) {
      fprintf(stderr, "verify: get users failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Incremental 1-byte delivery POST /users */
    char body3[64];
    snprintf(body3, sizeof body3,
             "{\"name\":\"Ada\",\"email\":\"ada%cerydan.dev\"}", '@');
    char r3[256];
    snprintf(r3, sizeof r3,
             "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
             "application/json\r\nContent-Length: %zu\r\n\r\n%s",
             strlen(body3), body3);
    for (size_t i = 0; i < strlen(r3); i++)
      write(fd, r3 + i, 1);
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "201 Created") || !strstr(buf, "\"id\":1")) {
      fprintf(stderr, "verify: post user failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Duplicate email -> 409 */
    write(fd, r3, strlen(r3));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "409 Conflict")) {
      fprintf(stderr, "verify: dup email failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* The longest email there may be is kept whole, next to another user. */
    char long_body[160], long_post[400];
    snprintf(long_body, sizeof long_body, "{\"name\":\"n\",\"email\":\"%092d@x.d\"}", 0);
    snprintf(long_post, sizeof long_post,
             "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
             "application/json\r\nContent-Length: %zu\r\n\r\n%s",
             strlen(long_body), long_body);
    write(fd, long_post, strlen(long_post));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "201 Created") || !strstr(buf, "0@x.d\"}")) {
      fprintf(stderr, "verify: long email failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* GET /users/1 */
    const char *r4 = "GET /users/1 HTTP/1.1\r\nHost: localhost\r\n\r\n";
    write(fd, r4, strlen(r4));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "200 OK") || !strstr(buf, "\"name\":\"Ada\"")) {
      fprintf(stderr, "verify: get user 1 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Missing user -> 404 */
    const char *r5 = "GET /users/99 HTTP/1.1\r\nHost: localhost\r\n\r\n";
    write(fd, r5, strlen(r5));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "404 Not Found")) {
      fprintf(stderr, "verify: 404 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Invalid JSON -> 400 */
    const char *r6 =
        "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
        "application/json\r\nContent-Length: 5\r\n\r\n{bad}";
    write(fd, r6, strlen(r6));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "400 Bad Request")) {
      fprintf(stderr, "verify: 400 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Wrong content-type -> 415 */
    const char *r7 =
        "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
        "text/plain\r\nContent-Length: 2\r\n\r\n{}";
    write(fd, r7, strlen(r7));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "415 Unsupported Media Type")) {
      fprintf(stderr, "verify: 415 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Method not allowed -> 405 */
    const char *r8 = "DELETE /health HTTP/1.1\r\nHost: localhost\r\n\r\n";
    write(fd, r8, strlen(r8));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "405 Method Not Allowed")) {
      fprintf(stderr, "verify: 405 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    /* Validation error -> 422 */
    const char *body9 = "{\"name\":\"Bob\",\"email\":\"badmail\"}";
    char r9[256];
    snprintf(r9, sizeof r9,
             "POST /users HTTP/1.1\r\nHost: localhost\r\nContent-Type: "
             "application/json\r\nContent-Length: %zu\r\n\r\n%s",
             strlen(body9), body9);
    write(fd, r9, strlen(r9));
    n = read_resp(fd, buf, sizeof buf);
    if (n <= 0 || !strstr(buf, "422 Unprocessable Content")) {
      fprintf(stderr, "verify: 422 failed: %.200s\n", n > 0 ? buf : "(eof)");
      kill(pid, SIGKILL);
      return 1;
    }
    close(fd);
    /* IPv4 dual-stack + >64 concurrent sockets (200 simultaneous!) */
    int many[200];
    for (int i = 0; i < 200; i++) {
      many[i] = connect_host("127.0.0.1", port);
      if (many[i] < 0) {
        fprintf(stderr, "conn %d failed\n", i);
        return 1;
      }
      write(many[i], r1, strlen(r1));
    }
    for (int i = 0; i < 200; i++) {
      n = read_resp(many[i], buf, sizeof buf);
      if (n <= 0 || !strstr(buf, "200 OK")) {
        fprintf(stderr, "resp %d failed\n", i);
        return 1;
      }
      close(many[i]);
    }
    /* Graceful shutdown via SIGTERM */
    kill(pid, SIGTERM);
    int st = 0;
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
      fprintf(stderr, "unclean shutdown: %d\n", st);
      return 1;
    }
    puts("verify: IPv6, IPv4 dual-stack, keep-alive, 1-byte incremental, JSON, "
         "400/404/405/409/415/422, 200 concurrent sockets, graceful SIGTERM OK");
    return 0;
  }
  return 2;
}
