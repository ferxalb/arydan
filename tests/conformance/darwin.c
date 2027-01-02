/* What stands between a runtime and libSystem. Each adapter is found by where
   the runtime for Linux enters the kernel, and called with the registers of
   that kernel. A system made up here takes its calls: it looks at the
   arguments, at the stack, and answers with each result and each error there
   is, so nothing depends on what the host would do. For Linux and macOS on
   x86-64, and elsewhere there is nothing to run. */
#define _GNU_SOURCE
#include "../native_host.h"
#include <stdio.h>
#if !RUNS_NATIVE
int main(void) {
  puts("darwin: not run on this host");
  return 0;
}
#else
#include "backend/native/native.h"
#include "unkept.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
static unsigned step;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d, step %u: %s\n", __LINE__, step, #x);    \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

/* The system. Each call is noted, and gets the next of the answers. */
enum { CALLS = 512 };
typedef struct {
  unsigned external;
  uint64_t a[6];
} Call;
static Call calls[CALLS];
static unsigned ncalls;
static struct {
  int64_t result;
  int error;
} answers[CALLS];
static int fake_errno;
/* Every function is entered with the stack at a multiple of 16, which leaves
   its frame at one too. */
#define ALIGNED() REQUIRE(!((uintptr_t)__builtin_frame_address(0) % 16))
static int64_t note(unsigned external, uint64_t a, uint64_t b, uint64_t c,
                    uint64_t d, uint64_t e, uint64_t f) {
  REQUIRE(ncalls < CALLS);
  calls[ncalls] = (Call){external, {a, b, c, d, e, f}};
  if (answers[ncalls].error)
    fake_errno = answers[ncalls].error;
  return answers[ncalls++].result;
}
#define P(x) ((uint64_t)(uintptr_t)(x))
#define N(x) ((uint64_t)(int64_t)(x))
static int64_t fake_read(int d, void *b, size_t n) {
  ALIGNED();
  return note(EXTERNAL_READ, N(d), P(b), n, 0, 0, 0);
}
static int64_t fake_write(int d, const void *b, size_t n) {
  ALIGNED();
  return note(EXTERNAL_WRITE, N(d), P(b), n, 0, 0, 0);
}
static void model_close(int d);
static int fake_close(int d) {
  ALIGNED();
  model_close(d);
  return (int)note(EXTERNAL_CLOSE, N(d), 0, 0, 0, 0, 0);
}
static int *fake_error(void) {
  ALIGNED();
  return &fake_errno;
}
static int fake_sigaction(int s, const void *a, void *b) {
  ALIGNED();
  return (int)note(EXTERNAL_SIGACTION, N(s), P(a), P(b), 0, 0, 0);
}
static void *fake_mmap(void *at, size_t n, int may, int how, int d,
                       int64_t from) {
  ALIGNED();
  return (void *)(uintptr_t)note(EXTERNAL_MMAP, P(at), n, N(may), N(how), N(d),
                                 (uint64_t)from);
}
static int fake_munmap(void *at, size_t n) {
  ALIGNED();
  return (int)note(EXTERNAL_MUNMAP, P(at), n, 0, 0, 0, 0);
}
static int fake_openat(int d, const char *name, int how, ...) {
  ALIGNED();
  va_list args;
  va_start(args, how);
  const int mode = va_arg(args, int);
  va_end(args);
  return (int)note(EXTERNAL_OPENAT, N(d), P(name), N(how), N(mode), 0, 0);
}
static int fake_fstat(int d, unsigned char *s) {
  ALIGNED();
  /* struct stat of macOS with 64-bit inodes: a device, then the mode. */
  memset(s, 0xa5, 144);
  s[4] = 0xa4;
  s[5] = 0x81;
  return (int)note(EXTERNAL_FSTAT, N(d), P(s), 0, 0, 0, 0);
}
static int fake_clock(int which, void *t) {
  ALIGNED();
  return (int)note(EXTERNAL_CLOCK, N(which), P(t), 0, 0, 0, 0);
}
static int fake_fcntl(int d, int what, ...) {
  ALIGNED();
  va_list args;
  va_start(args, what);
  const int with = va_arg(args, int);
  va_end(args);
  return (int)note(EXTERNAL_FCNTL, N(d), N(what), N(with), 0, 0, 0);
}
static int fake_socket(int family, int kind, int protocol) {
  ALIGNED();
  return (int)note(EXTERNAL_SOCKET, N(family), N(kind), N(protocol), 0, 0, 0);
}
static int fake_accept(int d, void *a, void *n) {
  ALIGNED();
  return (int)note(EXTERNAL_ACCEPT, N(d), P(a), P(n), 0, 0, 0);
}
static int fake_setsockopt(int d, int level, int name, const void *v,
                           uint32_t n) {
  ALIGNED();
  return (int)note(EXTERNAL_SETSOCKOPT, N(d), N(level), N(name), P(v), n, 0);
}
static int fake_bind(int d, const void *a, uint32_t n) {
  ALIGNED();
  return (int)note(EXTERNAL_BIND, N(d), P(a), n, 0, 0, 0);
}
static int fake_listen(int d, int n) {
  ALIGNED();
  return (int)note(EXTERNAL_LISTEN, N(d), N(n), 0, 0, 0, 0);
}
static int fake_getsockname(int d, void *a, uint32_t *n) {
  ALIGNED();
  return (int)note(EXTERNAL_GETSOCKNAME, N(d), P(a), P(n), 0, 0, 0);
}
static int fake_connect(int d, const void *a, uint32_t n) {
  ALIGNED();
  return (int)note(EXTERNAL_CONNECT, N(d), P(a), n, 0, 0, 0);
}
/* While `modelled`, readiness is that of the system further down. */
static bool modelled;
static unsigned polls;
static int asked_descriptor, asked_events;
static int model_poll(unsigned char *list, uint32_t n);
static int fake_poll(unsigned char *list, uint32_t n, int ms) {
  ALIGNED();
  if (modelled) {
    polls++;
    return model_poll(list, n);
  }
  asked_descriptor = 0;
  if (list) {
    memcpy(&asked_descriptor, list, 4);
    asked_events = list[4] | list[5] << 8;
  }
  return (int)note(EXTERNAL_POLL, P(list), n, N(ms), 0, 0, 0);
}
static int socket_error;
static int fake_getsockopt(int d, int level, int name, void *v, uint32_t *n) {
  ALIGNED();
  REQUIRE(*n == 4);
  memcpy(v, &socket_error, 4);
  return (int)note(EXTERNAL_GETSOCKOPT, N(d), N(level), N(name), 0, 0, 0);
}
static int fake_kqueue(void) {
  ALIGNED();
  return (int)note(EXTERNAL_KQUEUE, 0, 0, 0, 0, 0, 0);
}
typedef struct {
  uint64_t ident;
  int16_t filter;
  uint16_t flags;
  uint32_t more;
  int64_t data;
  uint64_t with;
} Event;
_Static_assert(sizeof(Event) == 32, "struct kevent of macOS");
static int model_kevent(const Event *change, int n, Event *to, int room);
static int64_t waited[2];
static int fake_kevent(int q, const Event *change, int n, Event *to, int room,
                       const int64_t *time) {
  ALIGNED();
  memcpy(waited, time, sizeof waited);
  const int64_t is = note(EXTERNAL_KEVENT, N(q), N(n), N(room), 0, 0, 0);
  return is ? (int)is : model_kevent(change, n, to, room);
}
static void fake_exit(int status) {
  ALIGNED();
  (void)status;
  exit(1);
}
typedef void (*Any)(void);
static const Any fakes[EXTERNALS] = {
    [EXTERNAL_READ] = (Any)fake_read,
    [EXTERNAL_WRITE] = (Any)fake_write,
    [EXTERNAL_CLOSE] = (Any)fake_close,
    [EXTERNAL_EXIT] = (Any)fake_exit,
    [EXTERNAL_ERRNO] = (Any)fake_error,
    [EXTERNAL_SIGACTION] = (Any)fake_sigaction,
    [EXTERNAL_MMAP] = (Any)fake_mmap,
    [EXTERNAL_MUNMAP] = (Any)fake_munmap,
    [EXTERNAL_OPENAT] = (Any)fake_openat,
    [EXTERNAL_FSTAT] = (Any)fake_fstat,
    [EXTERNAL_CLOCK] = (Any)fake_clock,
    [EXTERNAL_FCNTL] = (Any)fake_fcntl,
    [EXTERNAL_SOCKET] = (Any)fake_socket,
    [EXTERNAL_ACCEPT] = (Any)fake_accept,
    [EXTERNAL_SETSOCKOPT] = (Any)fake_setsockopt,
    [EXTERNAL_BIND] = (Any)fake_bind,
    [EXTERNAL_LISTEN] = (Any)fake_listen,
    [EXTERNAL_GETSOCKNAME] = (Any)fake_getsockname,
    [EXTERNAL_CONNECT] = (Any)fake_connect,
    [EXTERNAL_POLL] = (Any)fake_poll,
    [EXTERNAL_GETSOCKOPT] = (Any)fake_getsockopt,
    [EXTERNAL_KQUEUE] = (Any)fake_kqueue,
    [EXTERNAL_KEVENT] = (Any)fake_kevent};

/* Calls an adapter: rdi, rsi, rdx, r10, r8 and r9 from `in`. `out` gets rax,
   those six, and whether rbx, rbp, r12 to r15 and rsp are what they were. r15
   has the state of the runtime, whose last word leads to that of the queue. */
enum { STATE = 0x330, QUEUE = 528 };
extern uint64_t state[STATE / 8] ASM_NAME(darwin_state);
uint64_t state[STATE / 8];
static uint64_t first[2 + QUEUE / 8 + 1];
void darwin_enter(const void *adapter, const uint64_t in[6], uint64_t out[8])
    ASM_NAME(darwin_enter);
__asm__(ASM_FUNCTION(
    darwin_enter) "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush "
                  "%r15\n"
                  "push %rdx\nmov %rdi,%rax\nmov %rsi,%r11\n"
                  "mov $0x1111,%ebx\nmov $0x2222,%ebp\nmov $0x3333,%r12d\n"
                  "mov $0x4444,%r13d\nmov %rsp,%r14\nlea "
                  "darwin_state(%rip),%r15\n"
                  "mov (%r11),%rdi\nmov 8(%r11),%rsi\nmov 16(%r11),%rdx\n"
                  "mov 24(%r11),%r10\nmov 32(%r11),%r8\nmov 40(%r11),%r9\n"
                  "call *%rax\n"
                  "xor $0x1111,%rbx\nxor $0x2222,%rbp\nxor $0x3333,%r12\n"
                  "xor $0x4444,%r13\nxor %rsp,%r14\n"
                  "lea darwin_state(%rip),%rcx\nxor %rcx,%r15\n"
                  "or %rbp,%rbx\nor %r12,%rbx\nor %r13,%rbx\nor %r14,%rbx\nor "
                  "%r15,%rbx\n"
                  "pop %rcx\n"
                  "mov %rax,(%rcx)\nmov %rdi,8(%rcx)\nmov %rsi,16(%rcx)\n"
                  "mov %rdx,24(%rcx)\nmov %r10,32(%rcx)\nmov %r8,40(%rcx)\n"
                  "mov %r9,48(%rcx)\nmov %rbx,56(%rcx)\n"
                  "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop "
                  "%rbx\nret\n" ASM_END(darwin_enter));

/* The adapters by the number of the call in Linux. A read and the transfer of
   a socket have no number at their place, and get one here. */
enum { MOST = 300, INPUT = 0, MOVED = 299 };
static const unsigned char *adapter[MOST];
static unsigned places;
static uint32_t get(const unsigned char *at) {
  return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
         (uint32_t)at[3] << 24;
}
/* Both forms of the largest runtime. They may differ only where the one enters
   the kernel and where the arguments of the process are. */
static void find(void) {
  enum { ROOM = 1 << 16, THROUGH = 14, BEFORE = 9 };
  Code l = {0}, d = {0};
  uint32_t entry, routine[ROUTINES];
  const Needs all = {.files = true, .network = true, .mode = MODE_APPLICATION};
  REQUIRE(x64_runtime(&l, all, OS_LINUX, 0, &entry, routine) &&
          x64_runtime(&d, all, OS_MACOS, 0, &entry, routine));
  Kept last;
  size_t whole = l.size;
  REQUIRE(unkept(l.text, &whole, &last));
  l.size = (uint32_t)whole;
  unsigned char *code = mmap(NULL, ROOM, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(code != MAP_FAILED);
  uint32_t jump = (d.size + 15) / 16 * 16;
  REQUIRE(jump + d.nlinks * THROUGH <= ROOM);
  memcpy(code, d.text, d.size);
  for (uint32_t k = 0; k < d.nlinks; k++, jump += THROUGH) {
    const uint32_t is = LINK_EXTERNAL(0) - d.links[k].target,
                   away = jump - d.links[k].at - 4;
    if (is >= EXTERNALS)
      continue;
    REQUIRE(fakes[is]);
    memcpy(code + d.links[k].at, &away, 4);
    memcpy(code + jump, "\xff\x25\0\0\0\0", 6);
    memcpy(code + jump + 6, &fakes[is], 8);
  }
  REQUIRE(!mprotect(code, ROOM, PROT_READ | PROT_EXEC));
  /* push $66, pop %rcx, push $0, loop, push %rsi, %rdi */
  REQUIRE(!memcmp(d.text, "\x6a\x42\x59\x6a\0\xe2\xfc\x56\x57", BEFORE));
  const unsigned char *a = l.text, *b = d.text + BEFORE;
  for (uint32_t at = 0; at < l.size;) {
    if (a[at] == b[at]) {
      at++;
      continue;
    }
    REQUIRE(b[at] == 0xe8);
    const unsigned char *to = code + BEFORE + at + 5 + (int32_t)get(b + at + 1);
    REQUIRE(to >= code + BEFORE + l.size && to < code + d.size);
    unsigned number, n;
    if (a[at] == 0xb8 && a[at + 5] == 0x0f && a[at + 6] == 0x05) {
      number = get(a + at + 1);
      n = 7;
    } else if (!memcmp(a + at, "\x31\xc0\x0f\x05\x48\x83\xf8\xfc\x74", 9)) {
      REQUIRE(a[at + 9] == 0xf6); /* back to the first of these bytes */
      number = INPUT;
      n = 10;
    } else if (!memcmp(a + at, "\x44\x89\xd0\x0f\x05", 5)) {
      number = MOVED;
      n = 5;
    } else {
      REQUIRE(!memcmp(a + at, "\x4d\x8b\x44\xf8\x10", 5));
      at += 5;
      continue;
    }
    for (unsigned k = 5; k < n; k++)
      REQUIRE(b[at + k] == 0x90);
    REQUIRE(number < MOST && (!adapter[number] || adapter[number] == to));
    adapter[number] = to;
    places++;
    at += n;
  }
  /* The first stack pointer is where the runtime itself puts it, mov %rdx to
     a word of its state, and no other word of that is an address. */
  uint32_t at = 0;
  while (at + 7 < l.size && memcmp(l.text + at, "\x49\x89\x97", 3))
    at++;
  const uint32_t kept = get(l.text + at + 3);
  REQUIRE(at + 7 < l.size && kept % 8 == 0 && kept < STATE);
  for (unsigned k = 0; k < STATE / 8; k++)
    state[k] = UINT64_C(0x8000000000000000) + k;
  state[kept / 8] = P(first);
  free(l.text), free(l.links), free(d.text), free(d.links);
}

/* One call, with what the runtime relies on. */
static uint64_t in[6];
static int64_t enter(unsigned number) {
  uint64_t out[8];
  step++;
  ncalls = 0;
  fake_errno = 77;
  REQUIRE(adapter[number]);
  darwin_enter(adapter[number], in, out);
  REQUIRE(!memcmp(out + 1, in, sizeof in) && !out[7]);
  memset(answers, 0, sizeof answers);
  return (int64_t)out[0];
}
static void answer(unsigned k, int64_t result, int error) {
  answers[k].result = result;
  answers[k].error = error;
}
static bool was(unsigned k, unsigned external, uint64_t a, uint64_t b,
                uint64_t c) {
  return k < ncalls && calls[k].external == external && calls[k].a[0] == a &&
         calls[k].a[1] == b && calls[k].a[2] == c;
}
/* The numbers of macOS and of Linux for the errors that a runtime tells apart,
   and for the others that it may show. Everything else is 5. */
static const struct {
  int here, there;
} same[] = {{2, 2},    {4, 4},    {6, 6},    {12, 12},  {17, 17},
            {23, 23},  {24, 24},  {32, 32},  {35, 11},  {36, 115},
            {37, 114}, {48, 98},  {53, 103}, {54, 104}, {55, 105},
            {56, 106}, {60, 110}, {61, 111}, {62, 40}};
static int64_t linux_(int error) {
  for (unsigned k = 0; k < sizeof same / sizeof *same; k++)
    if (same[k].here == error)
      return -same[k].there;
  return -5;
}
enum { ERRORS = 110 };
/* A call that is one call of the system: its result, and each error. */
static void single(unsigned number, unsigned external, int64_t result) {
  answer(0, result, 0);
  REQUIRE(enter(number) == result && ncalls == 1 &&
          calls[0].external == external);
  for (int e = 1; e < ERRORS; e++) {
    if (number == INPUT && e == 4)
      continue;
    answer(0, -1, e);
    REQUIRE(enter(number) == linux_(e) && ncalls == 1);
  }
}
static void set(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e,
                uint64_t f) {
  in[0] = a, in[1] = b, in[2] = c, in[3] = d, in[4] = e, in[5] = f;
}
static unsigned char memory[256];
static void files(void) {
  const uint64_t m = P(memory);
  set(1, m, 1000, 7, 8, 9);
  single(1, EXTERNAL_WRITE, 1000);
  REQUIRE(was(0, EXTERNAL_WRITE, 1, m, 1000));
  answer(0, INT64_C(1) << 32 | 5, 0); /* a count has 64 bits */
  REQUIRE(enter(1) == (INT64_C(1) << 32 | 5));
  set(0, m, 1000, 7, 8, 9);
  single(INPUT, EXTERNAL_READ, 0);
  single(INPUT, EXTERNAL_READ, 999);
  /* A signal repeats it, with the same arguments. */
  answer(0, -1, 4);
  answer(1, -1, 4);
  answer(2, 12, 0);
  REQUIRE(enter(INPUT) == 12 && ncalls == 3);
  for (unsigned k = 0; k < 3; k++)
    REQUIRE(was(k, EXTERNAL_READ, 0, m, 1000));
  answer(0, -1, 4);
  answer(1, -1, 21);
  REQUIRE(enter(INPUT) == -5 && ncalls == 2);
  set(5, m, 0, 7, 8, 9);
  single(3, EXTERNAL_CLOSE, 0);
  /* Files are opened relative to where the process is, never through a link,
     never waiting, never as a terminal, and closed in a child. */
  enum { SHUT = 0x1000000, NO_TERMINAL = 0x20000, NO_LINK = 0x100, NOW = 4 };
  set(N(-100), m, 0, 0644, 8, 9);
  single(257, EXTERNAL_OPENAT, 3);
  REQUIRE(
      was(0, EXTERNAL_OPENAT, N(-2), m, SHUT | NO_TERMINAL | NO_LINK | NOW));
  set(N(-100), m, 0xa0941, 0666, 8, 9); /* and made, or not at all */
  single(257, EXTERNAL_OPENAT, 3);
  REQUIRE(was(0, EXTERNAL_OPENAT, N(-2), m,
              SHUT | NO_TERMINAL | NO_LINK | NOW | 0x200 | 0x800 | 1) &&
          calls[0].a[3] == 0666);
  set(3, m, 0, 7, 8, 9);
  single(5, EXTERNAL_FSTAT, 0);
  answer(0, 0, 0);
  REQUIRE(!enter(5) && get(memory + 24) == 0100644);
}
static void process(void) {
  const uint64_t m = P(memory);
  set(13, m, 0, 8, 8, 9);
  single(13, EXTERNAL_SIGACTION, 0);
  REQUIRE(was(0, EXTERNAL_SIGACTION, 13, m, 0));
  set(1, m, 0, 7, 8, 9);
  single(228, EXTERNAL_CLOCK, 0);
  REQUIRE(was(0, EXTERNAL_CLOCK, 6, m, 0)); /* the one that never goes back */
}
/* The mappings that are kept, against a list of its own for each class. What
   the system is asked for, in which order and size, and what a buffer holds
   when it is handed out are known before each step. The first word of the state
   is the address of the arena, as the runtime has it. */
enum { CLASSES = 7, KEPT = 256 << 10, ARENA = 0x410000, BEHIND = 4096 };
static unsigned char *kept[CLASSES][64];
static unsigned held[CLASSES], reused, given_back;
static unsigned class_of(uint64_t n) {
  unsigned c = 0;
  while (c < CLASSES && n > UINT64_C(4096) << c)
    c++;
  return c;
}
static uint64_t room_of(uint64_t n) {
  const unsigned c = class_of(n);
  return c < CLASSES ? UINT64_C(4096) << c : n;
}
/* `fresh` is what the system answers, or NULL if it refuses. */
static unsigned char *ask(uint64_t n, unsigned char *fresh) {
  const unsigned c = class_of(n);
  set(0, n, 3, 0x22, N(-1), 0);
  if (c < CLASSES && held[c]) {
    unsigned char *want = kept[c][--held[c]];
    REQUIRE(enter(9) == (int64_t)P(want) && !ncalls && fake_errno == 77);
    for (uint64_t k = 0; k < n; k++)
      REQUIRE(!want[k]);
    reused++;
    return want;
  }
  answer(0, fresh ? (int64_t)P(fresh) : -1, 12);
  const int64_t is = enter(9);
  REQUIRE(ncalls == 1 && was(0, EXTERNAL_MMAP, 0, room_of(n), 3) &&
          calls[0].a[3] == 0x1002 && fake_errno == 77 &&
          (fresh ? is == (int64_t)P(fresh) : is < 0));
  return fresh;
}
static void give(unsigned char *at, uint64_t n) {
  const unsigned c = class_of(n);
  memset(at, 0xa5, n);
  set(P(at), n, 3, 7, 8, 9);
  if (c < CLASSES && (uint64_t)held[c] * room_of(n) < KEPT) {
    REQUIRE(!enter(11) && !ncalls && fake_errno == 77);
    kept[c][held[c]++] = at;
    return;
  }
  answer(0, 0, 22);
  REQUIRE(!enter(11) && ncalls == 1 && fake_errno == 77 &&
          was(0, EXTERNAL_MUNMAP, P(at), room_of(n), 0));
  given_back++;
}
/* The arena goes last, after everything that is kept. `fails` is the call that
   the system refuses, which is told only when all are made. */
static void end(unsigned char *arena, unsigned fails) {
  unsigned n = 0;
  for (unsigned c = 0; c < CLASSES; c++)
    n += held[c];
  if (fails <= n)
    answer(fails, -1, 22);
  set(P(arena), ARENA, 3, 7, 8, 9);
  const int64_t is = enter(11);
  REQUIRE((fails <= n ? is < 0 : !is) && ncalls == n + 1 && fake_errno == 77);
  n = 0;
  for (unsigned c = 0; c < CLASSES; c++)
    while (held[c])
      REQUIRE(was(n++, EXTERNAL_MUNMAP, P(kept[c][--held[c]]),
                  UINT64_C(4096) << c, 0));
  REQUIRE(was(n, EXTERNAL_MUNMAP, P(arena), ARENA + BEHIND, 0));
  memset(arena + ARENA, 0, BEHIND); /* as a new one is */
}
static void mappings(void) {
  enum { LIVE = 80, PLACE = 1 << 20 };
  const uint64_t first_word = state[0];
  unsigned char *arena = mmap(NULL, ARENA + BEHIND, PROT_READ | PROT_WRITE,
                              MAP_PRIVATE | MAP_ANONYMOUS, -1, 0),
                *room = mmap(NULL, (size_t)2 * LIVE * PLACE,
                             PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(arena != MAP_FAILED && room != MAP_FAILED);
  /* The first one is the arena, with the page of the lists. */
  state[0] = 0;
  set(0, ARENA, 3, 0x22, N(-1), 0);
  answer(0, -1, 12);
  REQUIRE(enter(9) < 0 && fake_errno == 77);
  answer(0, (int64_t)P(arena), 0);
  REQUIRE(enter(9) == (int64_t)P(arena) && ncalls == 1 &&
          was(0, EXTERNAL_MMAP, 0, ARENA + BEHIND, 3));
  state[0] = P(arena);
  /* Both sides of each class, one more than it keeps, and all of them back. */
  for (unsigned c = 0; c <= CLASSES; c++)
    for (unsigned side = 0; side < 3; side++) {
      const uint64_t most = UINT64_C(4096) << (c < CLASSES ? c : CLASSES - 1),
                     n = side == 0   ? most
                         : side == 1 ? most + 1
                         : c         ? most / 2 + 1
                                     : 1040;
      const unsigned many = 65;
      unsigned char *at[65];
      for (unsigned k = 0; k < many; k++)
        at[k] = ask(n, room + (size_t)k * PLACE);
      ask(ARENA, NULL); /* a buffer as long as the arena is not the arena */
      for (unsigned k = 0; k < many; k++)
        give(at[k], n);
      end(arena, side == 2 ? held[class_of(n) % CLASSES] / 2 : UINT32_MAX);
    }
  /* Any order. A place is in use from the answer of the system until that gets
     it back. */
  static uint64_t length[2 * LIVE];
  static unsigned char *at[2 * LIVE];
  uint64_t seed = 1;
  for (unsigned turn = 0; turn < 20000; turn++) {
    seed = seed * UINT64_C(6364136223846793005) + 1442695040888963407;
    const unsigned k = (unsigned)(seed >> 40) % LIVE;
    if (turn % 4000 == 3999) {
      for (unsigned j = 0; j < LIVE; j++)
        if (at[j])
          give(at[j], length[j]), at[j] = NULL;
      end(arena, turn / 4000);
    } else if (at[k]) {
      give(at[k], length[k]);
      at[k] = NULL;
    } else {
      const uint64_t n = 1040 + (seed >> 20) % (UINT64_C(1024)
                                                << (seed >> 50) % 10);
      /* a place that is neither live nor kept */
      unsigned free_ = 0;
      for (bool used = true; used; free_ += used) {
        used = false;
        const unsigned char *p = room + (size_t)free_ * PLACE;
        for (unsigned j = 0; j < LIVE; j++)
          used |= at[j] == p;
        for (unsigned c = 0; c < CLASSES; c++)
          for (unsigned j = 0; j < held[c]; j++)
            used |= kept[c][j] == p;
        if (used && free_ + 1 == 2 * LIVE)
          break;
      }
      if (free_ + 1 < 2 * LIVE || held[class_of(n) % CLASSES]) {
        length[k] = n;
        at[k] = ask(n, room + (size_t)free_ * PLACE);
      }
    }
  }
  REQUIRE(reused > 1000 && given_back > 100);
  REQUIRE(!munmap(arena, ARENA + BEHIND) &&
          !munmap(room, (size_t)2 * LIVE * PLACE));
  state[0] = first_word;
}
/* What a new descriptor goes through, from the `k`-th call on. */
static void prepared(unsigned number, unsigned k) {
  enum { SET_CLOSED = 2, SET_FLAGS = 4 };
  for (unsigned before = 0; before < k; before++)
    answer(before, before + 1 < k ? 0 : 9, 0);
  REQUIRE(enter(number) == 9 && ncalls == k + 2 &&
          was(k, EXTERNAL_FCNTL, 9, SET_CLOSED, 1) &&
          was(k + 1, EXTERNAL_FCNTL, 9, SET_FLAGS, 4));
  for (unsigned fails = k; fails < k + 2; fails++)
    for (int e = 1; e < ERRORS; e++) {
      for (unsigned before = 0; before < k; before++)
        answer(before, before + 1 < k ? 0 : 9, 0);
      answer(fails, -1, e);
      answer(fails + 1, e & 1 ? -1 : 0, e & 1 ? 9 : 0); /* it is closed */
      REQUIRE(enter(number) == linux_(e) && ncalls == fails + 2 &&
              was(fails + 1, EXTERNAL_CLOSE, 9, 0, 0));
    }
}
static void sockets(void) {
  const uint64_t m = P(memory);
  set(2, 0x80801, 0, 7, 8, 9);
  prepared(41, 1);
  answer(0, 9, 0);
  REQUIRE(enter(41) == 9 && was(0, EXTERNAL_SOCKET, 2, 1, 0));
  for (int e = 1; e < ERRORS; e++) {
    answer(0, -1, e);
    REQUIRE(enter(41) == linux_(e) && ncalls == 1);
  }
  /* A connection is taken only if there is a descriptor for it. */
  set(5, 0, 0, 0x80800, 8, 9);
  prepared(288, 3);
  answer(0, 11, 0);
  answer(2, 9, 0);
  REQUIRE(enter(288) == 9 && was(0, EXTERNAL_KQUEUE, 0, 0, 0) &&
          was(1, EXTERNAL_CLOSE, 11, 0, 0) && was(2, EXTERNAL_ACCEPT, 5, 0, 0));
  for (unsigned fails = 0; fails < 3; fails++)
    for (int e = 1; e < ERRORS; e++) {
      answer(0, 11, 0);
      answer(fails, -1, e);
      REQUIRE(enter(288) == linux_(e) && ncalls == fails + 1);
    }
  set(5, 1, 2, m, 4, 9);
  single(54, EXTERNAL_SETSOCKOPT, 0);
  REQUIRE(was(0, EXTERNAL_SETSOCKOPT, 5, 0xffff, 4) && calls[0].a[3] == m &&
          calls[0].a[4] == 4);
  /* An address says its length and family in a byte each. */
  memory[0] = 2, memory[1] = 0;
  set(5, m, 16, 7, 8, 9);
  single(49, EXTERNAL_BIND, 0);
  REQUIRE(was(0, EXTERNAL_BIND, 5, m, 16) && memory[0] == 16 && memory[1] == 2);
  set(5, 128, 0, 7, 8, 9);
  single(50, EXTERNAL_LISTEN, 0);
  REQUIRE(was(0, EXTERNAL_LISTEN, 5, 128, 0));
  set(5, m, m + 64, 7, 8, 9);
  single(51, EXTERNAL_GETSOCKNAME, 0);
  REQUIRE(was(0, EXTERNAL_GETSOCKNAME, 5, m, m + 64));
  /* r10 is the number in Linux: 0 reads and 1 writes. Neither is repeated. */
  set(5, m, 100, 0, 8, 9);
  single(MOVED, EXTERNAL_READ, 100);
  set(5, m, 100, 1, 8, 9);
  single(MOVED, EXTERNAL_WRITE, 100);
}
static void connections(void) {
  const uint64_t m = P(memory);
  int32_t begun = 0;
  memory[0] = 2, memory[1] = 0;
  set(5, m, 16, 7, P(&begun), 9);
  single(42, EXTERNAL_CONNECT, 0);
  REQUIRE(was(0, EXTERNAL_CONNECT, 5, m, 16) && memory[0] == 16 &&
          memory[1] == 2 && !begun);
  /* One that has begun: not yet, or what became of it. */
  begun = INT32_MIN;
  answer(0, 0, 0);
  REQUIRE(enter(42) == -115 && ncalls == 1 &&
          calls[0].external == EXTERNAL_POLL && calls[0].a[1] == 1 &&
          !calls[0].a[2] && asked_descriptor == 5 && asked_events == 4);
  answer(0, -1, 4);
  REQUIRE(enter(42) == -115 && ncalls == 1);
  socket_error = 0;
  answer(0, 1, 0);
  REQUIRE(!enter(42) && ncalls == 2 &&
          was(1, EXTERNAL_GETSOCKOPT, 5, 0xffff, 0x1007));
  for (int e = 1; e < ERRORS; e++) {
    socket_error = e;
    answer(0, 1, 0);
    REQUIRE(enter(42) == linux_(e) && ncalls == 2);
    socket_error = 0;
    answer(0, 1, 0);
    answer(1, -1, e);
    REQUIRE(enter(42) == linux_(e) && ncalls == 2);
  }
  REQUIRE(begun == INT32_MIN);
}
/* A system with descriptors that are ready for something, and a queue that
   knows what it was asked of each. It refuses a change that makes no sense, so
   what the adapter believes is always what the system knows. */
enum { DESCRIPTORS = 80, PLACES = 64, RECEIVE = 1, TRANSMIT = 4, HANGS = 16 };
static struct {
  bool open, asked[2];
  unsigned ready;
} model[DESCRIPTORS];
static bool queue_open;
enum { THE_QUEUE = 1000 };
static void model_close(int d) {
  if (!modelled)
    return;
  if (d == THE_QUEUE) {
    REQUIRE(queue_open);
    queue_open = false;
    for (unsigned k = 0; k < DESCRIPTORS; k++)
      model[k].asked[0] = model[k].asked[1] = false;
    return;
  }
  REQUIRE(d >= 0 && d < DESCRIPTORS && model[d].open);
  memset(&model[d], 0, sizeof model[d]); /* the queue forgets it */
}
static int model_poll(unsigned char *list, uint32_t n) {
  int count = 0;
  for (uint32_t k = 0; k < n; k++) {
    int d;
    memcpy(&d, list + 8 * k, 4);
    list[8 * k + 6] = 0;
    if (d < 0)
      continue;
    REQUIRE(d < DESCRIPTORS && model[d].open);
    const unsigned asked = list[8 * k + 4];
    unsigned is = model[d].ready & (asked | HANGS);
    list[8 * k + 6] = (unsigned char)is;
    count += is != 0;
  }
  return count;
}
static unsigned changes;
static int model_kevent(const Event *change, int n, Event *to, int room) {
  enum { PUT_IN = 1, TAKE_OUT = 2, FAILED = 0x4000, ENDED = 0x8000 };
  REQUIRE(queue_open && n >= 0 && n <= 2 * PLACES && room == 2 * PLACES);
  static uint64_t with[DESCRIPTORS][2];
  for (int k = 0; k < n; k++) {
    const Event e = change[k];
    REQUIRE(e.ident < DESCRIPTORS && !e.more && !e.data);
    REQUIRE(e.filter == -1 || e.filter == -2);
    const unsigned way = e.filter == -2;
    bool *asked = &model[e.ident].asked[way];
    REQUIRE(model[e.ident].open && *asked == (e.flags == TAKE_OUT) &&
            (e.flags == PUT_IN || e.flags == TAKE_OUT));
    *asked = !*asked;
    with[e.ident][way] = e.with;
    changes++;
  }
  int count = 0;
  for (unsigned d = 0; d < DESCRIPTORS; d++)
    for (unsigned way = 0; way < 2; way++) {
      const unsigned is = model[d].ready;
      if (!model[d].asked[way] || !(is & (HANGS | (way ? TRANSMIT : RECEIVE))))
        continue;
      REQUIRE(count < room);
      to[count++] = (Event){.ident = d,
                            .filter = way ? -2 : -1,
                            .flags = is & HANGS ? PUT_IN | ENDED : PUT_IN,
                            .data = 77,
                            .with = with[d][way]};
    }
  return count;
}
static uint32_t chance(uint32_t n) {
  static uint32_t x = 2463534242;
  x ^= x << 13, x ^= x >> 17, x ^= x << 5;
  return x % n;
}
enum { AT_QUEUE = 4, AT_LAST = 5, GIVEN_UP = -1 };
static int32_t queue_word(unsigned at) {
  int32_t is;
  memcpy(&is, (unsigned char *)first + 4 * at, 4);
  return is;
}
static void fresh(void) {
  memset(first, 0, sizeof first);
  first[2 + QUEUE / 8] = 0x5a5a5a5a5a5a5a5a;
  memset(model, 0, sizeof model);
  queue_open = false;
}
/* The table that the runtime makes: a place without a socket, or whose byte
   asks for nothing, has the descriptor -1. */
static int place[PLACES];
static unsigned char table[8 * PLACES], polled[8 * PLACES];
static uint32_t make_table(unsigned density) {
  uint32_t n = 0;
  for (unsigned k = 0; k < PLACES; k++) {
    const bool asks = place[k] >= 0 && chance(8) < density;
    const int d = asks ? place[k] : -1;
    memset(table + 8 * k, 0, 8);
    memcpy(table + 8 * k, &d, 4);
    if (asks) {
      table[8 * k + 4] = (unsigned char[]){RECEIVE, TRANSMIT, 5}[chance(3)];
      n = k + 1;
    }
  }
  return n;
}
/* Which bits a caller of the wait gets: those it asked for, all after an end.
 */
static unsigned told(const unsigned char *t, unsigned k) {
  const unsigned is = t[8 * k + 6], asked = t[8 * k + 4];
  return is & HANGS ? asked : is & asked;
}
static void queues(void) {
  int64_t t[2] = {0, 1};
  modelled = true;
  unsigned waits = 0, queued = 0;
  for (unsigned round = 0; round < 60; round++) {
    fresh();
    for (unsigned k = 0; k < PLACES; k++)
      place[k] = -1;
    const unsigned busy = round % 5; /* how often a socket is ready */
    for (unsigned turn = 0; turn < 200; turn++) {
      /* Sockets come and go, and take the lowest descriptor that is free. */
      for (unsigned k = 0; k < PLACES; k++) {
        if (chance(16))
          continue;
        if (place[k] < 0) {
          int d = 3;
          while (model[d].open)
            d++;
          model[d].open = true;
          place[k] = d;
        } else {
          set((uint64_t)place[k], 0, 0, 7, 8, 9);
          REQUIRE(!enter(3) && ncalls == 1); /* the runtime closes it */
          place[k] = -1;
        }
      }
      for (unsigned d = 0; d < DESCRIPTORS; d++)
        if (model[d].open)
          model[d].ready = chance(8) >= busy ? 0
                           : chance(6)       ? 1 + 3 * chance(2)
                                             : HANGS | RECEIVE;
      const uint32_t n = make_table(1 + round % 8);
      if (!n)
        continue;
      memcpy(polled, table, sizeof table);
      const int expected = model_poll(polled, n);
      set(P(table), n, P(t), 0, 8, 9);
      if (queue_word(AT_QUEUE) == 0) {
        answer(0, THE_QUEUE, 0);
        queue_open = true;
      }
      polls = 0;
      REQUIRE(enter(271) == expected);
      if (queue_word(AT_QUEUE) == 0)
        queue_open = false; /* it was not needed yet */
      for (unsigned k = 0; k < n; k++)
        REQUIRE(told(table, k) == told(polled, k));
      REQUIRE(queue_word(AT_LAST) == expected);
      waits++;
      queued += !polls;
      REQUIRE(first[2 + QUEUE / 8] == 0x5a5a5a5a5a5a5a5a);
    }
  }
  REQUIRE(queued > waits / 4 && queued < waits && changes);
  /* What a wait that nothing ends asks for, and what each failure leads to. */
  int d[3] = {3, -1, 5};
  for (unsigned way = 0; way < 8; way++) {
    fresh();
    model[3].open = model[5].open = true;
    model[5].ready = TRANSMIT;
    for (unsigned k = 0; k < 3; k++) {
      memset(table + 8 * k, 0, 8);
      memcpy(table + 8 * k, &d[k], 4);
      table[8 * k + 4] = d[k] < 0 ? 0 : 5;
    }
    t[0] = way == 7 ? 5000 : 12, t[1] = 345000001;
    set(P(table), 3, P(t), 0, 8, 9);
    queue_open = way != 1;
    answer(0, way == 1 ? -1 : THE_QUEUE, 24);
    answer(1, way == 2 ? -1 : 0, 9);
    answer(2, way == 3 || way == 4 ? -1 : 0, way == 3 ? 9 : 4);
    polls = 0;
    if (way >= 6)
      model[5].ready = 0;
    const int64_t is = enter(271);
    if (way == 0 || way == 5) {
      REQUIRE(is == 1 && !polls && ncalls == 3 && waited[0] == 12 &&
              waited[1] == 346000000 && calls[2].a[0] == THE_QUEUE &&
              calls[2].a[1] == 4);
      REQUIRE(was(1, EXTERNAL_FCNTL, THE_QUEUE, 2, 1));
      REQUIRE(table[22] == TRANSMIT && !table[6] &&
              queue_word(AT_QUEUE) == THE_QUEUE + 1);
      /* One of two had an answer, so the next is a poll. */
      REQUIRE(enter(271) == 1 && polls == 1 && !ncalls);
    } else if (way < 4) {
      REQUIRE(is == 1 && polls == 1 && table[22] == TRANSMIT &&
              queue_word(AT_QUEUE) == GIVEN_UP && !queue_open);
      REQUIRE(ncalls == (way == 1 ? 1u : way == 2 ? 3u : 4u));
      REQUIRE(enter(271) == 1 && polls == 2 && !ncalls);
    } else if (way == 4) { /* a signal: the queue stays, and was not told all */
      REQUIRE(is == -4 && !polls && queue_open);
    } else {
      REQUIRE(is == (way == 7 ? -4 : 0) && !polls && !queue_word(AT_LAST));
      REQUIRE(waited[0] == (way == 7 ? 1000 : 12));
      /* Nothing changed, so nothing is told. */
      REQUIRE(enter(271) == is && ncalls == 1 && !calls[0].a[1]);
    }
  }
  /* A change that the system refuses comes back as an event. */
  modelled = false;
  /* Where descriptors run out, the queue gives its own back, once. */
  static const int out[] = {24, 23};
  for (unsigned k = 0; k < 2; k++)
    for (unsigned number = 41; number < 300; number += 288 - 41) {
      const unsigned more = number == 288 ? 2 : 0;
      fresh();
      const int32_t one = 1000 + 1;
      memcpy((unsigned char *)first + 4 * AT_QUEUE, &one, 4);
      set(5, 1, 0, 7, 8, 9);
      answer(0, -1, out[k]);
      answer(2, 9, 0);
      answer(2 + more, 9, 0);
      REQUIRE(enter(number) == 9 && ncalls == 5 + more &&
              was(1, EXTERNAL_CLOSE, 1000, 0, 0) &&
              queue_word(AT_QUEUE) == GIVEN_UP);
      REQUIRE(was(2 + more, more ? EXTERNAL_ACCEPT : EXTERNAL_SOCKET,
                  more ? 5 : 5, more ? 0 : 1, 0));
      answer(0, -1, out[k]);
      REQUIRE(enter(number) == linux_(out[k]) && ncalls == 1);
      fresh(); /* one that never was cannot be given back */
      answer(0, -1, out[k]);
      REQUIRE(enter(number) == linux_(out[k]) && ncalls == 1 &&
              !queue_word(AT_QUEUE));
    }
  printf("darwin: %u waits, %u of them by the queue, %u changes\n", waits,
         queued, changes);
}
static void waits(void) {
  static const struct {
    int64_t seconds, nanoseconds, ms;
    bool capped;
  } times[] = {{0, 0, 0, false},
               {0, 1, 1, false},
               {0, 999999, 1, false},
               {0, 1000000, 1, false},
               {0, 1000001, 2, false},
               {0, 999999999, 1000, false},
               {1, 0, 1000, false},
               {999, 999000000, 999999, false},
               {999, 999000001, 1000000, false},
               {1000, 0, 1000000, false},
               {1000, 1, 1000000, true},
               {4000000, 0, 1000000, true},
               {INT64_C(9223372036), 854775807, 1000000, true}};
  for (unsigned k = 0; k < sizeof times / sizeof *times; k++) {
    int64_t t[2] = {times[k].seconds, times[k].nanoseconds};
    set(P(memory), 1, P(t), 0, 8, 9); /* one place is asked by poll */
    single(271, EXTERNAL_POLL, 2);
    answer(0, 0, 0); /* the time is over, or only the first part of it */
    REQUIRE(enter(271) == (times[k].capped ? -4 : 0) &&
            was(0, EXTERNAL_POLL, P(memory), 1, (uint64_t)times[k].ms));
  }
}
int main(void) {
  find();
  files();
  process();
  mappings();
  sockets();
  connections();
  waits();
  queues();
  REQUIRE(adapter[231]); /* the end of the process, which every program shows */
  printf("darwin: %u calls of adapters at %u places\n", step, places);
  return 0;
}
#endif
