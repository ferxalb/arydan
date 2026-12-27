/* A process that uses a library made from examples/library/parts.ery, and what
   may not change for it: its signals, its descriptors, its mappings and its
   life. Threads call at once, traps leave buffers behind them, and the system
   refuses memory. On Linux the system says what the process has and a limit
   refuses more. macOS has neither, so there the library, which is linked into
   this program, gets the two functions for mappings from here. */
#define _GNU_SOURCE
#include "parts.h"
#include <dirent.h>
#include <errno.h>
#ifdef __APPLE__
#include <dlfcn.h>
#include <stdatomic.h>
#include <sys/mman.h>
#endif
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#ifdef __APPLE__
static atomic_uint held, asked;
static atomic_ulong held_bytes;
static atomic_bool refuses;
void *mmap(void *at, size_t n, int may, int how, int file, off_t from) {
  static void *(*real)(void *, size_t, int, int, int, off_t);
  if (!real)
    *(void **)(void *)&real = dlsym(RTLD_NEXT, "mmap");
  asked++;
  if (at || may != (PROT_READ | PROT_WRITE) ||
      how != (MAP_PRIVATE | MAP_ANONYMOUS) || file != -1 || from) {
    fputs("a mapping of another kind\n", stderr);
    exit(1);
  }
  if (refuses) {
    errno = ENOMEM;
    return MAP_FAILED;
  }
  void *made = real(at, n, may, how, file, from);
  if (made != MAP_FAILED) {
    held++;
    held_bytes += n;
  }
  return made;
}
int munmap(void *at, size_t n) {
  static int (*real)(void *, size_t);
  if (!real)
    *(void **)(void *)&real = dlsym(RTLD_NEXT, "munmap");
  held--;
  held_bytes -= n;
  return real(at, n);
}
#endif
/* What a process has that a library could change. */
typedef struct {
  void (*handler[65])(int);
  int flags[65];
  sigset_t blocked;
  unsigned descriptors, mappings;
  unsigned long bytes;
} State;
static void look(State *s) {
  memset(s, 0, sizeof *s);
  for (int k = 1; k < 65; k++) {
    struct sigaction a;
    if (!sigaction(k, NULL, &a)) {
      s->handler[k] = a.sa_handler;
      s->flags[k] = a.sa_flags;
    }
  }
  REQUIRE(!sigprocmask(SIG_SETMASK, NULL, &s->blocked));
#ifdef __APPLE__
  DIR *d = opendir("/dev/fd");
#else
  DIR *d = opendir("/proc/self/fd");
#endif
  REQUIRE(d);
  while (readdir(d))
    s->descriptors++;
  closedir(d);
#ifdef __APPLE__
  s->mappings = held;
  s->bytes = held_bytes;
#else
  FILE *f = fopen("/proc/self/maps", "r");
  REQUIRE(f);
  unsigned long from, to;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    REQUIRE(sscanf(line, "%lx-%lx", &from, &to) == 2);
    s->mappings++;
    s->bytes += to - from;
  }
  fclose(f);
#endif
}
static void seen(int signal) { (void)signal; }
static uint64_t slow_primes(uint64_t below) {
  uint64_t count = 0;
  for (uint64_t n = 2; n < below; n++) {
    uint64_t k = 2;
    while (k * k <= n && n % k)
      k++;
    count += k * k > n;
  }
  return count;
}
enum { THREADS = 4, TURNS = 400, KINDS = 8 };
static uint64_t known[KINDS];
static uint64_t below(unsigned kind) { return 90 + 700 * (uint64_t)kind; }
static void *many(void *unused) {
  (void)unused;
  for (unsigned k = 0; k < TURNS; k++) {
    const unsigned kind = k % KINDS;
    uint64_t count = 99;
    EryTrap t = ery_primes(below(kind), &count);
    REQUIRE(!t.code && count == known[kind]);
    uint64_t places[2];
    uint8_t status = 77;
    static const char text[] = "GET / HTTP/1.1\r\nHost: a\r\n\r\n";
    t = ery_request((const uint8_t *)text, sizeof text - 1, places, 2, &status);
    REQUIRE(t.code == 403 && t.start < t.end && status == 77);
    t = ery_primes(1048577, &count);
    REQUIRE(t.code == 405 && count == known[kind]);
  }
  return NULL;
}
int main(void) {
  REQUIRE(signal(SIGPIPE, seen) != SIG_ERR && signal(SIGXFSZ, seen) != SIG_ERR);
  for (unsigned k = 0; k < KINDS; k++)
    known[k] = slow_primes(below(k));
  many(NULL);
  static State before, after;
  look(&before);
  look(&before); /* now that the C library has what it needs for it */
  for (unsigned k = 0; k < 5; k++)
    many(NULL);
  look(&after);
  REQUIRE(!memcmp(&before, &after, sizeof before));
  pthread_t thread[THREADS];
  for (unsigned k = 0; k < THREADS; k++)
    REQUIRE(!pthread_create(&thread[k], NULL, many, NULL));
  for (unsigned k = 0; k < THREADS; k++)
    REQUIRE(!pthread_join(thread[k], NULL));
  /* The process has no more room. That is a trap, and it goes on after it. */
#ifdef __APPLE__
  REQUIRE(asked && !held && !held_bytes);
  refuses = true;
#else
  struct rlimit room;
  REQUIRE(!getrlimit(RLIMIT_AS, &room));
  const rlim_t was = room.rlim_cur;
  room.rlim_cur = 1;
  REQUIRE(!setrlimit(RLIMIT_AS, &room));
#endif
  uint64_t count = 1;
  uint32_t sum = 0;
  errno = EDOM; /* stays the caller's, also when the system refuses */
  const EryTrap t = ery_primes(100, &count),
                fine = ery_checksum((const uint8_t *)"a", 1, &sum);
  REQUIRE(errno == EDOM);
#ifdef __APPLE__
  refuses = false;
#else
  room.rlim_cur = was;
  REQUIRE(!setrlimit(RLIMIT_AS, &room));
#endif
  REQUIRE(t.code == 406 && count == 1);
  REQUIRE(!fine.code && sum == 0x00620062);
  REQUIRE(!ery_primes(100, &count).code && count == 25);
  puts("ok");
  return 0;
}
