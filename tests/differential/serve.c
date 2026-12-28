/* The web server of examples/edition/api.ery, as clients see it: responses,
   what is refused, requests in pieces and together, clients that go away or
   wait, more of them than have a place, and the end at a signal. The expected
   bytes are written here.

     serve_test ERYDAN API.ery */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum { ROOM = 32768, PLACES = 48 };
static pid_t server;
static char directory[] = "/tmp/ery-serve-XXXXXX", source[64];
static unsigned short port;
static void clean(void) {
  if (server > 0) {
    kill(server, SIGTERM);
    for (int k = 0; k < 40 && !waitpid(server, NULL, WNOHANG); k++)
      nanosleep(&(struct timespec){.tv_nsec = 100000000}, NULL);
    kill(server, SIGKILL);
  }
  if (*source)
    unlink(source);
  rmdir(directory);
}
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static int open_one(void) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port)};
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0);
  if (connect(s, (struct sockaddr *)&to, sizeof to)) {
    close(s);
    return -1;
  }
  return s;
}
static bool put(int s, const char *t, size_t n) {
  while (n) {
    const ssize_t k = send(s, t, n, 0);
    if (k <= 0)
      return false;
    t += k;
    n -= (size_t)k;
  }
  return true;
}
/* Everything until the server closes, at most `ms` after the last bytes. */
static size_t rest(int s, char *t, int ms) {
  size_t n = 0;
  while (n < ROOM - 1) {
    struct pollfd f = {.fd = s, .events = POLLIN};
    REQUIRE(poll(&f, 1, ms) == 1);
    const ssize_t k = recv(s, t + n, ROOM - 1 - n, 0);
    if (k <= 0)
      break;
    n += (size_t)k;
  }
  t[n] = 0;
  return n;
}
/* One request on a connection of its own. `body` may be NULL for any. */
static void asks(int line, const char *head, const char *sent, const char *code,
                 const char *body, const char *field) {
  static char t[ROOM], q[ROOM];
  const int n = snprintf(q, sizeof q,
                         "%s HTTP/1.1\r\nHost: a\r\nConnection: close\r\n"
                         "Content-Length: %zu\r\n\r\n%s",
                         head, strlen(sent), sent);
  REQUIRE(n > 0 && (size_t)n < sizeof q);
  const int s = open_one();
  REQUIRE(s >= 0 && put(s, q, (size_t)n));
  rest(s, t, 5000);
  close(s);
  const char *end = strstr(t, "\r\n\r\n");
  if (!end || strncmp(t, "HTTP/1.1 ", 9) || strncmp(t + 9, code, 3) ||
      (body && strcmp(end + 4, body)) || (field && !strstr(t, field))) {
    fprintf(stderr, "line %d: %s\n%s\n", line, head, t);
    exit(1);
  }
}
#define ASKS(head, sent, code, body, field)                                    \
  asks(__LINE__, head, sent, code, body, field)
static void routes(void) {
  ASKS("GET /", "", "200", "Hello, Erydan!", "text/plain; charset=utf-8\r\n");
  ASKS("GET /health", "", "200", "{\"status\":\"ok\"}",
       "application/json\r\n");
  ASKS("GET /", "", "200", NULL, "X-Served-By: ery\r\n");
  ASKS("GET /users/a%20b?z=1&q=x+y%21", "", "200",
       "{\"id\":\"a b\",\"q\":\"x y!\",\"who\":\"\",\"n\":3,\"deep\":\"<a b>\"}",
       NULL);
  /* Text of a client is a value in JSON, whatever it holds. */
  ASKS("GET /users/%22%5C%0A?q=%7B%22", "", "200",
       "{\"id\":\"\\\"\\\\\\n\",\"q\":\"{\\\"\",\"who\":\"\",\"n\":3,"
       "\"deep\":\"<\\\"\\\\\\n>\"}",
       NULL);
  ASKS("POST /users", "{\"name\":\"Ada\",\"age\":36}", "201",
       "{\"name\":\"Ada\",\"age\":36}", NULL);
  ASKS("POST /users", " { \"age\" : 255 , \"name\" : \"\\u00e9\" } ", "201",
       "{\"name\":\"\xc3\xa9\",\"age\":255}", NULL);
  static const char *const bad[] = {
      "",         "nope", "[]", "{}", "{\"name\":\"Ada\"}",
      "{\"name\":\"Ada\",\"age\":256}", "{\"name\":\"Ada\",\"age\":-1}",
      "{\"name\":\"Ada\",\"age\":\"36\"}", "{\"name\":\"Ada\",\"age\":36.5}",
      "{\"name\":\"Ada\",\"age\":36}x", "{\"name\":\"Ada\",\"age\":36,}",
      "{\"name\":\"\xff\",\"age\":36}"};
  for (size_t k = 0; k < sizeof bad / sizeof *bad; k++)
    ASKS("POST /users", bad[k], "422", NULL, "not a user");
  ASKS("GET /secret", "", "403", NULL, "forbidden");
  ASKS("GET /nothing", "", "404", NULL, NULL);
  ASKS("GET /users", "", "405", NULL, "Allow: ");
  ASKS("GET /users/", "", "404", NULL, NULL);
  ASKS("GET /users/a/b", "", "404", NULL, NULL);
  ASKS("HEAD /", "", "200", "", "Content-Length: 14\r\n");
}
/* What is not a request is answered once and the connection ends. */
static void refused(const char *sent, const char *code) {
  static char t[ROOM];
  const int s = open_one();
  REQUIRE(s >= 0 && put(s, sent, strlen(sent)));
  rest(s, t, 8000);
  close(s);
  if (strncmp(t, "HTTP/1.1 ", 9) || strncmp(t + 9, code, 3)) {
    fprintf(stderr, "not %s for\n%s\n%s\n", code, sent, t);
    exit(1);
  }
}
static void hostile(void) {
  refused("BAD\r\n\r\n", "400");
  refused("GET / HTTP/1.1\r\n\r\n", "400"); /* no host */
  refused("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", "400");
  refused("POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\n"
          "Content-Length: 2\r\n\r\nab",
          "400");
  refused("POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 4\r\n"
          "Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
          "400");
  refused("POST /users HTTP/1.1\r\nHost: a\r\nContent-Length: 999999\r\n\r\n",
          "413");
  static char big[12000];
  size_t n = (size_t)snprintf(big, sizeof big,
                              "GET / HTTP/1.1\r\nHost: a\r\nX-Long: ");
  memset(big + n, 'a', sizeof big - n - 1);
  const int s = open_one(); /* it may be closed before all of it is sent */
  REQUIRE(s >= 0);
  put(s, big, sizeof big - 1);
  char t[256] = "";
  const ssize_t k = recv(s, t, sizeof t - 1, 0);
  REQUIRE(k <= 0 || !strncmp(t, "HTTP/1.1 4", 10));
  close(s);
  ASKS("GET /", "", "200", "Hello, Erydan!", NULL);
}
static unsigned times(const char *t, const char *what) {
  unsigned n = 0;
  for (; (t = strstr(t, what)); t += strlen(what))
    n++;
  return n;
}
static void streams(void) {
  static char t[ROOM];
  /* A byte at a time. */
  static const char slow[] =
      "POST /users HTTP/1.1\r\nHost: a\r\nConnection: close\r\n"
      "Content-Length: 21\r\n\r\n{\"name\":\"B\",\"age\":12}";
  int s = open_one();
  REQUIRE(s >= 0);
  for (size_t k = 0; k < sizeof slow - 1; k++) {
    REQUIRE(put(s, slow + k, 1));
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
  }
  rest(s, t, 5000);
  close(s);
  REQUIRE(strstr(t, "{\"name\":\"B\",\"age\":12}"));
  /* Many at once, answered in their order. */
  static char many[ROOM];
  size_t n = 0;
  for (unsigned k = 0; k < 40; k++)
    n += (size_t)snprintf(many + n, sizeof many - n,
                          "GET /%s HTTP/1.1\r\nHost: a\r\n%s\r\n",
                          k % 2 ? "health" : "",
                          k == 39 ? "Connection: close\r\n" : "");
  s = open_one();
  REQUIRE(s >= 0 && put(s, many, n));
  rest(s, t, 5000);
  close(s);
  REQUIRE(times(t, "HTTP/1.1 200") == 40 && times(t, "Hello") == 20);
  REQUIRE(strstr(t, "Hello") < strstr(t, "status"));
  /* Clients that go away in the middle take no place with them. */
  for (unsigned k = 0; k < 3 * PLACES; k++) {
    s = open_one();
    REQUIRE(s >= 0 && put(s, slow, k % (sizeof slow - 1)));
    if (k % 2) {
      const struct linger now = {.l_onoff = 1, .l_linger = 0};
      REQUIRE(!setsockopt(s, SOL_SOCKET, SO_LINGER, &now, sizeof now));
    }
    close(s);
  }
  ASKS("GET /", "", "200", "Hello, Erydan!", NULL);
}
/* With every place taken by clients that say nothing, one more is served as
   soon as their time has passed. */
static void crowded(void) {
  int held[PLACES];
  for (unsigned k = 0; k < PLACES; k++) {
    held[k] = open_one();
    REQUIRE(held[k] >= 0 && put(held[k], "GET / HT", 8));
  }
  static char t[ROOM];
  static const char q[] =
      "GET / HTTP/1.1\r\nHost: a\r\nConnection: close\r\n\r\n";
  const int s = open_one();
  REQUIRE(s >= 0 && put(s, q, sizeof q - 1));
  rest(s, t, 12000);
  REQUIRE(strstr(t, "Hello"));
  close(s);
  for (unsigned k = 0; k < PLACES; k++) {
    rest(held[k], t, 12000);
    REQUIRE(!strstr(t, " 200 "));
    close(held[k]);
  }
}
static void start(const char *erydan, const char *api) {
  static char text[ROOM];
  struct sockaddr_in any = {.sin_family = AF_INET};
  any.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t n = sizeof any;
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0 && !bind(s, (struct sockaddr *)&any, sizeof any) &&
          !getsockname(s, (struct sockaddr *)&any, &n));
  close(s);
  port = ntohs(any.sin_port);
  FILE *f = fopen(api, "rb");
  REQUIRE(f);
  const size_t size = fread(text, 1, sizeof text - 1, f);
  REQUIRE(!fclose(f) && size < sizeof text - 1);
  char *at = strstr(text, "8080");
  REQUIRE(at && mkdtemp(directory));
  snprintf(source, sizeof source, "%s/api.ery", directory);
  REQUIRE((f = fopen(source, "wb")));
  fprintf(f, "%.*s%u%s", (int)(at - text), text, port, at + 4);
  REQUIRE(!fclose(f));
  int out[2];
  REQUIRE(!pipe(out));
  server = fork();
  REQUIRE(server >= 0);
  if (!server) {
    dup2(out[1], 1);
    close(out[0]);
    close(out[1]);
    execl(erydan, erydan, "run", source, "--allow-net", (char *)NULL);
    _exit(127);
  }
  close(out[1]);
  /* The line that it says when it listens. */
  size_t k = 0;
  while (k < sizeof text - 1 && !memchr(text, '\n', k)) {
    struct pollfd p = {.fd = out[0], .events = POLLIN};
    REQUIRE(poll(&p, 1, 40000) == 1);
    const ssize_t got = read(out[0], text + k, sizeof text - 1 - k);
    REQUIRE(got > 0);
    k += (size_t)got;
  }
  text[k] = 0;
  REQUIRE(strstr(text, "listening"));
}
int main(int argc, char **argv) {
  REQUIRE(argc == 3);
  signal(SIGPIPE, SIG_IGN);
  atexit(clean);
  start(argv[1], argv[2]);
  routes();
  hostile();
  streams();
  crowded();
  /* The signal lets a request that has begun come to its end. */
  static char t[ROOM];
  const int s = open_one();
  REQUIRE(s >= 0 && put(s, "GET / HTTP/1.1\r\nHost: a\r\n", 25));
  nanosleep(&(struct timespec){.tv_nsec = 200000000}, NULL);
  REQUIRE(!kill(server, SIGTERM));
  nanosleep(&(struct timespec){.tv_nsec = 200000000}, NULL);
  REQUIRE(put(s, "\r\n", 2));
  rest(s, t, 8000);
  close(s);
  REQUIRE(strstr(t, "Hello"));
  int status;
  REQUIRE(waitpid(server, &status, 0) == server);
  server = 0;
  REQUIRE(WIFEXITED(status) && !WEXITSTATUS(status) && open_one() < 0);
  return 0;
}
