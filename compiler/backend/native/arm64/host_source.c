/* The source of the words in kept.c, access.c and network.c: what the runtime
   for macOS on ARM64 has behind its first part, which is in runtime.c. No build
   compiles this file. It is here so that the words can be read and made again,
   with Clang for that system:

     clang -target arm64-apple-macos13 -std=gnu17 -Os -ffreestanding
   -fno-builtin -fno-jump-tables -mgeneral-regs-only -ffixed-x18 -ffixed-x24
       -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables
       -fno-optimize-sibling-calls -c

   and -DKEPT, -DKEPT -DLIBRARY, -DARGUMENTS, -DFILES or -DSOCKETS for one part.
   Another version of it may choose other words. What counts are the words that
   are there, whose digests compiler/backend/check/runtimes.c knows. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef __SIZE_TYPE__ size;
/* libSystem, as its headers for this system have it */
int *__error(void);
void *mmap(void *, size, int, int, int, long long);
int munmap(void *, size);
long read(int, void *, size);
long write(int, const void *, size);
int close(int);
int openat(int, const char *, int, ...);
int fstat(int, void *);
int sigaction(int, const void *, void *);
int clock_gettime(int, void *);
int socket(int, int, int);
int fcntl(int, int, ...);
int kqueue(void);
int accept(int, void *, void *);
int setsockopt(int, int, int, const void *, u32);
int getsockopt(int, int, int, void *, u32 *);
int bind(int, const void *, u32);
int listen(int, int);
int getsockname(int, void *, u32 *);
int connect(int, const void *, u32);
int poll(void *, u32, int);
typedef struct {
  u32 fd, cell; /* fd: its highest bit while a connection is only begun */
} Place;
typedef struct {
  u8 *arena;
  u64 bytes;
  u32 live, next, free, newest, depth, unused;
  u32 mark[64];
  u64 unused2;
  u64 frame[2];
  /* only behind an entry with arguments */
  u64 argc;
  char **argv;
  /* and only behind one with sockets */
  Place place[64];
} State;
_Static_assert(__builtin_offsetof(State, frame) == 0x130, "the first part");
_Static_assert(__builtin_offsetof(State, place) == 0x150, "its front");
register State *state __asm__("x24");
#define HELPER static inline __attribute__((always_inline))
/* A routine gives its result in x8, and C in x0. */
#define ROUTINE(name)                                                          \
  __attribute__((naked, used)) void name(void) {                               \
    __asm__("stp x29, x30, [sp, #-16]!\n"                                      \
            "bl _" #name "_body\n"                                             \
            "mov x8, x0\n"                                                     \
            "ldp x29, x30, [sp], #16\n"                                        \
            "ret");                                                            \
  }
#define BODY __attribute__((used, noinline))
#define STOP() __asm__ volatile("udf #0")
enum { EINTR = 4 };
#ifdef KEPT
/* map, with the length in x1, and unmap, with an address in x0 and a length in
   x1, in place of those of the first part, which ask the system each time. */
enum {
  ARENA = 0x410000,
  CLASSES = 5, /* from 16 KiB, the page, to 256 KiB */
  PAGE_BITS = 14,
  MOST = 16 /* mappings of the first class */
};
typedef struct {
  u64 *first[8];
  u32 count[8];
} Lists;
HELPER Lists *lists(void) { return (Lists *)(state->arena + ARENA); }
HELPER u32 class_of(u64 n) {
  const u64 pages = (n - 1) >> PAGE_BITS;
  return pages ? 64 - (u32)__builtin_clzll(pages) : 0;
}
BODY u8 *map(u64 unused, u64 n) {
  if (!state->arena)
    n = ARENA + (1 << PAGE_BITS);
  else {
    const u32 k = class_of(n);
    if (k < CLASSES) {
      u64 *const m = lists()->first[k];
      if (m) {
        lists()->first[k] = (u64 *)*m;
        lists()->count[k]--;
        /* 32 bytes at a time, which a class is a multiple of */
        for (u8 *at = (u8 *)m, *past = at + n; at < past; at += 32)
          __asm__ volatile("stp xzr, xzr, [%0]\n\tstp xzr, xzr, [%0, #16]"
                           :
                           : "r"(at)
                           : "memory");
        return (u8 *)m;
      }
      n = (u64)1 << PAGE_BITS << k;
    }
  }
#ifdef LIBRARY
  int *const error = __error(), before = *error;
#endif
  u8 *const m = mmap(0, n, 3, 0x1002, -1, 0);
#ifdef LIBRARY
  *error = before;
#endif
  return m;
}
BODY void unmap(u8 *m, u64 n) {
#ifdef LIBRARY
  int *const error = __error(), before = *error;
#define GIVEN(m, n) (void)munmap(m, n)
#else
#define GIVEN(m, n)                                                            \
  if (munmap(m, n))                                                            \
  STOP()
#endif
  if (m == state->arena) {
    for (u32 k = 0; k < CLASSES; k++)
      for (u64 *at = lists()->first[k], *next; at; at = next) {
        next = (u64 *)*at;
        GIVEN(at, (u64)1 << PAGE_BITS << k);
      }
    n = ARENA + (1 << PAGE_BITS);
  } else {
    const u32 k = class_of(n);
    if (k < CLASSES) {
      if (lists()->count[k] < (u32)MOST >> k) {
        lists()->count[k]++;
        *(u64 **)m = lists()->first[k];
        lists()->first[k] = (u64 *)m;
#ifdef LIBRARY
        *error = before;
#endif
        return;
      }
      n = (u64)1 << PAGE_BITS << k;
    }
  }
  GIVEN(m, n);
#ifdef LIBRARY
  *error = before;
#endif
}
#endif
#ifdef ARGUMENTS
HELPER u32 given(void) {
  const u32 n = (u32)state->argc;
  return n ? n - 1 : 0;
}
ROUTINE(count)
BODY u64 count_body(void) { return given(); }
ROUTINE(argument)
BODY u64 argument_body(u64 k, u8 *to, u64 room) {
  enum { ARGUMENT_BYTES = 65536 };
  if (k >= given())
    return (u64)1 << 32; /* missing */
  const char *const from = state->argv[k + 1];
  u32 n = 0;
  while (from[n])
    if (++n > ARGUMENT_BYTES)
      return (u64)3 << 32; /* large */
  if (n > room)
    return (u64)2 << 32 | n; /* small */
  for (u32 at = 0; at < n; at++)
    ((volatile u8 *)to)[at] = (u8)from[at];
  return n;
}
#endif
#ifdef FILES
/* Such a program also ignores the signal of a file that would pass its limit,
   so the write gives an answer. This is in place of `ignore`. */
BODY void quiet(void) {
  volatile u64 how[2]; /* SIG_IGN, and no mask or flag */
  how[0] = 1;
  how[1] = 0;
  sigaction(13, (const void *)how, 0);
  sigaction(25, (const void *)how, 0);
}
enum {
  /* O_NOFOLLOW, O_NONBLOCK, O_NOCTTY and O_CLOEXEC */
  TO_READ = 0x1020104,
  TO_CREATE = TO_READ | 0xa01 /* and O_WRONLY, O_CREAT and O_EXCL */
};
HELPER u64 open_name(const u8 *name, u64 n, u32 flags, int *fd) {
  u8 path[256];
  if (n - 1 > 254)
    return 4; /* invalid */
  for (u64 k = 0; k < n; k++) {
    const u8 c = name[k];
    if (!c || c == '/')
      return 4;
    ((volatile u8 *)path)[k] = c;
  }
  path[n] = 0;
  if (path[0] == '.' && (n == 1 || (n == 2 && path[1] == '.')))
    return 4;
  for (;;) {
    *fd = openat(-2, (const char *)path, (int)flags, 0666);
    if (*fd >= 0)
      return 0;
    const int e = *__error();
    if (e != EINTR)
      return e == 2              ? 1  /* missing */
             : e == 17           ? 5  /* exists */
             : e == 62 || e == 6 ? 6  /* a link or a device */
                                 : 7; /* failed */
  }
}
HELPER u64 ended(int fd, u64 what, u64 n) {
  if (close(fd) && !what)
    what = 8; /* unclosed */
  return what << 32 | n;
}
ROUTINE(read_file)
BODY u64 read_file_body(const u8 *name, u64 length, u8 *to, u64 room) {
  union {
    u64 aligned[18];
    u16 half[72];
  } status;
  int fd;
  u64 what = open_name(name, length, TO_READ, &fd), n = 0;
  if (what)
    return what << 32;
  if (fstat(fd, &status))
    what = 7;
  else if ((status.half[2] & 0xf000) != 0x8000)
    what = 6;
  while (!what) {
    u8 past; /* with no room left, whether there was more */
    const u64 left = room - n;
    const long got = read(fd, left ? to + n : &past, left ? left : 1);
    if (!got)
      break;
    if (got < 0) {
      if (*__error() != EINTR)
        what = 7;
    } else if (!left)
      what = 2;
    else
      n += (u64)got;
  }
  return ended(fd, what, n);
}
ROUTINE(create_file)
BODY u64 create_file_body(const u8 *name, u64 length, const u8 *from, u64 all) {
  int fd;
  u64 what = open_name(name, length, TO_CREATE, &fd), n = 0;
  if (what)
    return what << 32;
  while (!what && n < all) {
    const long put = write(fd, from + n, all - n);
    if (put > 0)
      n += (u64)put;
    else if (!put || *__error() != EINTR)
      what = 7;
  }
  return ended(fd, what, n);
}
#endif
#ifdef SOCKETS
enum {
  PLACES = 64,
  BEGUN = 0x7fffffff, /* what is left of a descriptor without that mark */
  AGAIN = 1,
  CLOSED,
  EXPIRED,
  REFUSED,
  IN_USE,
  EXHAUSTED,
  FAILED,
  MISSING,
  BUSY,
  INVALID
};
#define SAY(what) ((u64)(what) << 32)
/* The number of the byte that n bytes begin with, and 1 more, or 0 if it is not
   in the block of a buffer. */
HELPER u32 number(const u8 *cell, u64 n) {
  const u64 at = (u64)cell - (u64)state->arena - 0x10000;
  return n && at < 0x400000 ? (u32)at + 1 : 0;
}
HELPER Place *find(u32 cell) {
  for (u32 k = 0; k < PLACES; k++)
    if (state->place[k].cell == cell)
      return &state->place[k];
  return 0;
}
HELPER u64 taken(const u8 *cell, u64 n, Place **p) {
  const u32 k = number(cell, n);
  if (!k)
    return SAY(INVALID);
  return (*p = find(k)) ? 0 : SAY(MISSING);
}
HELPER u64 vacant(const u8 *cell, u64 n, Place **p) {
  const u32 k = number(cell, n);
  if (!k)
    return SAY(INVALID);
  if (find(k))
    return SAY(BUSY);
  return (*p = find(0)) ? 0 : SAY(EXHAUSTED);
}
/* The outcome of an error, by its number on this system. One that leaves no
   socket behind never says that one may ask again. */
static __attribute__((noinline)) u64 failure(int e, int leaves) {
  if (e == 35 || e == 36 || e == 37 || e == 53)
    return SAY(leaves ? AGAIN : FAILED);
  return SAY(e == 32 || e == 54                         ? CLOSED
             : e == 60                                  ? EXPIRED
             : e == 61                                  ? REFUSED
             : e == 48                                  ? IN_USE
             : e == 12 || e == 23 || e == 24 || e == 55 ? EXHAUSTED
                                                        : FAILED);
}
static __attribute__((noinline)) u64 undone(int fd, int e) {
  close(fd);
  return failure(e, 0);
}
/* Whether a new descriptor is closed on exec and never waits. */
HELPER int prepared(int fd) { return !fcntl(fd, 2, 1) && !fcntl(fd, 4, 4); }
ROUTINE(clock)
BODY u64 clock_body(void) {
  u64 t[2] = {0, 0};
  clock_gettime(6, t);
  return t[0] * 1000000000 + t[1];
}
/* Asks for `count` sockets until the deadline, and gives an outcome with the
   number of answers. */
typedef struct {
  int fd;
  u16 wants, has;
} Ask;
static __attribute__((noinline)) u64 waited(Ask *ask, u32 count, u64 deadline) {
  enum { STEP = 1000000 };
  for (;;) {
    const u64 now = clock_body(), left = deadline > now ? deadline - now : 0,
              steps = left / 1000000 + (left % 1000000 != 0);
    const int n = poll(ask, count, steps < STEP ? (int)steps : STEP);
    if (n > 0)
      return (u64)n;
    if (n) {
      const int e = *__error();
      if (e != EINTR)
        return failure(e, 1);
    } else if (steps < STEP)
      return SAY(EXPIRED);
  }
}
static __attribute__((noinline)) int opened(void) {
  const int fd = socket(2, 1, 0);
  if (fd >= 0 && !prepared(fd)) {
    int *const error = __error(), e = *error;
    close(fd);
    *error = e;
    return -1;
  }
  return fd;
}
/* A sockaddr_in as this system has it: its length, AF_INET, and the port and
   the address with the highest byte first. */
#define NAMED(endpoint)                                                        \
  {                                                                            \
    0x0210 | (u64)__builtin_bswap16((u16)(endpoint)) << 16 |                   \
        (u64)__builtin_bswap32((u32)((endpoint) >> 16)) << 32,                 \
        0                                                                      \
  }
ROUTINE(listener)
BODY u64 listener_body(u64 endpoint, const u8 *cell, u64 n) {
  Place *p;
  if (endpoint >> 48)
    return SAY(INVALID);
  const u64 no = vacant(cell, n, &p);
  if (no)
    return no;
  u64 name[2] = NAMED(endpoint);
  const int fd = opened(), yes = 1;
  if (fd < 0)
    return failure(*__error(), 0);
  u32 length = sizeof name;
  if (setsockopt(fd, 0xffff, 4, &yes, sizeof yes) ||
      bind(fd, name, sizeof name) || listen(fd, 128) ||
      getsockname(fd, name, &length))
    return undone(fd, *__error());
  *p = (Place){(u32)fd, number(cell, n)};
  return __builtin_bswap16((u16)(name[0] >> 16));
}
/* Asks after a connection as it begins one. A second connect says that there is
   one after a refusal too, so the socket is asked once it can be written. */
ROUTINE(connector)
BODY u64 connector_body(u64 endpoint, const u8 *cell, u64 n) {
  Place *p;
  const u32 k = number(cell, n);
  if (!k || endpoint >> 48)
    return SAY(INVALID);
  int fd, e = 0;
  if ((p = find(k))) {
    if (p->fd <= BEGUN)
      return SAY(BUSY);
    fd = (int)(p->fd & BEGUN);
    Ask ask = {fd, 4, 0};
    u32 length = sizeof e;
    if (poll(&ask, 1, 0) < 1)
      return SAY(AGAIN);
    if (getsockopt(fd, 0xffff, 0x1007, &e, &length))
      e = *__error();
  } else {
    if (!(p = find(0)))
      return SAY(EXHAUSTED);
    const u64 name[2] = NAMED(endpoint);
    fd = opened();
    if (fd < 0)
      return failure(*__error(), 0);
    if (connect(fd, name, sizeof name))
      e = *__error();
  }
  if (e && e != 56) {
    if (e == 36 || e == 37 || e == EINTR) {
      *p = (Place){(u32)fd | ~(u32)BEGUN, k};
      return SAY(AGAIN);
    }
    *p = (Place){0, 0};
    return undone(fd, e);
  }
  *p = (Place){(u32)fd, k};
  return 0;
}
/* Every place whose byte is in the slice and asks for something. */
ROUTINE(waiter)
BODY u64 waiter_body(u64 deadline, u8 *cells, u64 n) {
  Ask ask[PLACES];
  u8 *byte[PLACES];
  u32 count = 0;
  const u32 first = number(cells, n);
  if (!first)
    return SAY(INVALID);
  for (u32 k = 0; k < PLACES; k++) {
    const Place *const p = &state->place[k];
    if (!p->cell || p->cell < first || p->cell - first >= n)
      continue;
    u8 *const at = cells + (p->cell - first);
    const u32 wants = *at & 3;
    if (!wants)
      continue;
    ask[count] =
        (Ask){(int)(p->fd & BEGUN), (u16)((wants & 1) | (wants & 2) << 1), 0};
    byte[count++] = at;
  }
  if (!count)
    return SAY(MISSING);
  const u64 said = waited(ask, count, deadline);
  if (!(said >> 32) || said >> 32 == EXPIRED)
    for (u32 k = 0; k < count; k++) {
      const u32 has = said >> 32          ? 0
                      : ask[k].has & 0x38 ? ask[k].wants
                                          : ask[k].has;
      *(volatile u8 *)byte[k] = (u8)((has & 1) | (has & 4) >> 1);
    }
  return said;
}
static __attribute__((noinline)) u64 one(u64 deadline, const u8 *cell, u64 n,
                                         u32 wants) {
  Place *p;
  const u64 no = taken(cell, n, &p);
  if (no)
    return no;
  Ask ask = {(int)(p->fd & BEGUN), (u16)wants, 0};
  return waited(&ask, 1, deadline) >> 32 << 32;
}
ROUTINE(readable)
BODY u64 readable_body(u64 deadline, const u8 *cell, u64 n) {
  return one(deadline, cell, n, 1);
}
ROUTINE(writable)
BODY u64 writable_body(u64 deadline, const u8 *cell, u64 n) {
  return one(deadline, cell, n, 4);
}
/* The system drops a connection that accept has no descriptor for, so whether
   there is one is asked before. */
ROUTINE(acceptor)
BODY u64 acceptor_body(const u8 *from, u64 length, const u8 *cell, u64 n) {
  Place *l, *p;
  u64 no = taken(from, length, &l);
  if (no || (no = vacant(cell, n, &p)))
    return no;
  int fd = kqueue();
  if (fd < 0 || close(fd))
    return failure(*__error(), 1);
  do
    fd = accept((int)(l->fd & BEGUN), 0, 0);
  while (fd < 0 && *__error() == EINTR);
  if (fd < 0)
    return failure(*__error(), 1);
  if (!prepared(fd))
    return undone(fd, *__error());
  *p = (Place){(u32)fd, number(cell, n)};
  return 0;
}
static __attribute__((noinline)) u64 moved(const u8 *cell, u64 length, u8 *b,
                                           u64 n, int out) {
  Place *p;
  const u64 no = taken(cell, length, &p);
  if (no || !n)
    return no;
  for (;;) {
    const int fd = (int)(p->fd & BEGUN);
    const long k = out ? write(fd, b, n) : read(fd, b, n);
    if (k >= 0)
      return (u64)k;
    const int e = *__error();
    if (e != EINTR)
      return failure(e, 1);
  }
}
ROUTINE(receive)
BODY u64 receive_body(const u8 *cell, u64 length, u8 *to, u64 n) {
  return moved(cell, length, to, n, 0);
}
ROUTINE(send)
BODY u64 send_body(const u8 *cell, u64 length, u8 *from, u64 n) {
  return moved(cell, length, from, n, 1);
}
static __attribute__((noinline)) int shut(Place *p) {
  const int fd = (int)(p->fd & BEGUN);
  *p = (Place){0, 0};
  return close(fd);
}
ROUTINE(closer)
BODY u64 closer_body(const u8 *cell, u64 n) {
  Place *p;
  const u64 no = taken(cell, n, &p);
  return no ? no : shut(p) ? SAY(FAILED) : 0;
}
/* drop: closes every socket of the buffer and goes on in the first part. */
__attribute__((naked, used)) void drop(void) {
  __asm__("stp x29, x30, [sp, #-32]!\n"
          "str x0, [sp, #16]\n"
          "bl _shut_all\n"
          "ldr x0, [sp, #16]\n"
          "ldp x29, x30, [sp], #32\n"
          "b _first_drop");
}
BODY void shut_all(const u8 *buffer) {
  const u32 first = number(buffer, 1);
  if (first)
    for (u32 k = 0; k < PLACES; k++)
      if (state->place[k].cell && state->place[k].cell - first < 1024)
        shut(&state->place[k]);
}
#endif
