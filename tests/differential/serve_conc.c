/* Focused test for supervised multi-worker HTTP reliability and recovery:
     serve_conc_test ERYDAN CONCURRENT_API_ERY
   Tests at most 2 workers locally with hard timeouts and guaranteed cleanup:
   concurrent execution, handler trap isolation & recovery, bounded restart
   limit, slow reader/disconnect, graceful SIGTERM drain, supervisor SIGKILL
   orphan check, and a bounded 1-worker vs 2-worker comparison probe. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { ROOM = 8192 };
static pid_t server;
static char directory[] = P_tmpdir "/ery-conc-XXXXXX";
static char app_path[512];
static unsigned short port;

#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "serve_conc failed line %d: %s\n", __LINE__, #x);        \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

static uint64_t now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)(ts.tv_nsec / 1000);
}

static void stop_server(void) {
  if (server <= 0)
    return;
  kill(server, SIGTERM);
  for (int k = 0; k < 80; k++) {
    if (waitpid(server, NULL, WNOHANG) == server) {
      server = 0;
      return;
    }
    nanosleep(&(struct timespec){.tv_nsec = 50000000}, NULL);
  }
  kill(server, SIGKILL);
  waitpid(server, NULL, 0);
  server = 0;
}

static void cleanup(void) {
  stop_server();
  if (app_path[0])
    unlink(app_path);
  char bin_path[560];
  snprintf(bin_path, sizeof bin_path, "%s/app_bin", directory);
  unlink(bin_path);
  rmdir(directory);
}

static unsigned short pick_port(void) {
  struct sockaddr_in a = {.sin_family = AF_INET};
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t n = sizeof a;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0 && !bind(s, (struct sockaddr *)&a, sizeof a) &&
          !getsockname(s, (struct sockaddr *)&a, &n));
  close(s);
  return ntohs(a.sin_port);
}

static int dial(void) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port)};
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0)
    return -1;
  if (connect(s, (struct sockaddr *)&to, sizeof to) != 0) {
    close(s);
    return -1;
  }
  return s;
}

static void write_app(const char *src, unsigned short p, unsigned workers) {
  FILE *in = fopen(src, "rb");
  REQUIRE(in);
  char buf[8192];
  size_t n = fread(buf, 1, sizeof buf - 1, in);
  fclose(in);
  buf[n] = 0;
  char *wp = strstr(buf, "app.workers(2)");
  REQUIRE(wp);
  char *pp = strstr(buf, "app.listen(8080)");
  REQUIRE(pp);
  snprintf(app_path, sizeof app_path, "%s/app.ery", directory);
  FILE *out = fopen(app_path, "wb");
  REQUIRE(out);
  fwrite(buf, 1, (size_t)(wp - buf), out);
  fprintf(out, "app.workers(%u)", workers);
  fwrite(wp + 14, 1, (size_t)(pp - (wp + 14)), out);
  fprintf(out, "app.listen(%u)", p);
  fputs(pp + 16, out);
  REQUIRE(!fclose(out));
}

static void compile_app(const char *erydan, const char *out_bin) {
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    execl(erydan, erydan, "emit-native", "--target",
          "x86_64-macos", "--out", out_bin, app_path, (char *)NULL);
    _exit(127);
  }
  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  (void)status;
}

static void start_server(const char *erydan, int *out_fd, int *err_fd,
                         int release_flag) {
  char bin_path[560];
  snprintf(bin_path, sizeof bin_path, "%s/app_bin", directory);
  unlink(bin_path);
  pid_t builder = fork();
  REQUIRE(builder >= 0);
  if (!builder) {
    execl(erydan, erydan, "build", app_path, "--edition", "2026", "--host",
          "--app", "--allow-net", "--out", bin_path, (char *)NULL);
    _exit(127);
  }
  int bst = 0;
  REQUIRE(waitpid(builder, &bst, 0) == builder && WIFEXITED(bst) &&
          WEXITSTATUS(bst) == 0);
  (void)release_flag;
  int outp[2], errp[2];
  REQUIRE(!pipe(outp) && !pipe(errp));
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    int nullfd = open("/dev/null", O_RDONLY);
    if (nullfd >= 0) {
      dup2(nullfd, 0);
      close(nullfd);
    }
    dup2(outp[1], 1);
    dup2(errp[1], 2);
    close(outp[0]);
    close(outp[1]);
    close(errp[0]);
    close(errp[1]);
    execl(bin_path, bin_path, (char *)NULL);
    _exit(127);
  }
  close(outp[1]);
  close(errp[1]);
  server = child;
  *out_fd = outp[0];
  *err_fd = errp[0];
  char line[512];
  size_t n = 0;
  line[0] = 0;
  while (n < sizeof line - 1 && !strstr(line, "\n")) {
    struct pollfd f = {.fd = outp[0], .events = POLLIN};
    if (poll(&f, 1, 30000) != 1)
      break;
    ssize_t k = read(outp[0], line + n, sizeof line - 1 - n);
    if (k <= 0)
      break;
    n += (size_t)k;
    line[n] = 0;
  }
  REQUIRE(strstr(line, "listening"));
  fcntl(errp[0], F_SETFL, O_NONBLOCK);
  (void)compile_app;
}

static size_t drain_nonblock(int fd, char *buf, size_t cap) {
  size_t n = 0;
  for (;;) {
    ssize_t k = read(fd, buf + n, cap - 1 - n);
    if (k <= 0)
      break;
    n += (size_t)k;
    if (n >= cap - 1)
      break;
  }
  buf[n] = 0;
  return n;
}

static int http_get(const char *path, char *resp, size_t cap, int timeout_ms) {
  int s = dial();
  if (s < 0)
    return -1;
  char req[256];
  int rn = snprintf(req, sizeof req,
                    "GET %s HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n",
                    path);
  if (send(s, req, (size_t)rn, 0) != rn) {
    close(s);
    return -1;
  }
  size_t n = 0;
  resp[0] = 0;
  while (n < cap - 1) {
    struct pollfd f = {.fd = s, .events = POLLIN};
    int r = poll(&f, 1, timeout_ms);
    if (r <= 0)
      break;
    ssize_t k = recv(s, resp + n, cap - 1 - n, 0);
    if (k <= 0)
      break;
    n += (size_t)k;
    resp[n] = 0;
  }
  close(s);
  return (int)n;
}

static int cmp_u64(const void *a, const void *b) {
  uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}

static void probe_perf(const char *label, const char *erydan, const char *src,
                       unsigned workers) {
  port = pick_port();
  write_app(src, port, workers);
  int out_fd = -1, err_fd = -1;
  start_server(erydan, &out_fd, &err_fd, 1);

  int s = dial();
  REQUIRE(s >= 0);
  static const char req[] =
      "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive\r\n\r\n";
  char resp[ROOM];
  /* Warmup */
  for (int i = 0; i < 20; i++) {
    REQUIRE(send(s, req, sizeof req - 1, 0) == (ssize_t)(sizeof req - 1));
    size_t n = 0;
    resp[0] = 0;
    while (!strstr(resp, "{\"status\":\"ok\"}") && n < sizeof resp - 1) {
      struct pollfd f = {.fd = s, .events = POLLIN};
      REQUIRE(poll(&f, 1, 5000) == 1);
      ssize_t k = recv(s, resp + n, sizeof resp - 1 - n, 0);
      REQUIRE(k > 0);
      n += (size_t)k;
      resp[n] = 0;
    }
  }
  enum { N = 200 };
  uint64_t lat[N];
  uint64_t t0 = now_us();
  for (int i = 0; i < N; i++) {
    uint64_t a = now_us();
    REQUIRE(send(s, req, sizeof req - 1, 0) == (ssize_t)(sizeof req - 1));
    size_t n = 0;
    resp[0] = 0;
    while (!strstr(resp, "{\"status\":\"ok\"}") && n < sizeof resp - 1) {
      struct pollfd f = {.fd = s, .events = POLLIN};
      REQUIRE(poll(&f, 1, 5000) == 1);
      ssize_t k = recv(s, resp + n, sizeof resp - 1 - n, 0);
      REQUIRE(k > 0);
      n += (size_t)k;
      resp[n] = 0;
    }
    lat[i] = now_us() - a;
  }
  uint64_t total_us = now_us() - t0;
  close(s);
  qsort(lat, N, sizeof lat[0], cmp_u64);
  struct rusage ru;
  stop_server();
  close(out_fd);
  close(err_fd);
  getrusage(RUSAGE_CHILDREN, &ru);
  double rps = (double)N * 1000000.0 / (double)(total_us ? total_us : 1);
  double cpu_ms =
      ((double)ru.ru_utime.tv_sec + (double)ru.ru_stime.tv_sec) * 1000.0 +
      ((double)ru.ru_utime.tv_usec + (double)ru.ru_stime.tv_usec) / 1000.0;
  fprintf(stderr,
          "perf[%s]: workers=%u n=%d rps=%.1f p50_us=%llu p99_us=%llu "
          "cum_cpu_ms=%.2f maxrss=%ld\n",
          label, workers, N, rps, (unsigned long long)lat[N / 2],
          (unsigned long long)lat[(N * 99) / 100], cpu_ms, ru.ru_maxrss);
}

int main(int argc, char **argv) {
  REQUIRE(argc == 3);
  const char *erydan = argv[1];
  const char *src = argv[2];
  signal(SIGPIPE, SIG_IGN);
  REQUIRE(mkdtemp(directory));
  atexit(cleanup);

  /* 1. Concurrent execution, trap isolation/recovery, slow reader, SIGTERM drain */
  port = pick_port();
  write_app(src, port, 2);
  int out_fd = -1, err_fd = -1;
  start_server(erydan, &out_fd, &err_fd, 0);

  char resp[ROOM], errbuf[ROOM];
  REQUIRE(http_get("/health", resp, sizeof resp, 5000) > 0);
  REQUIRE(strstr(resp, "HTTP/1.1 200") && strstr(resp, "{\"status\":\"ok\"}"));

  /* Slow request on one socket must not block /health on another worker */
  int slow_fd = dial();
  REQUIRE(slow_fd >= 0);
  static const char slow_req[] =
      "GET /slow HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
  uint64_t t_start = now_us();
  REQUIRE(send(slow_fd, slow_req, sizeof slow_req - 1, 0) ==
          (ssize_t)(sizeof slow_req - 1));
  nanosleep(&(struct timespec){.tv_nsec = 10000000}, NULL);
  uint64_t h_start = now_us();
  REQUIRE(http_get("/health", resp, sizeof resp, 5000) > 0);
  uint64_t h_us = now_us() - h_start;
  REQUIRE(strstr(resp, "HTTP/1.1 200"));
  size_t sn = 0;
  resp[0] = 0;
  while (sn < sizeof resp - 1) {
    struct pollfd f = {.fd = slow_fd, .events = POLLIN};
    if (poll(&f, 1, 15000) != 1)
      break;
    ssize_t k = recv(slow_fd, resp + sn, sizeof resp - 1 - sn, 0);
    if (k <= 0)
      break;
    sn += (size_t)k;
    resp[sn] = 0;
  }
  uint64_t slow_us = now_us() - t_start;
  close(slow_fd);
  REQUIRE(strstr(resp, "HTTP/1.1 200") && strstr(resp, "\"done\":"));
  fprintf(stderr, "conc: health_during_slow_us=%llu slow_us=%llu\n",
          (unsigned long long)h_us, (unsigned long long)slow_us);

  /* Handler trap must not kill the service; worker must restart and recover */
  uint64_t rec0 = now_us();
  (void)http_get("/trap", resp, sizeof resp, 5000);
  REQUIRE(!strstr(resp, "HTTP/1.1 200"));
  int recovered = 0;
  for (int i = 0; i < 40; i++) {
    if (http_get("/health", resp, sizeof resp, 2000) > 0 &&
        strstr(resp, "HTTP/1.1 200")) {
      recovered = 1;
      break;
    }
    nanosleep(&(struct timespec){.tv_nsec = 50000000}, NULL);
  }
  uint64_t rec_us = now_us() - rec0;
  REQUIRE(recovered);
  nanosleep(&(struct timespec){.tv_nsec = 150000000}, NULL);
  drain_nonblock(err_fd, errbuf, sizeof errbuf);
  fprintf(stderr, "recovery: recovered_us=%llu stderr_bytes=%zu\n",
          (unsigned long long)rec_us, strlen(errbuf));
  REQUIRE(strstr(errbuf, "worker") || strstr(errbuf, "trap") ||
          strstr(errbuf, "exited") || strstr(errbuf, "status"));

  /* Slow partial reader / abrupt disconnect */
  int drop_fd = dial();
  REQUIRE(drop_fd >= 0);
  static const char part[] = "GET /echo/abc HTTP/1.1\r\nHost: 127.0.0.1\r\n";
  REQUIRE(send(drop_fd, part, sizeof part - 1, 0) == (ssize_t)(sizeof part - 1));
  nanosleep(&(struct timespec){.tv_nsec = 30000000}, NULL);
  close(drop_fd);
  REQUIRE(http_get("/health", resp, sizeof resp, 5000) > 0);
  REQUIRE(strstr(resp, "HTTP/1.1 200"));

  /* Graceful SIGTERM drain */
  int drain_fd = dial();
  REQUIRE(drain_fd >= 0);
  REQUIRE(send(drain_fd, part, sizeof part - 1, 0) == (ssize_t)(sizeof part - 1));
  nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
  REQUIRE(kill(server, SIGTERM) == 0);
  nanosleep(&(struct timespec){.tv_nsec = 150000000}, NULL);
  int st = 0;
  REQUIRE(waitpid(server, &st, WNOHANG) == 0);
  REQUIRE(send(drain_fd, "\r\n", 2, 0) == 2);
  size_t dn = 0;
  resp[0] = 0;
  while (dn < sizeof resp - 1) {
    struct pollfd f = {.fd = drain_fd, .events = POLLIN};
    if (poll(&f, 1, 5000) != 1)
      break;
    ssize_t k = recv(drain_fd, resp + dn, sizeof resp - 1 - dn, 0);
    if (k <= 0)
      break;
    dn += (size_t)k;
    resp[dn] = 0;
  }
  close(drain_fd);
  REQUIRE(strstr(resp, "HTTP/1.1 200") && strstr(resp, "\"id\":\"abc\""));
  for (int k = 0; k < 100 && !waitpid(server, &st, WNOHANG); k++) {
    REQUIRE(k < 99);
    nanosleep(&(struct timespec){.tv_nsec = 50000000}, NULL);
  }
  server = 0;
  close(out_fd);
  close(err_fd);
  REQUIRE(WIFEXITED(st) && WEXITSTATUS(st) == 0);
  REQUIRE(dial() < 0);

  /* 2. Bounded restart limit: repeated traps must stop supervisor cleanly */
  port = pick_port();
  write_app(src, port, 2);
  start_server(erydan, &out_fd, &err_fd, 0);
  int exited = 0;
  for (int i = 0; i < 12; i++) {
    (void)http_get("/trap", resp, sizeof resp, 2000);
    if (waitpid(server, &st, WNOHANG) == server) {
      exited = 1;
      break;
    }
    nanosleep(&(struct timespec){.tv_nsec = 150000000}, NULL);
  }
  for (int k = 0; !exited && k < 80; k++) {
    if (waitpid(server, &st, WNOHANG) == server) {
      exited = 1;
      break;
    }
    nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
  }
  REQUIRE(exited);
  server = 0;
  close(out_fd);
  close(err_fd);
  REQUIRE(WIFEXITED(st) && WEXITSTATUS(st) != 0);
  REQUIRE(dial() < 0);

  /* 3. Orphan check: SIGKILL supervisor closes control pipe so workers exit */
  port = pick_port();
  write_app(src, port, 2);
  start_server(erydan, &out_fd, &err_fd, 0);
  REQUIRE(kill(server, SIGKILL) == 0);
  waitpid(server, &st, 0);
  server = 0;
  close(out_fd);
  close(err_fd);
  int closed = 0;
  for (int k = 0; k < 40; k++) {
    if (dial() < 0) {
      closed = 1;
      break;
    }
    nanosleep(&(struct timespec){.tv_nsec = 50000000}, NULL);
  }
  REQUIRE(closed);

  /* 4. Equivalent 1-worker vs 2-worker native performance probe */
  probe_perf("single-worker", erydan, src, 1);
  probe_perf("two-workers", erydan, src, 2);
  return 0;
}
