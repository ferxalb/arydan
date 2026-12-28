/* A server of the 2026 edition behind `listen_tls`, as clients with TLS see it:
   one that trusts its certificate, those that must not, one that speaks no TLS,
   and a request that is under way when the server is told to end. The
   certificates are made for one run and are of no use after it.

     serve_tls_test ERYDAN OPENSSL CURL

   All of it is done with the server as `ery run` makes it, which is machine code
   where there is some, and once more by way of C. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum { ROOM = 8192, REFUSED = 60 /* curl: the certificate is not trusted */ };
static pid_t server, client;
static char directory[] = P_tmpdir "/ery-tls-XXXXXX";
static const char *openssl, *curl;
static char address[64], place[32];
static unsigned short port;
static const char *const files[] = {
    "app.ery", "ca.cnf",   "leaf.cnf", "ca.key",   "ca.pem",  "ca.srl",
    "leaf.key", "leaf.csr", "leaf.pem", "leaf.p12", "other.key", "other.pem",
    "other.cnf"};
static void end(pid_t child) {
  if (child <= 0)
    return;
  kill(child, SIGTERM);
  for (int k = 0; k < 80; k++) {
    if (waitpid(child, NULL, WNOHANG))
      return;
    nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
  }
  kill(child, SIGKILL);
  waitpid(child, NULL, 0);
}
static void clean(void) {
  end(client);
  end(server);
  for (size_t k = 0; k < sizeof files / sizeof *files; k++)
    unlink(files[k]);
  rmdir(directory);
}
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* Starts a program whose output comes to `*out`, and with `in` its input goes
   there. */
static pid_t begin(const char *const *words, int *in, int *out) {
  int to[2] = {-1, -1}, from[2];
  REQUIRE(!pipe(from) && (!in || !pipe(to)));
  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    const int none = open("/dev/null", O_RDWR);
    dup2(in ? to[0] : none, 0);
    dup2(from[1], 1);
    if (words[0] == openssl)
      dup2(none, 2);
    for (int k = 3; k < 32; k++)
      close(k);
    execv(words[0], (char *const *)words);
    _exit(127);
  }
  close(from[1]);
  *out = from[0];
  if (in) {
    close(to[0]);
    *in = to[1];
  }
  return child;
}
/* What comes until the end, or until it has `last`. */
static void take(int from, char *t, const char *last, int ms) {
  size_t n = 0;
  t[0] = 0;
  while (n < ROOM - 1 && !(last && strstr(t, last))) {
    struct pollfd f = {.fd = from, .events = POLLIN};
    REQUIRE(poll(&f, 1, ms) == 1);
    const ssize_t k = read(from, t + n, ROOM - 1 - n);
    if (k <= 0)
      break;
    n += (size_t)k;
    t[n] = 0;
  }
}
static int run(const char *const *words, char *t) {
  int out, status;
  const pid_t child = begin(words, NULL, &out);
  client = child;
  take(out, t, NULL, 20000);
  close(out);
  REQUIRE(waitpid(child, &status, 0) == child);
  client = 0;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#define RUN(t, ...) run((const char *const[]){__VA_ARGS__, NULL}, t)
#define CURL(t, ...)                                                           \
  RUN(t, curl, "-q", "--silent", "--show-error", "--noproxy", "*",             \
      "--max-time", "10", __VA_ARGS__)
static void put(const char *name, const char *text) {
  FILE *f = fopen(name, "wb");
  REQUIRE(f && fputs(text, f) >= 0);
  REQUIRE(!fclose(f));
}
static void certificates(void) {
  static char t[ROOM];
#define AUTHORITY(name)                                                        \
  "[req]\ndistinguished_name=n\nprompt=no\nx509_extensions=e\n[n]\nCN=" name   \
  "\n[e]\nbasicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign\n"
  put("ca.cnf", AUTHORITY("Erydan test"));
  put("other.cnf", AUTHORITY("Somebody else"));
  put("leaf.cnf", "[req]\ndistinguished_name=n\nprompt=no\n[n]\nCN=localhost\n"
                  "[e]\nsubjectAltName=IP:127.0.0.1\n"
                  "extendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n");
  static const char *const names[][3] = {
      {"ca.key", "ca.pem", "ca.cnf"},
      {"other.key", "other.pem", "other.cnf"}};
  for (unsigned k = 0; k < 2; k++)
    REQUIRE(!RUN(t, openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                 "-days", "2", "-config", names[k][2], "-keyout", names[k][0],
                 "-out", names[k][1]));
  REQUIRE(!RUN(t, openssl, "req", "-newkey", "rsa:2048", "-nodes", "-config",
               "leaf.cnf", "-keyout", "leaf.key", "-out", "leaf.csr"));
  REQUIRE(!RUN(t, openssl, "x509", "-req", "-in", "leaf.csr", "-CA", "ca.pem",
               "-CAkey", "ca.key", "-CAcreateserial", "-days", "2", "-sha256",
               "-extfile", "leaf.cnf", "-extensions", "e", "-out", "leaf.pem"));
  REQUIRE(!RUN(t, openssl, "pkcs12", "-export", "-in", "leaf.pem", "-inkey",
               "leaf.key", "-certfile", "ca.pem", "-passout", "pass:once",
               "-out", "leaf.p12"));
}
static void start(const char *erydan, const char *way, unsigned workers) {
  static char t[ROOM];
  struct sockaddr_in any = {.sin_family = AF_INET};
  any.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t n = sizeof any;
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0 && !bind(s, (struct sockaddr *)&any, sizeof any) &&
          !getsockname(s, (struct sockaddr *)&any, &n));
  close(s);
  port = ntohs(any.sin_port);
  snprintf(place, sizeof place, "127.0.0.1:%u", port);
  snprintf(address, sizeof address, "%s://%s/hello/Ada", "https", place);
  snprintf(t, sizeof t,
           "use web\nuse fs\n\n"
           "def hello(req)\n    web.json(hello: req.param(\"name\"))\nend\n\n"
           "def main()\n    room = own(Byte, 16384)\n"
           "    got = fs.read_file(\"leaf.p12\", room)\n"
           "    app = web.server()\n    app.workers(%u)\n"
           "    app.get(\"/hello/:name\", hello)\n"
           "    app.listen_tls(%u, room[..got.count], \"once\")\nend\n",
           workers, port);
  put("app.ery", t);
  int out;
  server = begin((const char *const[]){erydan, "run", "app.ery", "--allow-net",
                                       "--allow-files", way, NULL},
                 NULL, &out);
  take(out, t, "\n", 40000);
  REQUIRE(strstr(t, "listening"));
}
static int plain(void) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port)};
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0);
  if (!connect(s, (struct sockaddr *)&to, sizeof to))
    return s;
  close(s);
  return -1;
}
static void serves(const char *erydan, const char *kind, unsigned workers) {
  static char t[ROOM];
  start(erydan, kind, workers);
  /* Trusted, by its own authority and for the address in it. */
  REQUIRE(!CURL(t, "--cacert", "ca.pem", address));
  REQUIRE(!strcmp(t, "{\"hello\":\"Ada\"}"));
  /* Not by the system, not by another authority, not for another name. */
  char other[80], way[80];
  REQUIRE(CURL(t, address) == REFUSED && !*t);
  REQUIRE(CURL(t, "--cacert", "other.pem", address) == REFUSED && !*t);
  snprintf(other, sizeof other, "%s://other.test:%u/hello/Ada", "https", port);
  snprintf(way, sizeof way, "other.test:%u:127.0.0.1", port);
  REQUIRE(CURL(t, "--cacert", "ca.pem", "--resolve", way, other) == REFUSED &&
          !*t);
  /* A request without TLS gets no answer to it. */
  static const char bare[] = "GET /hello/Ada HTTP/1.1\r\nHost: a\r\n\r\n";
  const int s = plain();
  REQUIRE(s >= 0 && send(s, bare, sizeof bare - 1, 0) == sizeof bare - 1);
  shutdown(s, SHUT_WR);
  take(s, t, NULL, 12000);
  close(s);
  REQUIRE(!strstr(t, "HTTP/1.1 200") && !strstr(t, "Ada"));
  /* Interrupted TLS handshake (truncated ClientHello) leaves server healthy. */
  static const unsigned char half_hello[] = {0x16, 0x03, 0x01, 0x00, 0x40};
  const int hs = plain();
  REQUIRE(hs >= 0 && send(hs, half_hello, sizeof half_hello, 0) ==
                         (ssize_t)sizeof half_hello);
  close(hs);
  /* None of them did harm. */
  REQUIRE(!CURL(t, "--cacert", "ca.pem", address));
  REQUIRE(!strcmp(t, "{\"hello\":\"Ada\"}"));
  /* Interrupted mid-request TLS connection leaves server healthy. */
  int min, mout;
  client = begin((const char *const[]){openssl, "s_client", "-quiet",
                                       "-verify_return_error", "-CAfile",
                                       "ca.pem", "-connect", place, NULL},
                 &min, &mout);
  static const char half_req[] = "GET /hello/Ada HTTP/1.1\r\nHost: a\r\n";
  REQUIRE(write(min, half_req, sizeof half_req - 1) ==
          (ssize_t)(sizeof half_req - 1));
  close(min);
  close(mout);
  end(client);
  client = 0;
  REQUIRE(!CURL(t, "--cacert", "ca.pem", address));
  REQUIRE(!strcmp(t, "{\"hello\":\"Ada\"}"));
  /* A request that has begun is answered after the signal, and then the server
     ends in order and listens no more. */
  int in, out, status;
  client = begin((const char *const[]){openssl, "s_client", "-quiet",
                                       "-verify_return_error", "-CAfile",
                                       "ca.pem", "-connect", place, NULL},
                 &in, &out);
  static const char first[] = "GET /hello/Ada HTTP/1.1\r\nHost: a\r\n";
  REQUIRE(write(in, first, sizeof first - 1) == sizeof first - 1);
  nanosleep(&(struct timespec){.tv_sec = 1}, NULL);
  REQUIRE(!kill(server, SIGTERM));
  nanosleep(&(struct timespec){.tv_nsec = 300000000}, NULL);
  REQUIRE(!waitpid(server, &status, WNOHANG));
  REQUIRE(write(in, "\r\n", 2) == 2);
  take(out, t, "{\"hello\":\"Ada\"}", 8000);
  REQUIRE(!strncmp(t, "HTTP/1.1 200", 12) && strstr(t, "{\"hello\":\"Ada\"}"));
  close(in);
  close(out);
  end(client);
  client = 0;
  for (int k = 0; k < 100 && !waitpid(server, &status, WNOHANG); k++) {
    REQUIRE(k < 99);
    nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
  }
  server = 0;
  REQUIRE(WIFEXITED(status) && !WEXITSTATUS(status) && plain() < 0);
}
int main(int argc, char **argv) {
  REQUIRE(argc == 4);
  openssl = argv[2];
  curl = argv[3];
  signal(SIGPIPE, SIG_IGN);
  REQUIRE(mkdtemp(directory) && !chdir(directory));
  atexit(clean);
  certificates();
  serves(argv[1], NULL, 1);
  serves(argv[1], "--release", 1);
  serves(argv[1], "--release", 2);
  return 0;
}
