/* Focused test for bounded HTTP request and response streaming:
     stream_web_test ERYDAN STORAGE_ERY
   Tests Content-Length upload > 8 KiB, chunked upload with partial writes,
   413 size limit rejection, sized streaming download, chunked download,
   keep-alive reuse after streaming, and abrupt mid-stream disconnect. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { ROOM = 32768 };
static pid_t server;
static char directory[] = P_tmpdir "/ery-stream-XXXXXX";
static char app_path[512];
static unsigned short port;

#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "stream_web failed line %d: %s\n", __LINE__, #x);        \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

static void stop_server(void) {
  if (server <= 0)
    return;
  kill(server, SIGTERM);
  for (int k = 0; k < 60; k++) {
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
  rmdir(directory);
}

static uint64_t fnv1a(const unsigned char *p, size_t n) {
  uint64_t h = 2166136261ull;
  for (size_t i = 0; i < n; i++)
    h = ((h ^ p[i]) * 16777619ull) & 0xffffffffull;
  return h;
}

static int dial(void) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port)};
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0 && connect(s, (struct sockaddr *)&to, sizeof to) == 0);
  return s;
}

static void send_all(int s, const void *buf, size_t n) {
  const unsigned char *p = (const unsigned char *)buf;
  size_t sent = 0;
  while (sent < n) {
    ssize_t k = send(s, p + sent, n - sent, 0);
    REQUIRE(k > 0);
    sent += (size_t)k;
  }
}

static size_t recv_until_close(int s, char *buf, size_t cap, int timeout_ms) {
  size_t n = 0;
  buf[0] = 0;
  while (n < cap - 1) {
    struct pollfd f = {.fd = s, .events = POLLIN};
    int r = poll(&f, 1, timeout_ms);
    if (r <= 0)
      break;
    ssize_t k = recv(s, buf + n, cap - 1 - n, 0);
    if (k <= 0)
      break;
    n += (size_t)k;
    buf[n] = 0;
  }
  return n;
}

static size_t recv_some(int s, char *buf, size_t cap, const char *stop) {
  size_t n = 0;
  buf[0] = 0;
  while (n < cap - 1 && (!stop || !strstr(buf, stop))) {
    struct pollfd f = {.fd = s, .events = POLLIN};
    REQUIRE(poll(&f, 1, 10000) == 1);
    ssize_t k = recv(s, buf + n, cap - 1 - n, 0);
    REQUIRE(k > 0);
    n += (size_t)k;
    buf[n] = 0;
  }
  return n;
}

static void start_server(const char *erydan, const char *src, int release) {
  struct sockaddr_in a = {.sin_family = AF_INET};
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof a;
  int probe = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(probe >= 0 && !bind(probe, (struct sockaddr *)&a, sizeof a) &&
          !getsockname(probe, (struct sockaddr *)&a, &len));
  close(probe);
  port = ntohs(a.sin_port);

  FILE *in = fopen(src, "rb");
  REQUIRE(in);
  char buf[8192];
  size_t n = fread(buf, 1, sizeof buf - 1, in);
  fclose(in);
  buf[n] = 0;
  char *pp = strstr(buf, "app.listen(8080)");
  REQUIRE(pp);
  snprintf(app_path, sizeof app_path, "%s/storage.ery", directory);
  FILE *out = fopen(app_path, "wb");
  REQUIRE(out);
  fwrite(buf, 1, (size_t)(pp - buf), out);
  fprintf(out, "app.listen(%u)", port);
  fputs(pp + 16, out);
  REQUIRE(!fclose(out));

  int outp[2];
  REQUIRE(!pipe(outp));
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    dup2(outp[1], 1);
    close(outp[0]);
    close(outp[1]);
    if (release)
      execl(erydan, erydan, "run", app_path, "--allow-net", "--release",
            "--backend", "native", (char *)NULL);
    else
      execl(erydan, erydan, "run", app_path, "--allow-net", (char *)NULL);
    _exit(127);
  }
  close(outp[1]);
  server = child;
  char line[512];
  n = 0;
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
  close(outp[0]);
  REQUIRE(strstr(line, "listening"));
}

static void run_suite(const char *erydan, const char *src, int release) {
  start_server(erydan, src, release);

  /* 1. Content-Length upload > 8 KiB */
  enum { BIG = 20000 };
  unsigned char payload[BIG];
  for (size_t i = 0; i < BIG; i++)
    payload[i] = (unsigned char)('a' + (i % 26));
  uint64_t want_fnv = fnv1a(payload, BIG);
  char hdr[256], resp[ROOM], expect_str[256];
  int s = dial();
  int hn = snprintf(hdr, sizeof hdr,
                    "PUT /objects/blob HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                    "Content-Length: %d\r\nConnection: close\r\n\r\n",
                    BIG);
  send_all(s, hdr, (size_t)hn);
  send_all(s, payload, 1234);
  nanosleep(&(struct timespec){.tv_nsec = 20000000}, NULL);
  send_all(s, payload + 1234, BIG - 1234);
  recv_until_close(s, resp, sizeof resp, 10000);
  close(s);
  snprintf(expect_str, sizeof expect_str, "\"fnv\":%llu",
           (unsigned long long)want_fnv);
  REQUIRE(strstr(resp, "HTTP/1.1 201") && strstr(resp, "\"bytes\":20000") &&
          strstr(resp, expect_str) && strstr(resp, "\"chunked\":false"));

  /* 2. Chunked upload split across partial TCP writes */
  enum { PART = 12345 };
  uint64_t chunk_fnv = fnv1a(payload, PART);
  s = dial();
  static const char ch_hdr[] =
      "PUT /objects/c1 HTTP/1.1\r\nHost: 127.0.0.1\r\n"
      "Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
  send_all(s, ch_hdr, sizeof ch_hdr - 1);
  send_all(s, "d\r\n", 3);
  send_all(s, payload, 13);
  send_all(s, "\r\n", 2);
  nanosleep(&(struct timespec){.tv_nsec = 15000000}, NULL);
  char szline[32];
  int sn = snprintf(szline, sizeof szline, "%x\r\n", PART - 13);
  send_all(s, szline, (size_t)sn);
  send_all(s, payload + 13, 4000);
  nanosleep(&(struct timespec){.tv_nsec = 15000000}, NULL);
  send_all(s, payload + 4013, PART - 4013);
  send_all(s, "\r\n0\r\n\r\n", 7);
  recv_until_close(s, resp, sizeof resp, 10000);
  close(s);
  snprintf(expect_str, sizeof expect_str, "\"fnv\":%llu",
           (unsigned long long)chunk_fnv);
  REQUIRE(strstr(resp, "HTTP/1.1 201") && strstr(resp, "\"bytes\":12345") &&
          strstr(resp, expect_str) && strstr(resp, "\"chunked\":true"));

  /* 3. Over-limit upload rejected with 413 */
  s = dial();
  static const char big_hdr[] =
      "PUT /objects/huge HTTP/1.1\r\nHost: 127.0.0.1\r\n"
      "Content-Length: 100000\r\nConnection: close\r\n\r\n";
  send_all(s, big_hdr, sizeof big_hdr - 1);
  send_all(s, payload, 1024);
  recv_until_close(s, resp, sizeof resp, 10000);
  close(s);
  REQUIRE(strstr(resp, "HTTP/1.1 413"));

  /* 4. Sized streaming download + keep-alive reuse */
  s = dial();
  static const char dl_req[] =
      "GET /objects/blob HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive\r\n\r\n";
  send_all(s, dl_req, sizeof dl_req - 1);
  size_t got = 0;
  char *body = NULL;
  resp[0] = 0;
  while (got < sizeof resp - 1) {
    struct pollfd f = {.fd = s, .events = POLLIN};
    REQUIRE(poll(&f, 1, 10000) == 1);
    ssize_t k = recv(s, resp + got, sizeof resp - 1 - got, 0);
    REQUIRE(k > 0);
    got += (size_t)k;
    resp[got] = 0;
    body = strstr(resp, "\r\n\r\n");
    if (body && got - (size_t)((body + 4) - resp) >= 16384)
      break;
  }
  REQUIRE(body && strstr(resp, "HTTP/1.1 200") &&
          strstr(resp, "Content-Length: 16384"));
  body += 4;
  for (size_t i = 0; i < 16384; i++)
    REQUIRE(body[i] == (char)('A' + ((i % 4096) % 26)));

  /* Keep-alive GET /health on the exact same connection */
  static const char h_req[] =
      "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
  send_all(s, h_req, sizeof h_req - 1);
  recv_some(s, resp, sizeof resp, "{\"status\":\"ok\"}");
  close(s);
  REQUIRE(strstr(resp, "HTTP/1.1 200"));

  /* 5. Chunked streaming download */
  s = dial();
  static const char cd_req[] =
      "GET /chunked HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
  send_all(s, cd_req, sizeof cd_req - 1);
  recv_until_close(s, resp, sizeof resp, 10000);
  close(s);
  REQUIRE(strstr(resp, "HTTP/1.1 200") &&
          strstr(resp, "Transfer-Encoding: chunked") &&
          strstr(resp, "part-1\n") && strstr(resp, "part-2\n") &&
          strstr(resp, "part-3\n") && strstr(resp, "\r\n0\r\n\r\n"));

  /* 6. Mid-stream disconnect leaves server healthy */
  s = dial();
  static const char drop_hdr[] =
      "PUT /objects/drop HTTP/1.1\r\nHost: 127.0.0.1\r\n"
      "Content-Length: 32768\r\nConnection: close\r\n\r\n";
  send_all(s, drop_hdr, sizeof drop_hdr - 1);
  send_all(s, payload, 500);
  close(s);
  nanosleep(&(struct timespec){.tv_nsec = 30000000}, NULL);
  s = dial();
  send_all(s, h_req, sizeof h_req - 1);
  recv_until_close(s, resp, sizeof resp, 5000);
  close(s);
  REQUIRE(strstr(resp, "HTTP/1.1 200") && strstr(resp, "{\"status\":\"ok\"}"));

  stop_server();
}

int main(int argc, char **argv) {
  REQUIRE(argc == 3);
  signal(SIGPIPE, SIG_IGN);
  REQUIRE(mkdtemp(directory));
  atexit(cleanup);
  run_suite(argv[1], argv[2], 0);
  run_suite(argv[1], argv[2], 1);
  return 0;
}
