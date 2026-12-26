/* Waits of generated C on real sockets of this host, beside `poll` asked by
   the test itself. ready.cmake writes the program's C to UNIT and compiles this
   around it, once for each way to wait that the host has (ERY_KQUEUE).
     ready ROUNDS
   Everything goes over 127.0.0.1 in one process. What a socket has to say can
   change until the system has moved the last bytes, so an answer that differs
   from `poll` is asked for again and has to agree within a second. */
#define main unit_main
#include UNIT
#undef main
#include <stdbool.h>
#include <sys/resource.h>
#include <sys/wait.h>
enum { CELLS = 64, MS = 1000000, OTHERS = 24 };
static uint8_t cell[CELLS];
static uint64_t seed = 7;
static unsigned line;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "ready: line %d from %u: %s\n", __LINE__, line, #x);     \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#define DO(x) (line = __LINE__, (x))
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static size_t place(unsigned c) { return ery_place(&cell[c]); }
static bool held(unsigned c) { return place(c) < CELLS; }
static int number(unsigned c) { return ery_socket[place(c)]; }
/* So that the next wait does not go to `poll` for the many of the last. */
static void sparse(void) {
#if ERY_KQUEUE
  ery_last = 0;
#endif
}
/* A program that has not waited yet. */
static void fresh(void) {
#if ERY_KQUEUE
  if (ery_queue >= 0)
    close(ery_queue);
  ery_queue = -1;
  ery_last = 0;
  memset(ery_asked, 0, sizeof ery_asked);
#endif
}
static void queued(bool is) {
#if ERY_KQUEUE
  REQUIRE((ery_queue >= 0) == is);
#else
  (void)is;
#endif
}
/* What the contract says of one socket, from `poll` for it alone. */
static uint8_t alone(int fd, uint8_t wants) {
  struct pollfd p = {fd, (short)((wants & 1 ? POLLIN : 0) |
                                 (wants & 2 ? POLLOUT : 0)), 0};
  REQUIRE(poll(&p, 1, 0) >= 0);
  if (p.revents & (POLLERR | POLLHUP | POLLNVAL))
    return wants;
  return (uint8_t)((p.revents & POLLIN ? 1 : 0) |
                   (p.revents & POLLOUT ? 2 : 0));
}
/* One wait that only looks, with these bytes, until it agrees. */
static void agree(const uint8_t *asks) {
  for (unsigned tries = 0;; tries++) {
    uint8_t want[CELLS];
    unsigned count = 0, asked = 0;
    for (unsigned c = 0; c < CELLS; c++) {
      want[c] = asks[c];
      if (held(c) && asks[c] & 3) {
        want[c] = alone(number(c), asks[c] & 3);
        asked++;
        count += want[c] != 0;
      }
    }
    memcpy(cell, asks, CELLS);
    if (pick(4))
      sparse();
    const uint64_t said = ery_any(0, cell, CELLS);
    if (!asked) {
      REQUIRE(said == ERY_NET(8) && !memcmp(cell, asks, CELLS));
      return;
    }
    if (said == (count ? count : ERY_NET(3)) && !memcmp(cell, want, CELLS))
      return;
    REQUIRE(said >> 32 == 0 || said == ERY_NET(3));
    REQUIRE(tries < 1000);
    poll(NULL, 0, 1);
  }
}
static uint64_t home;
static void listener(unsigned c) {
  const uint64_t port = DO(ery_listen(UINT64_C(0x7f000001) << 16, &cell[c], 1));
  REQUIRE(port && port < 65536);
  home = UINT64_C(0x7f000001) << 16 | port;
}
static void pair(unsigned from, unsigned near, unsigned far) {
  uint64_t r = ery_connect(home, &cell[near], 1);
  for (unsigned k = 0; k < 1000 && r == ERY_NET(1); k++) {
    poll(NULL, 0, 1);
    r = ery_connect(home, &cell[near], 1);
  }
  REQUIRE(r == 0);
  r = ERY_NET(1);
  for (unsigned k = 0; k < 1000 && r == ERY_NET(1); k++) {
    r = ery_accept(&cell[from], 1, &cell[far], 1);
    if (r)
      poll(NULL, 0, 1);
  }
  REQUIRE(r == 0);
}
static void shut(unsigned c) { REQUIRE(ery_end(&cell[c], 1) == 0); }
static void clear(void) {
  for (unsigned c = 0; c < CELLS; c++)
    if (held(c))
      shut(c);
}
/* Bytes, ends of one direction, resets, full sockets, sockets that go and
   others that get their descriptors, in any order, and after each a wait with
   any bytes. */
static void random_states(unsigned rounds) {
  static uint8_t junk[65536];
  fresh();
  listener(0);
  for (unsigned n = 0; n < rounds; n++) {
    const unsigned c = 1 + pick(CELLS - 1), d = 1 + pick(CELLS - 1);
    line = n;
    switch (held(c) ? pick(7) : 7) {
    case 0:
      (void)ery_send(&cell[c], 1, junk, 1 + pick(100));
      break;
    case 1:
      (void)ery_receive(&cell[c], 1, junk, 1 + pick(200));
      break;
    case 2:
      (void)shutdown(number(c), pick(2) ? SHUT_WR : SHUT_RDWR);
      break;
    case 3: {
      const struct linger none = {1, 0};
      (void)setsockopt(number(c), SOL_SOCKET, SO_LINGER, &none, sizeof none);
      (void)ery_end(&cell[c], 1);
      break;
    }
    case 4:
      if (pick(4) == 0)
        while (ery_send(&cell[c], 1, junk, sizeof junk) >> 32 == 0)
          ;
      break;
    case 5:
      while (ery_receive(&cell[c], 1, junk, sizeof junk) - 1 < UINT32_MAX)
        ;
      break;
    case 6:
      (void)ery_end(&cell[c], 1);
      break;
    default:
      if (c != d && !held(d))
        pair(0, c, d);
    }
    uint8_t asks[CELLS];
    for (unsigned k = 0; k < CELLS; k++)
      asks[k] = (uint8_t)(pick(3) ? pick(4) : pick(256));
    agree(asks);
  }
  queued(true);
  clear();
}
/* The bytes of two sockets that ask and have nothing: how long a wait took. */
static uint64_t quiet(unsigned a, unsigned b, uint64_t length, uint64_t wants) {
  memset(cell, 0, sizeof cell);
  cell[a] = cell[b] = 1;
  sparse();
  const uint64_t from = ery_clock();
  REQUIRE(ery_any(from + length, cell, CELLS) == wants);
  return ery_clock() - from;
}
static void deadlines(void) {
  fresh();
  listener(0);
  pair(0, 1, 2);
  pair(0, 3, 4);
  for (unsigned k = 0; k < 5; k++) {
    const uint64_t length = (k + 1) * 7 * MS + k * 123457;
    const uint64_t took = DO(quiet(1, 3, length, ERY_NET(3)));
    REQUIRE(took >= length && took < length + 2000 * (uint64_t)MS);
    REQUIRE(!cell[1] && !cell[3]);
  }
  REQUIRE(DO(quiet(1, 3, 0, ERY_NET(3))) < 1000 * (uint64_t)MS);
  /* A socket with bytes that asked before and does not now ends no wait. */
  REQUIRE(ery_send(&cell[2], 1, (const uint8_t *)"x", 1) == 1);
  memset(cell, 0, sizeof cell);
  cell[1] = cell[3] = 1;
  sparse();
  REQUIRE(ery_any(UINT64_MAX, cell, CELLS) == 1 && cell[1] == 1 && !cell[3]);
  REQUIRE(DO(quiet(0, 3, 20 * MS, ERY_NET(3))) >= 20 * MS);
  /* It asks again and is told at once, twice, as nothing was received. */
  for (unsigned k = 0; k < 2; k++)
    REQUIRE(DO(quiet(1, 3, 1000 * (uint64_t)MS, 1)) < 900 * (uint64_t)MS);
  /* Both answers of one socket count once. */
  memset(cell, 0, sizeof cell);
  cell[0] = 1;
  cell[1] = 3;
  cell[3] = 1;
  sparse();
  REQUIRE(ery_any(0, cell, CELLS) == 1 && cell[1] == 3 && !cell[0]);
  queued(true);
  clear();
}
/* The end of what the other side sends, while there is no room to send. Where
   `poll` takes that for the end of the connection the byte has both bits. */
static void ended(void) {
  static uint8_t junk[65536];
  fresh();
  listener(0);
  pair(0, 1, 2);
  unsigned full = 0;
  while (full < 20) { /* the system may still make room for a moment */
    full = ery_send(&cell[1], 1, junk, sizeof junk) >> 32 ? full + 1 : 0;
    poll(NULL, 0, full != 0);
  }
  memset(cell, 0, sizeof cell);
  cell[0] = 1;
  cell[1] = 3;
  sparse();
  REQUIRE(ery_any(0, cell, CELLS) == ERY_NET(3) && !cell[1]);
  REQUIRE(!shutdown(number(2), SHUT_WR));
  cell[0] = 1;
  cell[1] = 3;
  sparse();
  REQUIRE(ery_any(ery_clock() + 1000 * (uint64_t)MS, cell, CELLS) == 1);
  REQUIRE(cell[1] == alone(number(1), 3) && !cell[0]);
  queued(true);
  clear();
}
static volatile sig_atomic_t signals;
static void on(int s) {
  (void)s;
  signals = 1;
}
/* A wait that is interrupted all the time ends when it should. */
static void interrupted(void) {
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_handler = on;
  REQUIRE(!sigaction(SIGUSR1, &a, NULL));
  fresh();
  listener(0);
  pair(0, 1, 2);
  const pid_t parent = getpid(), child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    for (unsigned k = 0; k < 5000 && getppid() == parent; k++) {
      kill(parent, SIGUSR1);
      poll(NULL, 0, 1);
    }
    _exit(0);
  }
  while (!signals)
    poll(NULL, 0, 1);
  const uint64_t took = DO(quiet(0, 1, 60 * MS, ERY_NET(3)));
  REQUIRE(took >= 60 * MS && took < 3000 * (uint64_t)MS);
  REQUIRE(ery_send(&cell[2], 1, (const uint8_t *)"x", 1) == 1);
  REQUIRE(DO(quiet(0, 1, 3000 * (uint64_t)MS, 1)) < 2900 * (uint64_t)MS);
  kill(child, SIGKILL);
  REQUIRE(waitpid(child, NULL, 0) == child);
  clear();
}
/* A socket that gets the place and the descriptor of one that was ready is as
   new, whichever way the first one went. */
static void again(void) {
  fresh();
  listener(0);
  pair(0, 5, 6);
  for (unsigned k = 0; k < 20; k++) {
    pair(0, 1, 2);
    const int fd = number(1);
    REQUIRE(ery_send(&cell[2], 1, (const uint8_t *)"x", 1) == 1);
    REQUIRE(DO(quiet(1, 5, 1000 * (uint64_t)MS, 1)) < 900 * (uint64_t)MS);
    shut(1);
    if (k % 2)
      shut(2);
    listener(3); /* the lowest descriptor, which is that one */
    REQUIRE(number(3) == fd);
    REQUIRE(DO(quiet(3, 5, 5 * MS, ERY_NET(3))) >= 5 * MS);
    if (!(k % 2))
      shut(2);
    shut(3);
    listener(7); /* pair() goes to the last one */
    shut(0);
    listener(0);
    shut(7);
  }
  queued(true);
  clear();
}
/* A connection that is refused is never told as one that is there, whichever
   way the program learns that it can ask. */
static void refused(void) {
  fresh();
  listener(0);
  const uint64_t port = ery_listen(UINT64_C(0x7f000001) << 16, &cell[1], 1);
  REQUIRE(port && port < 65536);
  shut(1);
  for (unsigned k = 0; k < 40; k++) {
    const uint64_t nobody = UINT64_C(0x7f000001) << 16 | port;
    uint64_t r = ery_connect(nobody, &cell[2], 1);
    if (r == ERY_NET(1) && k % 2) {
      memset(cell, 0, sizeof cell);
      cell[0] = 1;
      cell[2] = 2;
      sparse();
      REQUIRE(ery_any(ery_clock() + 5000 * (uint64_t)MS, cell, CELLS) == 1);
      REQUIRE(cell[2] == 2 && !cell[0]);
      r = ery_connect(nobody, &cell[2], 1);
      REQUIRE(r != ERY_NET(1));
    }
    const uint64_t until = ery_clock() + 5000 * (uint64_t)MS;
    while (r == ERY_NET(1) && ery_clock() < until)
      r = ery_connect(nobody, &cell[2], 1);
    REQUIRE(r == ERY_NET(4) && !held(2));
    pair(0, 2, 3); /* the place and the descriptor are as new */
    REQUIRE(ery_connect(home, &cell[2], 1) == ERY_NET(9));
    shut(2);
    shut(3);
  }
  clear();
}
/* Many sockets that are busy and then few, again and again, while some go and
   others come, so that each way to wait takes over from the other with what it
   last knew. No answer may be missing, late or left from before. */
static void shifting(void) {
  enum { PAIRS = 30, TURNS = 400 };
  unsigned dense = 0, thin = 0, changes = 0, was = 2;
  bool busy[PAIRS] = {false};
  uint8_t b[8];
  fresh();
  listener(0);
  for (unsigned k = 0; k < PAIRS; k++)
    pair(0, 1 + 2 * k, 2 + 2 * k);
  for (unsigned n = 0; n < TURNS; n++) {
    line = n;
    /* from none to all and back */
    const unsigned wave = n % 40, most = wave < 20 ? wave * 3 / 2 : 0;
    for (unsigned k = 0; k < PAIRS; k++) {
      const unsigned near = 1 + 2 * k, far = near + 1;
      if (pick(12) == 0) { /* another connection in the same places */
        shut(near);
        shut(far);
        pair(0, near, far);
        busy[k] = false;
      }
      if (busy[k] != (k < most)) {
        if (busy[k])
          REQUIRE(ery_receive(&cell[near], 1, b, sizeof b) == 1);
        else {
          REQUIRE(ery_send(&cell[far], 1, (const uint8_t *)"x", 1) == 1);
          struct pollfd p = {number(near), POLLIN, 0};
          REQUIRE(poll(&p, 1, 5000) == 1);
        }
        busy[k] = !busy[k];
      }
    }
    memset(cell, 0, sizeof cell);
    cell[0] = 1;
    unsigned count = 0;
    for (unsigned k = 0; k < PAIRS; k++) {
      cell[1 + 2 * k] = 1;
      count += busy[k];
    }
#if ERY_KQUEUE
    const unsigned way = ery_last * 4 >= PAIRS + 1;
#else
    const unsigned way = 1;
#endif
    dense += way;
    thin += !way;
    changes += was != 2 && was != way;
    was = way;
    const uint64_t length = count ? 5000 * (uint64_t)MS : 2 * MS,
                   from = ery_clock();
    REQUIRE(ery_any(from + length, cell, CELLS) ==
            (count ? count : ERY_NET(3)));
    REQUIRE(count ? ery_clock() - from < length : ery_clock() - from >= length);
    REQUIRE(!cell[0]);
    for (unsigned k = 0; k < PAIRS; k++)
      REQUIRE(cell[1 + 2 * k] == busy[k]);
  }
  REQUIRE(dense > TURNS / 10 && (!ERY_KQUEUE || (thin > TURNS / 10 &&
                                                changes >= TURNS / 40)));
  queued(true);
  clear();
}
/* Takes descriptors until only `left` are to be had. */
static int hog[OTHERS + 8];
static unsigned hogs;
static void limit(unsigned left) {
  struct rlimit r;
  REQUIRE(!getrlimit(RLIMIT_NOFILE, &r));
  const int top = dup(0);
  REQUIRE(top >= 0);
  close(top);
  r.rlim_cur = (rlim_t)top + OTHERS;
  REQUIRE(!setrlimit(RLIMIT_NOFILE, &r));
  for (hogs = 0; (hog[hogs] = dup(0)) >= 0; hogs++)
    REQUIRE(hogs < OTHERS + 4);
  REQUIRE(errno == EMFILE && hogs > left);
  while (left--)
    close(hog[--hogs]);
}
static void unlimit(rlim_t was) {
  struct rlimit r;
  while (hogs)
    close(hog[--hogs]);
  REQUIRE(!getrlimit(RLIMIT_NOFILE, &r));
  r.rlim_cur = was;
  REQUIRE(!setrlimit(RLIMIT_NOFILE, &r));
}
/* The last descriptors go to sockets and not to the way of waiting. */
static void exhausted(void) {
  struct rlimit r;
  REQUIRE(!getrlimit(RLIMIT_NOFILE, &r));
  for (unsigned way = 0; way < 4; way++) {
    fresh();
    listener(0);
    pair(0, 1, 2);
    if (way < 3) {
      REQUIRE(DO(quiet(0, 1, 0, ERY_NET(3))) < 1000 * (uint64_t)MS);
      queued(true);
    }
    /* One comes before the descriptors run out and is not to be lost. */
    const struct sockaddr_in a = ery_named(home);
    const int early = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(early >= 0 &&
            !connect(early, (const struct sockaddr *)&a, sizeof a));
    struct pollfd p = {number(0), POLLIN, 0};
    REQUIRE(poll(&p, 1, 5000) == 1);
    unsigned coming = 1;
    /* None is left but the one that a queue has. */
    limit(way ? 0 : 1);
    if (way == 0) { /* one connects, and one more is accepted */
      const uint64_t r0 = ery_connect(home, &cell[3], 1);
      REQUIRE(r0 == 0 || r0 == ERY_NET(1));
      coming++;
      uint64_t came = ERY_NET(1);
      for (unsigned k = 0; k < 1000 && came == ERY_NET(1); k++) {
        poll(NULL, 0, 1);
        came = ery_accept(&cell[0], 1, &cell[4], 1);
      }
      REQUIRE(came == (ERY_KQUEUE ? 0 : ERY_NET(6)));
      coming -= came == 0;
    } else if (way < 3) {
      const uint64_t got =
          way == 1 ? ery_connect(home, &cell[3], 1)
                   : ery_listen(UINT64_C(0x7f000001) << 16, &cell[3], 1);
      REQUIRE((got == ERY_NET(6)) == !ERY_KQUEUE);
      coming += way == 1 && ERY_KQUEUE;
    }
    if (way < 3) /* and then there is really none */
      REQUIRE(ery_listen(UINT64_C(0x7f000001) << 16, &cell[9], 1) ==
              ERY_NET(6));
    if (way < 3 || !ERY_KQUEUE)
      for (unsigned k = 0; k < 3; k++)
        REQUIRE(ery_accept(&cell[0], 1, &cell[5], 1) == ERY_NET(6));
    /* Waiting goes on without the queue, also for the first time. */
    REQUIRE(ery_send(&cell[2], 1, (const uint8_t *)"x", 1) == 1);
    memset(cell, 0, sizeof cell);
    cell[1] = cell[2] = 1;
    REQUIRE(ery_any(ery_clock() + 2000 * (uint64_t)MS, cell, CELLS) == 1);
    REQUIRE(cell[1] == 1 && cell[2] == 0);
    queued(false);
    unlimit(r.rlim_cur);
    /* All who came are there still, and nobody was turned away. */
    for (unsigned k = 0; k < coming; k++)
      REQUIRE(ery_accept(&cell[0], 1, &cell[10 + k], 1) == 0);
    p.fd = early;
    REQUIRE(poll(&p, 1, 0) == 0);
    close(early);
    clear();
  }
}
/* A queue that stops working is left, and the wait has its answer. */
static void broken(void) {
#if ERY_KQUEUE
  for (unsigned way = 0; way < 2; way++) {
    fresh();
    listener(0);
    pair(0, 1, 2);
    pair(0, 3, 4);
    REQUIRE(DO(quiet(1, 3, 0, ERY_NET(3))) < 1000 * (uint64_t)MS);
    if (way) { /* one change fails: what is to be taken out is not there */
      struct kevent c;
      memset(&c, 0, sizeof c);
      c.ident = (uintptr_t)number(1);
      c.filter = EVFILT_READ;
      c.flags = EV_DELETE;
      REQUIRE(!kevent(ery_queue, &c, 1, NULL, 0, NULL));
    } else
      REQUIRE(!close(ery_queue));
    REQUIRE(ery_send(&cell[4], 1, (const uint8_t *)"x", 1) == 1);
    REQUIRE(DO(quiet(0, 3, 1000 * (uint64_t)MS, 1)) < 900 * (uint64_t)MS);
    queued(false);
    clear();
  }
#endif
}
int main(int argc, char **argv) {
  REQUIRE(argc == 2);
  alarm(100);
  signal(SIGPIPE, SIG_IGN);
  (void)unit_main;
  ery_root[0] = cell; /* a buffer of the program */
  ery_extent[0] = CELLS;
  deadlines();
  ended();
  interrupted();
  again();
  refused();
  shifting();
  exhausted();
  broken();
  random_states((unsigned)strtoul(argv[1], NULL, 10));
  puts(ERY_KQUEUE ? "queue" : "poll");
  return 0;
}
