/* Load for a server that takes PORT CONNECTIONS and says where it listens, as
   examples/system/server.ery does.
     bench_http ROUNDS SECONDS CONNECTIONS RATE SERVER...
   Each round starts every server once, in turn, on one processor, and asks it
   for /health from up to three others over that many connections that stay, so
   that it is the server that has too much to do. RATE 0 asks
   again as soon as an answer is there. Otherwise so many requests are due in
   each second at fixed times, and the delay of an answer counts from when its
   request was due, so a server that stops for a moment is not flattered. Every
   byte of every answer is compared. Linux only. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum {
  MOST = 63,
  THREADS = 3,
  LONGEST = 3600,
  SERVERS = 8,
  ROUNDS = 64,
  FINE = 128,
  BUCKETS = 64 * FINE
};
#define SECOND UINT64_C(1000000000)
#define REQUEST "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"
#define ANSWER                                                                 \
  "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "      \
  "16\r\n\r\n{\"status\":\"ok\"}\n"
static pid_t server;
static void stop(const char *why) {
  fprintf(stderr, "bench_http: %s (%s)\n", why, strerror(errno));
  if (server > 0)
    kill(server, SIGKILL);
  exit(1);
}
static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * SECOND + (uint64_t)t.tv_nsec;
}
/* Delays by size, each bucket at most 1/128 wide. */
static unsigned bucket_of(uint64_t ns) {
  unsigned up = 0;
  while (ns >> up >= 2 * FINE)
    up++;
  return up * FINE + (unsigned)(ns >> up);
}
static double delay_at(const uint64_t *bucket, double part, uint64_t count) {
  uint64_t before = 0;
  const uint64_t want = (uint64_t)((double)count * part);
  for (unsigned k = 0; k < BUCKETS; k++)
    if ((before += bucket[k]) > want) {
      const unsigned up = k < 2 * FINE ? 0 : k / FINE - 1;
      return (double)((uint64_t)(k - up * FINE) << up) / 1000;
    }
  return 0;
}
typedef struct {
  double rate, middle, high, higher, most, cpu, busy, slowest;
  uint64_t peak, growth;
} Result;
static void pin(unsigned from_last) {
  cpu_set_t allowed, one;
  CPU_ZERO(&allowed);
  if (sched_getaffinity(0, sizeof allowed, &allowed))
    return;
  for (size_t k = CPU_SETSIZE; k-- > 0;)
    if (CPU_ISSET(k, &allowed) && !from_last--) {
      CPU_ZERO(&one);
      CPU_SET(k, &one);
      sched_setaffinity(0, sizeof one, &one);
      return;
    }
}
/* A number after a name in a file of the server's process. */
static uint64_t told(const char *file, const char *name) {
  char path[64], line[256];
  snprintf(path, sizeof path, "/proc/%ld/%s", (long)server, file);
  FILE *in = fopen(path, "r");
  uint64_t value = 0;
  while (in && fgets(line, sizeof line, in))
    if (!strncmp(line, name, strlen(name))) {
      value = strtoull(line + strlen(name), NULL, 10);
      break;
    }
  if (in)
    fclose(in);
  return value;
}
static unsigned start(const char *path, unsigned connections) {
  int out[2];
  char count[16], line[64] = {0};
  snprintf(count, sizeof count, "%u", connections);
  if (pipe(out))
    stop("no pipe");
  server = fork();
  if (!server) {
    pin(0);
    dup2(out[1], 1);
    close(out[0]);
    close(out[1]);
    char zero[] = "0", *copy = strdup(path), *args[] = {copy, zero, count, 0};
    char *none[] = {NULL};
    execve(path, args, none);
    _exit(127);
  }
  close(out[1]);
  for (size_t n = 0; n + 1 < sizeof line && !strchr(line, '\n'); n++)
    if (read(out[0], &line[n], 1) != 1)
      stop("the server does not start");
  close(out[0]);
  const char *port = strrchr(line, ':');
  return port ? (unsigned)strtoul(port + 1, NULL, 10) : 0;
}
typedef struct {
  int fd;
  size_t have;
  uint64_t due; /* when the request that is under way was to go */
  bool under_way;
} Line;
static void ask(Line *l, uint64_t due) {
  l->due = due;
  l->under_way = true;
  l->have = 0;
  if (write(l->fd, REQUEST, sizeof REQUEST - 1) != sizeof REQUEST - 1)
    stop("a request does not go");
}
/* One of the threads that ask, with connections of its own. */
typedef struct {
  unsigned number, threads, port, connections;
  uint64_t begin, from, to;
  double gap; /* between two of all the requests, or 0 */
  pthread_t thread;
  Line line[MOST];
  uint64_t bucket[BUCKETS], count, second[LONGEST];
  double most;
} Asker;
static void joins(Asker *a, int all) {
  for (unsigned k = 0; k < a->connections; k++) {
    struct sockaddr_in at = {.sin_family = AF_INET,
                             .sin_port = htons((uint16_t)a->port)};
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int yes = 1, fd = socket(AF_INET, SOCK_STREAM, 0);
    a->line[k] = (Line){.fd = fd};
    if (connect(fd, (const struct sockaddr *)&at, sizeof at))
      stop("no connection");
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    struct epoll_event e = {.events = EPOLLIN, .data.u32 = k};
    epoll_ctl(all, EPOLL_CTL_ADD, fd, &e);
  }
}
/* True once a whole answer is there. */
static bool hears(Line *l) {
  char got[256];
  const ssize_t is = read(l->fd, got, sizeof got);
  if (is <= 0 || !l->under_way || l->have + (size_t)is > sizeof ANSWER - 1 ||
      memcmp(got, &ANSWER[l->have], (size_t)is))
    stop("a wrong answer");
  l->have += (size_t)is;
  return l->have == sizeof ANSWER - 1;
}
static void *asks(void *context) {
  Asker *a = context;
  const int all = epoll_create1(0);
  pin(1 + a->number);
  joins(a, all);
  uint64_t asked = 0;
  unsigned next = 0, busy = 0;
  for (uint64_t t = now(); t < a->to || busy; t = now()) {
    while (t < a->to && busy < a->connections) {
      const uint64_t due =
          a->gap > 0
              ? a->begin + (uint64_t)((double)(asked * a->threads + a->number) *
                                      a->gap)
              : t;
      if (due > t)
        break;
      while (a->line[next % a->connections].under_way)
        next++;
      ask(&a->line[next++ % a->connections], due);
      asked++;
      busy++;
    }
    struct epoll_event e[MOST];
    /* With a rate this turns without a rest: its processor has no other work.
     */
    const int n = epoll_wait(all, e, MOST, a->gap > 0 ? 0 : 1000);
    const uint64_t came = now();
    for (int k = 0; k < n; k++) {
      Line *l = &a->line[e[k].data.u32];
      if (!hears(l))
        continue;
      l->under_way = false;
      busy--;
      if (l->due < a->from || came >= a->to)
        continue;
      a->bucket[bucket_of(came - l->due)]++;
      a->count++;
      a->second[(came - a->from) / SECOND]++;
      const double d = (double)(came - l->due) / 1000;
      a->most = d > a->most ? d : a->most;
    }
    if (came > a->to + 10 * SECOND)
      stop("answers are missing");
  }
  close(all);
  return NULL;
}
static void rest_until(uint64_t at) {
  const struct timespec t = {(time_t)(at / SECOND), (long)(at % SECOND)};
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL))
    ;
}
static Result measure(const char *path, unsigned seconds, unsigned connections,
                      double rate) {
  static Asker asker[THREADS];
  Result r = {0};
  const long processors = sysconf(_SC_NPROCESSORS_ONLN);
  unsigned threads = processors > THREADS ? THREADS : 1;
  threads = threads > connections ? connections : threads;
  const unsigned port = start(path, connections);
  /* The first half of a second is not measured. */
  const uint64_t begin = now(), from = begin + SECOND / 2,
                 to = from + seconds * SECOND;
  for (unsigned k = 0; k < threads; k++) {
    asker[k] = (Asker){.number = k,
                       .threads = threads,
                       .port = port,
                       .begin = begin,
                       .from = from,
                       .to = to,
                       .gap = rate > 0 ? (double)SECOND / rate : 0};
    asker[k].connections = (connections + k) / threads;
    if (pthread_create(&asker[k].thread, NULL, asks, &asker[k]))
      stop("no thread");
  }
  rest_until(from);
  const uint64_t cpu = told("schedstat", ""), memory = told("status", "VmRSS:");
  rest_until(to);
  const uint64_t used = told("schedstat", "") - cpu;
  r.growth = told("status", "VmRSS:");
  r.growth -= memory < r.growth ? memory : r.growth;
  r.peak = told("status", "VmHWM:");
  uint64_t count = 0, second[LONGEST] = {0};
  static uint64_t bucket[BUCKETS];
  memset(bucket, 0, sizeof bucket);
  for (unsigned k = 0; k < threads; k++) {
    const Asker *a = &asker[k];
    pthread_join(a->thread, NULL);
    for (unsigned j = 0; j < a->connections; j++)
      close(a->line[j].fd);
    for (unsigned j = 0; j < BUCKETS; j++)
      bucket[j] += a->bucket[j];
    for (unsigned j = 0; j < seconds; j++)
      second[j] += a->second[j];
    count += a->count;
    r.most = a->most > r.most ? a->most : r.most;
  }
  r.cpu = (double)used / 1000 / (double)count;
  r.busy = (double)used / (double)SECOND / seconds * 100;
  r.rate = (double)count / seconds;
  r.middle = delay_at(bucket, 0.5, count);
  r.high = delay_at(bucket, 0.99, count);
  r.higher = delay_at(bucket, 0.999, count);
  r.slowest = (double)second[0];
  for (unsigned k = 1; k < seconds; k++)
    r.slowest = (double)second[k] < r.slowest ? (double)second[k] : r.slowest;
  int status;
  if (waitpid(server, &status, 0) != server || !WIFEXITED(status) ||
      WEXITSTATUS(status))
    stop("the server does not end well");
  server = 0;
  return r;
}
static int less(const void *a, const void *b) {
  const double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}
static double median(const Result *r, unsigned n, size_t member) {
  double v[ROUNDS];
  for (unsigned k = 0; k < n; k++)
    memcpy(&v[k], (const char *)&r[k] + member, sizeof *v);
  qsort(v, n, sizeof *v, less);
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}
int main(int argc, char **argv) {
  static Result r[SERVERS][ROUNDS];
  const unsigned rounds = argc > 1 ? (unsigned)atoi(argv[1]) : 0,
                 lines = argc > 3 ? (unsigned)atoi(argv[3]) : 0;
  const unsigned seconds = argc > 2 ? (unsigned)atoi(argv[2]) : 0;
  const double rate = argc > 4 ? atof(argv[4]) : 0;
  const unsigned servers = argc > 5 ? (unsigned)argc - 5 : 0;
  if (!rounds || rounds > ROUNDS || !lines || lines > MOST || !seconds ||
      seconds > LONGEST || !servers || servers > SERVERS) {
    fputs("bench_http ROUNDS SECONDS CONNECTIONS RATE SERVER...\n", stderr);
    return 2;
  }
  signal(SIGPIPE, SIG_IGN);
  for (unsigned k = 0; k < rounds; k++)
    for (unsigned j = 0; j < servers; j++) {
      const unsigned is = (j + k) % servers;
      r[is][k] = measure(argv[5 + is], seconds, lines, rate);
    }
  printf("%u rounds of %u s, %u connections, %g requests/s asked\n", rounds,
         seconds, lines, rate);
  puts("requests/s  slowest s  p50 us  p99 us  p99.9 us  most us  CPU us/req  "
       "busy %  "
       "peak KiB  growth KiB  server");
#define OF(m) median(r[k], rounds, offsetof(Result, m))
  for (unsigned k = 0; k < servers; k++) {
    uint64_t peak = 0, growth = 0;
    for (unsigned j = 0; j < rounds; j++) {
      peak = r[k][j].peak > peak ? r[k][j].peak : peak;
      growth = r[k][j].growth > growth ? r[k][j].growth : growth;
    }
    const char *name = strrchr(argv[5 + k], '/');
    printf("%10.0f %10.0f %7.1f %7.1f %9.1f %8.1f %11.3f %7.0f %9" PRIu64
           " %11" PRIu64 "  %s\n",
           OF(rate), OF(slowest), OF(middle), OF(high), OF(higher), OF(most),
           OF(cpu), OF(busy), peak, growth, name ? name + 1 : argv[5 + k]);
  }
  return 0;
}
