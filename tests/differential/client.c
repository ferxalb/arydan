/* A client for examples/system/server.ery that is not polite: it sends whole
   requests, parts of them, two at once, a byte at a time and what is no
   request, goes away in the middle, and compares every answer byte for byte.
     client COMMAND... starts the server as COMMAND... 0 CONNECTIONS PLACES,
   takes the port from its first line, and wants it to end with 0 after its
   connections. ERY_SERVED says how many places the limits of the server leave
   it.
   Everything goes over 127.0.0.1. Nothing here waits longer than its alarm. */
#ifdef __APPLE__ /* where the strict names leave out some of these headers */
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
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
enum { PLACES = 4 };
static unsigned served = PLACES; /* at once, fewer if descriptors run out */
static const char *now = "the start";
static pid_t server;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "client: %s: failed line %d: %s\n", now, __LINE__, #x);  \
      if (server > 0)                                                          \
        kill(server, SIGKILL);                                                 \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static unsigned port, connections;
static int join(void) {
  struct sockaddr_in a = {.sin_family = AF_INET,
                          .sin_port = htons((uint16_t)port)};
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(s >= 0 && !connect(s, (const struct sockaddr *)&a, sizeof a));
  connections++;
  return s;
}
static void give(int s, const char *bytes, size_t n) {
  while (n) {
    const ssize_t k = write(s, bytes, n);
    REQUIRE(k > 0);
    bytes += k;
    n -= (size_t)k;
  }
}
static void say(int s, const char *text) { give(s, text, strlen(text)); }
/* The next bytes are exactly these, whatever comes after them. */
static void hears(int s, const char *text) {
  char got[1024];
  size_t n = 0;
  const size_t all = strlen(text);
  REQUIRE(all < sizeof got);
  while (n < all) {
    const ssize_t k = read(s, got + n, all - n);
    if (k <= 0 || memcmp(got + n, text + n, (size_t)k))
      fprintf(stderr, "client: %zd after %zu, with %.*s\n", k, n,
              (int)(n + (size_t)(k > 0 ? k : 0)), got);
    REQUIRE(k > 0 && !memcmp(got + n, text + n, (size_t)k));
    n += (size_t)k;
  }
}
static void ends(int s) {
  char byte;
  REQUIRE(read(s, &byte, 1) == 0);
  REQUIRE(!close(s));
}
#define HEALTH "GET /health HTTP/1.1\r\nHost: a\r\n\r\n"
#define SHOWS                                                                  \
  "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "      \
  "16\r\n"
#define BODY "\r\n{\"status\":\"ok\"}\n"
#define GOOD SHOWS BODY
#define NOT_FOUND                                                              \
  "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\n"                     \
  "Content-Length: 10\r\n\r\nnot found\n"
#define NOT_ALLOWED                                                            \
  "HTTP/1.1 405 Method Not Allowed\r\nAllow: GET, HEAD\r\n"                    \
  "Content-Length: 0\r\n\r\n"
#define REFUSAL(what)                                                          \
  "HTTP/1.1 " what "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
/* What is said, what is heard, and whether the server then ends it. */
static void exchanges(void) {
  static const struct {
    const char *name, *say, *hear;
    bool ends;
  } cases[] = {
      {"health", HEALTH, GOOD, false},
      {"head", "HEAD /health HTTP/1.1\r\nHost: a\r\n\r\n", SHOWS "\r\n", false},
      {"not found", "GET /healthy HTTP/1.1\r\nHost: a\r\n\r\n", NOT_FOUND,
       false},
      {"a query is another target", "GET /health?x HTTP/1.1\r\nHost: a\r\n\r\n",
       NOT_FOUND, false},
      {"another method", "PUT /health HTTP/1.1\r\nHost: a\r\n\r\n", NOT_ALLOWED,
       false},
      {"a body that is skipped",
       "POST /health HTTP/1.1\r\nHost: a\r\nContent-Length: 38\r\n\r\n"
       "GET /health HTTP/1.1\r\nHost: b\r\n\r\n12345" HEALTH,
       NOT_ALLOWED GOOD, false},
      {"three at once", HEALTH "GET / HTTP/1.1\r\nHost: a\r\n\r\n" HEALTH,
       GOOD NOT_FOUND GOOD, false},
      {"the last by its word",
       "GET /health HTTP/1.1\r\nHost: a\r\nConnection: close\r\n\r\n" HEALTH,
       SHOWS "Connection: close\r\n" BODY, true},
      {"an old client", "GET /health HTTP/1.0\r\n\r\n",
       SHOWS "Connection: close\r\n" BODY, true},
      {"an old client that stays",
       "GET /health HTTP/1.0\r\nConnection: keep-alive\r\n\r\n", GOOD, false},
      {"junk", "junk\r\n\r\n", REFUSAL("400 Bad Request"), true},
      {"junk after a request", HEALTH "\x16\x03\x01 no",
       GOOD REFUSAL("400 Bad Request"), true},
      {"no host", "GET /health HTTP/1.1\r\n\r\n", REFUSAL("400 Bad Request"),
       true},
      {"two lengths",
       "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\nContent-Length: "
       "2\r\n\r\nabc",
       REFUSAL("400 Bad Request"), true},
      {"a length and a coding",
       "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 1\r\n"
       "Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
       REFUSAL("400 Bad Request"), true},
      {"a coding",
       "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n",
       REFUSAL("501 Not Implemented"), true},
      {"another version", "GET / HTTP/2.0\r\n\r\n",
       REFUSAL("505 HTTP Version Not Supported"), true},
      {"a body that is too large",
       "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 8193\r\n\r\n",
       REFUSAL("413 Content Too Large"), true},
      {"the largest number",
       "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 999999999999999999\r\n"
       "\r\n",
       REFUSAL("413 Content Too Large"), true}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    now = cases[k].name;
    int s = join();
    say(s, cases[k].say);
    hears(s, cases[k].hear);
    if (!cases[k].ends) /* the server waits for more */
      REQUIRE(!shutdown(s, SHUT_WR));
    ends(s);
    /* The same in the smallest parts. */
    if (strlen(cases[k].say) > 200)
      continue;
    s = join();
    for (const char *p = cases[k].say; *p; p++) {
      const ssize_t sent = send(s, p, 1, MSG_NOSIGNAL);
      if (sent != 1) /* it has answered and gone, which it may */
        break;
    }
    hears(s, cases[k].hear);
    REQUIRE(!close(s));
  }
}
/* A head of 8192 bytes is the largest. The body has the same limit. */
static void sizes(void) {
  static char text[20000];
  static const char begin[] = "GET /health HTTP/1.1\r\nHost: a\r\nX: ",
                    end[] = "\r\n\r\n";
  for (unsigned over = 0; over < 2; over++) {
    now = over ? "a head that is too large" : "the largest head";
    const size_t n = 8192 + over;
    memset(text, 'x', sizeof text);
    memcpy(text, begin, sizeof begin - 1);
    memcpy(text + n - 4, end, 4);
    const int s = join();
    give(s, text, n);
    if (over) {
      hears(s, REFUSAL("431 Request Header Fields Too Large"));
      ends(s);
      continue;
    }
    hears(s, GOOD);
    REQUIRE(!close(s));
  }
  now = "the largest body";
  const int s = join();
  say(s, "POST /health HTTP/1.1\r\nHost: a\r\nContent-Length: 8192\r\n\r\n");
  give(s, text, 8192);
  say(s, HEALTH);
  hears(s, NOT_ALLOWED GOOD);
  REQUIRE(!close(s));
}
/* Clients that go away at each point, more of them than there are places for
   sockets, and some that do so with a reset. */
static void leaving(void) {
  now = "clients that leave";
  static const char text[] = HEALTH HEALTH;
  for (size_t n = 0; n < sizeof text; n++) {
    const int s = join();
    give(s, text, n);
    if (n % 3 == 1) {
      const struct linger none = {1, 0};
      REQUIRE(!setsockopt(s, SOL_SOCKET, SO_LINGER, &none, sizeof none));
    }
    REQUIRE(!close(s));
  }
  now = "after them";
  const int s = join();
  say(s, HEALTH);
  hears(s, GOOD);
  REQUIRE(!close(s));
}
static double seconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
/* A client that says a part and no more is not waited for forever, and one
   that waits meanwhile has its turn. */
static void slow(void) {
  now = "a slow client";
  const double from = seconds();
  const int s = join(), next = join();
  say(s, "GET /health HTTP/1.1\r\n");
  say(next, HEALTH);
  hears(s, REFUSAL("408 Request Timeout"));
  const double took = seconds() - from;
  REQUIRE(took > 4.9 && took < 20);
  REQUIRE(!close(s));
  hears(next, GOOD);
  REQUIRE(!close(next));
}
/* As many at once as the server has places, and one more, which waits in the
   queue of the system until a place is free, and is no error. */
static void crowded(void) {
  now = "more clients than places";
  int s[PLACES + 1];
  for (unsigned k = 0; k <= served; k++) {
    s[k] = join();
    say(s[k], "GET /health HTTP/1.1\r\n");
  }
  for (unsigned k = served; k-- > 0;) { /* each has its own request */
    say(s[k], "Host: a\r\n\r\n");
    hears(s[k], GOOD);
  }
  say(s[served], "Host: a\r\n\r\n");
  struct pollfd p = {s[served], POLLIN, 0};
  REQUIRE(poll(&p, 1, 200) == 0);
  REQUIRE(!close(s[1]));
  hears(s[served], GOOD);
  for (unsigned k = 0; k <= served; k++)
    if (k != 1)
      REQUIRE(!close(s[k]));
}
/* A client that asks and never reads fills what the system holds for it. The
   server keeps its answer, gives others theirs, and gives this one up. */
static void deaf(void) {
  now = "a client that does not read";
  const int s = join(), other = join(), small = 1;
  setsockopt(s, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
  struct pollfd p = {s, POLLOUT, 0};
  unsigned long sent = 0;
  while (poll(&p, 1, 300) == 1) {
    static const char text[] = HEALTH HEALTH HEALTH HEALTH;
    const ssize_t n = send(s, text + sent % (sizeof text - 1),
                           sizeof text - 1 - sent % (sizeof text - 1),
                           MSG_NOSIGNAL | MSG_DONTWAIT);
    REQUIRE(n > 0);
    sent += (unsigned long)n;
    REQUIRE(sent < 1ul << 28);
  }
  say(other, HEALTH);
  hears(other, GOOD);
  REQUIRE(!close(other));
  REQUIRE(!close(s));
}
int main(int argc, char **argv) {
  /* How many connections all of the above make. */
  enum { CONNECTIONS = 118 };
  char *command[16], count[16], places[16];
  int out[2];
  REQUIRE(argc > 1 && argc < 13);
  for (int k = 1; k < argc; k++)
    command[k - 1] = argv[k];
  /* The interpreter has a budget, and so no client that never reads. */
  const bool budget = getenv("ERY_BUDGET") != NULL;
  const char *few = getenv("ERY_SERVED");
  if (few)
    served = (unsigned)atoi(few);
  REQUIRE(served > 1 && served <= PLACES);
  const unsigned wants_all = CONNECTIONS - PLACES + served - (budget ? 2 : 0);
  snprintf(count, sizeof count, "%u", wants_all);
  command[argc - 1] = "0";
  command[argc] = count;
  snprintf(places, sizeof places, "%d", PLACES);
  command[argc + 1] = places;
  command[argc + 2] = NULL;
  REQUIRE(!pipe(out));
  server = fork();
  REQUIRE(server >= 0);
  if (!server) {
    dup2(out[1], 1);
    close(out[0]);
    close(out[1]);
    alarm(100);
    execv(command[0], command);
    _exit(127);
  }
  close(out[1]);
  signal(SIGPIPE, SIG_IGN);
  alarm(90);
  static const char wants[] = "listening on 127.0.0.1:";
  char line[64] = {0};
  for (size_t n = 0; n + 1 < sizeof line && !strchr(line, '\n'); n++)
    REQUIRE(read(out[0], line + n, 1) == 1);
  REQUIRE(!strncmp(line, wants, sizeof wants - 1));
  port = (unsigned)strtoul(line + sizeof wants - 1, NULL, 10);
  REQUIRE(port && port < 65536);
  exchanges();
  sizes();
  leaving();
  slow();
  crowded();
  if (!budget)
    deaf();
  now = "the end";
  if (connections != wants_all)
    fprintf(stderr, "client: %u connections\n", connections);
  REQUIRE(connections == wants_all);
  int status;
  REQUIRE(waitpid(server, &status, 0) == server);
  server = 0;
  REQUIRE(WIFEXITED(status) && !WEXITSTATUS(status));
  char byte;
  REQUIRE(read(out[0], &byte, 1) == 0);
  return 0;
}
