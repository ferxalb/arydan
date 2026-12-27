/* The runtime of programs that allocate, called routine by routine and compared
   with a model of its own: a list of buffers and a stack of regions. Every step
   may be one whose mapping the system refuses, and after each the counts, the
   mappings and the elements have to be those of the model. Then the budgets, to
   the element and to the buffer, for every type, through whole programs that
   the interpreter runs as well. For Linux and macOS on x86-64, and elsewhere
   only the interpreter runs. */
#include "../differential/run.h"
#include "ir/internal.h"
#include "once.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, seed %u, step %u\n%s\n", __LINE__,  \
              #x, seeded, step, source);                                       \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static const char *source = "";
static unsigned seeded, step;
static Program *build(const char *text) {
  source = text;
  Error e = {0};
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
#if RUNS_NATIVE
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
static Loaded loaded;
#include "backend/check/check.h"
enum { SMALL = 1024, LIVE_MOST = 1048576, HEADER = 16 };
static uint32_t routine[ROUTINES];
static void load(const Program *p) {
  Object o;
  Error e;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
  REQUIRE(run_load(&loaded, &o, NULL, 0));
  const unsigned char *table = o.bytes + run_get(o.bytes + 40, 8),
                      *symbols = o.bytes + run_get(table + 192 + 24, 8);
  for (unsigned k = 0; k < ROUTINES && loaded.stateful; k++)
    routine[k] = (uint32_t)run_get(
        symbols + 24 * (loaded.functions + 1 + (uint64_t)k) + 8, 8);
  free_object(&o);
}
static uint64_t seed;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
/* The model. */
typedef struct {
  unsigned char *at;
  uint64_t n;
  unsigned width, region; /* region: the number of open ones, 0 if owned */
  unsigned char mark;
} Buffer;
static Buffer buffer[ALLOCS + 1];
static unsigned buffers, regions, mapped;
static uint64_t live;
static bool arena;
static unsigned long steps, refusals, failures;
static unsigned full; /* steps with as many buffers as there may be */
static bool large(const Buffer *b) { return b->n << b->width > SMALL; }
/* The part of a buffer that is written and compared: all of a small one, and
   the ends of a large one. */
static uint64_t edge(const Buffer *b) {
  uint64_t bytes = b->n << b->width;
  return bytes > 4096 ? 2048 : bytes;
}
static bool holds_only(const Buffer *b, unsigned char v) {
  uint64_t bytes = b->n << b->width, part = edge(b);
  for (uint64_t k = 0; k < part; k++)
    if (b->at[k] != v || b->at[bytes - 1 - k] != v)
      return false;
  return true;
}
/* Calls a routine. False if it ended in a trap, which run_outcome has. */
static bool call(uint32_t entry, const uint64_t arguments[8], uint64_t *value) {
  static uint64_t probe[8]; /* it keeps its values over the jump */
  static unsigned broken;
  memcpy(probe, arguments, sizeof probe);
  broken = 0;
  memset(&run_outcome, 0, sizeof run_outcome);
  run_r15 = (uint64_t)(uintptr_t)run_state;
  if (setjmp(run_out))
    return false;
  *value = run_probe(loaded.text + entry, probe, &broken);
  REQUIRE(!broken);
  return true;
}
static uint64_t word(unsigned at, unsigned bytes) {
  return run_get((const unsigned char *)run_state + at, bytes);
}
/* The counts at the places that the runtime documents, and the mappings. */
static void agrees(void) {
  REQUIRE(word(8, 8) == live && word(16, 4) == buffers &&
          word(32, 4) == regions && !word(0, 8) == !arena);
  REQUIRE(run_held == mapped + (arena ? 1u : 0u));
}
static void remove_at(unsigned k) {
  REQUIRE(holds_only(&buffer[k], buffer[k].mark));
  mapped -= large(&buffer[k]) ? 1u : 0u;
  live -= buffer[k].n;
  memmove(&buffer[k], &buffer[k + 1], (buffers - k - 1) * sizeof *buffer);
  buffers--;
}
static void open_region(void) {
  uint64_t value;
  REQUIRE(call(routine[ROUTINE_ENTER], (const uint64_t[8]){0}, &value));
  regions++;
}
static void close_region(void) {
  uint64_t value;
  /* What the region holds has to be whole until it is closed. */
  for (unsigned k = buffers; k-- > 0;)
    if (buffer[k].region == regions)
      remove_at(k);
  REQUIRE(call(routine[ROUTINE_LEAVE], (const uint64_t[8]){0}, &value));
  regions--;
}
/* `fail`: which of the mappings that this step asks for is refused, or 0. */
static void make(bool owned, uint64_t n, unsigned width, unsigned fail) {
  Buffer b = {.n = n,
              .width = width,
              .region = owned ? 0 : regions,
              .mark = (unsigned char)(1 + pick(255))};
  uint32_t start = pick(1u << 20), end = pick(1u << 20) | pick(4096) << 20;
  const uint64_t arguments[8] = {n, width, start, end};
  bool over = n > LIVE_MOST - live || buffers == ALLOCS;
  unsigned asks = (arena ? 0u : 1u) + (large(&b) ? 1u : 0u), before = run_made;
  uint64_t value = 0;
  run_fail_at = fail ? run_made + fail : 0;
  bool made =
      call(routine[owned ? ROUTINE_NEW : ROUTINE_ALLOC], arguments, &value);
  bool failed = !over && fail && fail <= asks;
  REQUIRE(made == !(over || failed));
  if (!made) {
    REQUIRE(run_outcome.code == (over ? 405u : 406u) &&
            run_outcome.start == start && run_outcome.end == (end & 0xfffff) &&
            run_outcome.module == end >> 20);
    refusals += over;
    failures += failed;
    /* The arena may be there from now on, and nothing else has changed. */
    REQUIRE(run_made == before + (over ? 0 : fail));
    arena |= failed && fail == 2;
    return;
  }
  REQUIRE(run_made == before + asks);
  arena = true;
  b.at = (unsigned char *)(uintptr_t)value;
  REQUIRE(value && value % 8 == 0 && holds_only(&b, 0));
  uint64_t bytes = n << width, part = edge(&b);
  for (unsigned k = 0; k < buffers; k++) {
    uint64_t other = buffer[k].n << buffer[k].width;
    REQUIRE(b.at != buffer[k].at &&
            (b.at + bytes <= buffer[k].at || buffer[k].at + other <= b.at));
  }
  memset(b.at, b.mark, part);
  memset(b.at + bytes - part, b.mark, part);
  live += n;
  mapped += large(&b) ? 1u : 0u;
  buffer[buffers++] = b;
}
static void drop(unsigned k) {
  uint64_t value, arguments[8] = {(uint64_t)(uintptr_t)buffer[k].at};
  remove_at(k);
  REQUIRE(call(routine[ROUTINE_DROP], arguments, &value));
}
static void finish(void) {
  uint64_t value;
  REQUIRE(call(loaded.runtime + RUN_CLEANUP, (const uint64_t[8]){0}, &value));
  REQUIRE(!run_held && !word(0, 8));
  buffers = regions = mapped = 0;
  live = 0;
  arena = false;
}
static uint64_t size_of(unsigned width) {
  switch (pick(8)) {
  case 0:
    return 0;
  case 1: /* around the largest that lies in a block */
    return ((unsigned)SMALL >> width) - 1 + pick(3);
  case 2: /* what is left, or one more */
    return LIVE_MOST - live + pick(2);
  case 3:
    return pick(70000);
  default:
    return pick(200);
  }
}
static void walk(unsigned number, unsigned length) {
  seeded = number;
  seed = number * UINT64_C(0x9e3779b97f4a7c15) + 1;
  memset(run_state, 0, sizeof run_state);
  run_made = 0;
  bool crowded = number % 20 == 0; /* on the way to every buffer */
  unsigned crowd = crowded ? ALLOCS + 1 : 40;
  for (step = 0; step < length; step++) {
    unsigned what = pick(100);
    steps++;
    if (what < 6 && regions < REGIONS)
      open_region();
    else if (what < 11 && regions && !(crowded && pick(60)))
      close_region();
    else if (buffers < crowd && what < (crowded ? 95u : 60u)) {
      unsigned width = pick(4);
      bool owned = !regions || pick(2);
      make(owned, crowded && pick(500) ? pick(3) : size_of(width), width,
           pick(6) ? 0 : 1 + pick(2));
    } else {
      unsigned owned = 0, k = buffers ? pick(buffers) : 0;
      while (owned < buffers && buffer[k].region)
        k = (k + 1) % buffers, owned++;
      if (owned < buffers)
        drop(k);
    }
    full += buffers == ALLOCS;
    agrees();
  }
  finish();
}
/* What no program does stops the process at once. */
enum { TWICE, INSIDE, STRANGE, CLOSED, DEEP, NOWHERE, MISUSES };
static void misuse(unsigned kind) {
  uint64_t value = 0, a = 0, arguments[8] = {3, 3};
  static uint64_t strange[4] = {7, 7, 7, 7};
  switch (kind) {
  case TWICE:
  case INSIDE:
    call(routine[ROUTINE_NEW], arguments, &a);
    arguments[0] = a + (kind == INSIDE ? 8 : 0);
    call(routine[ROUTINE_DROP], arguments, &value);
    call(routine[ROUTINE_DROP], arguments, &value);
    break;
  case STRANGE:
    call(routine[ROUTINE_NEW], arguments, &a);
    arguments[0] = (uint64_t)(uintptr_t)&strange[2];
    call(routine[ROUTINE_DROP], arguments, &value);
    break;
  case CLOSED:
    call(routine[ROUTINE_LEAVE], arguments, &value);
    break;
  case DEEP:
    for (unsigned k = 0; k <= REGIONS; k++)
      call(routine[ROUTINE_ENTER], arguments, &value);
    break;
  default:
    call(routine[ROUTINE_ALLOC], arguments, &value);
    break;
  }
}
static void misuses(void) {
  for (unsigned kind = 0; kind < MISUSES; kind++) {
    memset(run_state, 0, sizeof run_state);
    pid_t child = fork();
    REQUIRE(child >= 0);
    if (!child) {
      setrlimit(RLIMIT_CORE, &(struct rlimit){0, 0});
      signal(SIGILL, SIG_DFL);
      alarm(5);
      misuse(kind);
      _exit(0);
    }
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    step = kind;
    REQUIRE(WIFSIGNALED(status) && WTERMSIG(status) == SIGILL);
  }
}
#endif

/* A program in both engines. `code` 0 expects a value, any other a trap at the
   `nth` occurrence of a token. */
static unsigned long programs;
static void both(const char *text, unsigned code, uint64_t value,
                 const char *token, unsigned nth) {
  Program *p = build(text);
  uint64_t got = 0;
  Error e = {0};
  bool ok = evaluate(p, &got, &e);
  unsigned start = 0, end = 0;
  if (code) {
    const char *at = strstr(text, token);
    while (nth-- && at)
      at = strstr(at + 1, token);
    REQUIRE(at);
    start = (unsigned)(at - text);
    end = start + (unsigned)strlen(token);
  }
  REQUIRE(ok == !code &&
          (code ? e.code == code && e.at.start == start && e.at.end == end
                : got == value));
#if RUNS_NATIVE
  static const uint64_t none[8];
  load(p);
  run_fail_at = 0;
  Outcome o = run_call(&loaded, loaded.main, none);
  REQUIRE(o.trapped == (code != 0) && !o.broken && !o.held && !o.kept);
  REQUIRE(code ? o.code == code && o.start == start && o.end == end && !o.module
               : o.value == value);
#endif
  release(p);
  programs++;
}
static void budgets(const char *t) {
  char text[600];
#define TRY(code, value, token, nth, ...)                                      \
  do {                                                                         \
    snprintf(text, sizeof text, __VA_ARGS__);                                  \
    both(text, code, value, token, nth);                                       \
  } while (0)
#define M "fn main()->u64{"
  /* One buffer of all elements, one more, and more than any size can be. */
  TRY(0, 1048576, "", 0, M "region{let a=alloc(%s,1048576) return len(a)}}", t);
  TRY(405, 0, "alloc", 0, M "region{let a=alloc(%s,1048577) return len(a)}}",
      t);
  TRY(405, 0, "own", 0, M "let a=own(%s,18446744073709551615) len(a)}", t);
  TRY(0, 1048576, "", 0, M "let a=own(%s,1048576) len(a)}", t);
  TRY(405, 0, "own", 0, M "let a=own(%s,1048577) len(a)}", t);
  /* Regions and owners share them, and what is released can be used again. */
  TRY(0, 1048576, "", 0,
      M "let a=own(%s,1048575) region{let b=alloc(%s,1) return "
        "len(a)+len(b)}}",
      t, t);
  TRY(405, 0, "alloc", 0,
      M "let a=own(%s,1048575) region{let b=alloc(%s,2) return "
        "len(a)+len(b)}}",
      t, t);
  TRY(0, 3, "", 0,
      M
      "let mut n=0 while n<3{region{let a=alloc(%s,1048576) let b=alloc(%s,0)} "
      "n=n+1} let a=own(%s,1048576) n}",
      t, t, t);
  /* Every buffer there may be, empty or not, then one more of each kind. */
  for (unsigned n = 0; n < 2; n++) {
    TRY(0, 4096, "", 0,
        M "let mut i=0 region{while i<4096{let b=alloc(%s,%u) i=i+1}} i}", t,
        n);
    TRY(405, 0, "alloc", 0,
        M "let mut i=0 region{while i<4097{let b=alloc(%s,%u) i=i+1}} i}", t,
        n);
    TRY(0, 4095, "", 0,
        M "let a=own(%s,%u) let mut i=0 region{while i<4095{let b=alloc(%s,%u) "
          "i=i+1}} i+len(a)-%u}",
        t, n, t, n, n);
    TRY(405, 0, "own", 0,
        M "let mut i=0 region{while i<4096{let b=alloc(%s,%u) i=i+1} "
          "let c=own(%s,0) i=len(c)} i}",
        t, n, t);
  }
}
/* A budget trap comes before a failure of the system, and the first of two
   wins. Buffers of a region that is left by a return are released. */
static void orders(void) {
  both("fn main()->u64{let a=own(1048577) let b=own(1048578) 0}", 405, 0, "own",
       0);
  both("fn f(n:u64)->u64{region{let a=alloc(n) region{let b=alloc(n) "
       "if n>5{return len(a)+len(b)}}} 1}"
       "fn main()->u64{let mut t=0 let mut i=0 while i<9{t=t+f(500000+i) "
       "i=i+1} t}",
       0, 9000072, "", 0);
  both("fn f(a:own u8[],b:own u8[])->u64{len(a)/len(b)}"
       "fn main()->u64{f(own(u8,2000),own(u8,0))}",
       402, 0, "/", 0);
}
int main(void) {
  static const char *const types[] = {"u8",  "u16", "u32", "u64", "i8",
                                      "i16", "i32", "i64", "bool"};
  for (unsigned k = 0; k < sizeof types / sizeof *types; k++)
    budgets(types[k]);
  orders();
#if RUNS_NATIVE
  Program *p = build("fn main()->u64{let a=own(3) region{let b=alloc(u8,5) "
                     "return len(b)}}");
  load(p);
  release(p);
  REQUIRE(loaded.stateful);
  run_guarded = false;
  for (unsigned k = 0; k < 600; k++)
    walk(k, k % 20 ? 1500 : 12000);
  run_fail_at = 0;
  misuses();
  REQUIRE(refusals > 1000 && failures > 1000 && full > 1000);
  printf("steps: %lu, over the budget: %lu, refused mappings: %lu\n", steps,
         refusals, failures);
#endif
  printf("budget programs: %lu\n", programs);
  return 0;
}
