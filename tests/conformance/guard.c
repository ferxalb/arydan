/* What native code does to the stack below it. A stack of its own has one page
   without access under it, and under that a page that must never change. Every
   function is entered at every distance from the guard. Either there is room,
   and it returns or traps, or the first access outside the stack is one to the
   guard. For Linux and macOS on x86-64, and elsewhere there is nothing to run.
 */
/* For the registers in a signal context. */
#define _GNU_SOURCE
#include "../differential/run.h"
#include "once.h"
#include <stdio.h>
#if !RUNS_NATIVE
int main(void) {
  puts("guard: not run on this host");
  return 0;
}
#else
#include "backend/check/decode.h"
#include "backend/native/native.h"
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#ifndef __APPLE__ /* where signal.h has it */
#include <ucontext.h>
#endif
#include <unistd.h>
enum { PAGE = 4096, PAGES = 112, LARGEST = PAGE - 8, FILL = 0xa5 };
static char text[BYTES + 1];
static size_t length;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%.200s\n", __LINE__, #x, text);     \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text + length, sizeof text - length, format, args);
  va_end(args);
  REQUIRE(n >= 0 && (size_t)n < sizeof text - length);
  length += (size_t)n;
}
/* Calls a function with eight arguments on another stack, where rsp is `top` at
   its first instruction. guard_left is where a trap goes, on that stack too,
   and gives up the call. */
uint64_t guard_enter(const void *function, const uint64_t *arguments,
                     unsigned char *top) ASM_NAME(guard_enter);
void guard_left(void) ASM_NAME(guard_left);
extern unsigned char *guard_home ASM_NAME(guard_home);
extern unsigned guard_trapped ASM_NAME(guard_trapped);
unsigned char *guard_home;
unsigned guard_trapped;
static uint64_t guard_value; /* what the last call returned */
__asm__(ASM_FUNCTION(
    guard_enter) "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush "
                 "%r15\n"
                 "mov %rsp,guard_home(%rip)\n"
                 "mov %rdi,%r11\nmov %rsi,%r10\nlea 8(%rdx),%rsp\n"
                 "mov 48(%r10),%rax\nmov %rax,(%rsp)\n"
                 "mov 56(%r10),%rax\nmov %rax,8(%rsp)\n"
                 "mov (%r10),%rdi\nmov 8(%r10),%rsi\nmov 16(%r10),%rdx\n"
                 "mov 24(%r10),%rcx\nmov 32(%r10),%r8\nmov 40(%r10),%r9\n"
                 "mov run_r15(%rip),%r15\n"
                 "call *%r11\n"
                 "1: mov guard_home(%rip),%rsp\n"
                 "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop "
                 "%rbx\nret\n" ASM_NEXT(
                     guard_left) "movl $1,guard_trapped(%rip)\njmp "
                                 "1b\n" ASM_END(guard_enter));

/* Where a function in native code faulted. It is given up like one that traps:
   the handler returns to guard_left. A jump out of the handler would do too,
   but each one costs a sanitizer a sweep over the whole shadow of the stack. */
static unsigned char *volatile fault;
static volatile sig_atomic_t inside;
static void on_fault(int number, siginfo_t *info, void *context) {
  (void)number;
  static const char what[] = "guard: a fault outside of native code\n";
  if (!inside) {
    if (write(2, what, sizeof what - 1) < 0)
      _exit(2);
    _exit(1);
  }
  fault = info->si_addr;
  void (*left)(void) = guard_left;
  ucontext_t *state = context;
#ifdef __APPLE__
  memcpy(&state->uc_mcontext->__ss.__rip, &left, sizeof left);
#else
  memcpy(&state->uc_mcontext.gregs[REG_RIP], &left, sizeof left);
#endif
}
static unsigned char *below, *guard, *stack;
static Loaded loaded;
static unsigned long entries, stops;
static unsigned tails[PAGE / 8 + 1]; /* by words left without a write */

/* What the code before the body of a function does to rsp. */
static void beginning(uint32_t entry) {
  const unsigned char *b = loaded.text + entry;
  uint64_t tail = 0;
  for (;;) {
    if (*b >= 0x50 && *b < 0x58)
      b++;
    else if (*b == 0x41 && b[1] >= 0x50 && b[1] < 0x58)
      b += 2;
    else if (*b == 0x48 && b[1] == 0x81 && b[2] == 0xec) {
      tail = run_get(b + 3, 4);
      b += 7;
      if (!memcmp(b, "\x48\x89\x04\x24", 4)) {
        tail = 0;
        b += 4;
      }
    } else if (*b == 0x48 && b[1] == 0x83 && b[2] == 0xec) {
      tail = b[3];
      b += 4;
    } else
      break;
  }
  REQUIRE(tail <= PAGE);
  tails[tail / 8]++;
}
static const uint64_t arguments[8] = {1, 2, 3, 4, 5, 6, 7, 8};
/* Whether it was stopped, with `left` bytes of the stack below rsp. */
static bool enter(uint32_t entry, size_t left) {
  guard_trapped = 0;
  fault = NULL;
  entries++;
  inside = 1;
  guard_enter(loaded.text + entry, arguments, stack + left);
  inside = 0;
  stops += fault != NULL;
  return fault != NULL;
}
static bool untouched(void) {
  for (size_t k = 0; k < PAGE; k += 8)
    if (run_get(below + k, 8) != UINT64_C(0xa5a5a5a5a5a5a5a5))
      return false;
  return true;
}
/* Enters a function with 0, 1, 2 .. words left until it has had enough of them
   for a page. Before that the guard has to stop it, and nothing else. */
static void sweep(unsigned function, bool traps) {
  size_t enough = 0;
  for (size_t left = 0; !enough || left < enough + PAGE; left += 8) {
    REQUIRE(left + 24 <= PAGES * PAGE);
    bool stopped = enter(loaded.entry[function], left);
    REQUIRE(!stopped || (fault >= guard && fault < guard + PAGE));
    REQUIRE(untouched());
    REQUIRE(stopped || guard_trapped == traps);
    REQUIRE(!enough || !stopped);
    if (!stopped && !enough)
      enough = left + 8;
  }
}
static void load(void) {
  Error e = {0};
  Object o;
  Program *p = compile((const unsigned char *)text, length, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p && emit_once(p, find_target("x86_64-linux"), &o, &e));
  REQUIRE(run_load(&loaded, &o, NULL, 0));
  free_object(&o);
  release(p);
  void (*left)(void) = guard_left;
  const void *trap;
  memcpy(&trap, &left, sizeof trap);
  REQUIRE(!mprotect(loaded.text, loaded.room, PROT_READ | PROT_WRITE));
  run_jump(loaded.text + loaded.size, trap);
  REQUIRE(!mprotect(loaded.text, loaded.room, PROT_READ | PROT_EXEC));
}
/* Values that all have to be kept while a call is made: names, and arguments of
   calls that are made `deep` levels below. The budget of terms keeps a source
   from making a frame of two pages. */
static void crowded(unsigned names, unsigned deep, unsigned callee) {
  for (unsigned k = 0; k < names; k++)
    say("let v%u=~a ", k);
  say("let mut s=");
  for (unsigned k = 0; k < deep; k++)
    say("f0(~a,~b,~a,~b,~a,~b,~a,");
  say("f%u(b,c,d,e,f,g,h,a)", callee);
  for (unsigned k = 0; k < deep; k++)
    say(")");
  for (unsigned k = 0; k < names; k++)
    say(k % 64 ? "^v%u" : " s=s^v%u", k);
  say(" s");
}
/* `chain` functions with such a frame, each called by the next. The one below
   them ends with a trap or not. */
static void frames(unsigned names, unsigned deep, unsigned chain, bool traps) {
  static const char head[] =
      "(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,g:u64,h:u64)->u64{";
  length = 0;
  /* With a slot, so that they are called and not put in. */
  say("fn f0%slet mut r=a^h r}fn f1%slet mut r=%s r}", head, head,
      traps ? "a/(b^b)" : "b");
  for (unsigned n = 0; n < chain; n++) {
    say("fn f%u%s", n + 2, head);
    crowded(names, deep, n + 1);
    say("}");
  }
  say("fn main()->u64{f%u(1,2,3,4,5,6,7,8)}", chain + 1);
  load();
  for (unsigned n = 0; n < chain; n++)
    beginning(loaded.entry[n + 2]);
  sweep(chain + 1, traps);
}
/* An array in the frame, which is filled at once and written at both ends. */
static void arrays(unsigned elements, bool traps) {
  length = 0;
  say("fn f0(a:u64[])->u64{len(a)}"
      "fn f1(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,g:u64,h:u64)->u64{"
      "let mut x=array(u64,%u) x[a-1]=b x[len(x)-a]=c let y=f0(x[..]) "
      "x[y-a]+x[%s]}"
      "fn main()->u64{f1(1,2,3,4,5,6,7,8)}",
      elements, traps ? "y" : "0");
  load();
  beginning(loaded.entry[1]);
  sweep(1, traps);
}
/* Runs a program that allocates from every distance to the guard. Its arena is
   made with room to spare, and each entry starts from the state after that, so
   that one that was stopped half way leaves nothing behind. */
static uint64_t whole_state[RUN_STATE / 8];
static unsigned char whole_table[1024];
static bool enter_whole(const void *code, size_t left) {
  if (run_state[0]) {
    unsigned char *table = run_mapping[0].at;
    memcpy(run_state, whole_state, sizeof run_state);
    memcpy(table, whole_table, sizeof whole_table);
  }
  guard_trapped = 0;
  fault = NULL;
  entries++;
  inside = 1;
  guard_value = guard_enter(code, arguments, stack + left);
  inside = 0;
  stops += fault != NULL;
  return fault != NULL;
}
static size_t sweep_whole(const void *code, uint64_t value) {
  memset(run_state, 0, sizeof run_state);
  run_r15 = (uint64_t)(uintptr_t)run_state;
  REQUIRE(loaded.stateful && !run_held);
  REQUIRE(!enter_whole(code, PAGES * PAGE - 64) && guard_value == value);
  REQUIRE(run_held == 1 && !run_state[1] && !(uint32_t)run_state[2]);
  memcpy(whole_state, run_state, sizeof run_state);
  memcpy(whole_table, run_mapping[0].at, sizeof whole_table);
  size_t enough = 0;
  for (size_t left = 0; !enough || left < enough + PAGE; left += 8) {
    REQUIRE(left + 64 <= PAGES * PAGE);
    bool stopped = enter_whole(code, left);
    REQUIRE(!stopped || (fault >= guard && fault < guard + PAGE));
    REQUIRE(untouched() && run_held == 1);
    REQUIRE(stopped || (!guard_trapped && guard_value == value));
    REQUIRE(!enough || !stopped);
    if (!stopped && !enough)
      enough = left + 8;
  }
  run_unmap(run_state[0], run_mapping[0].bytes);
  return enough;
}
/* The largest frames that the generator makes: many structs of 256 members
   that live across calls, beside a fixed array, a region and an owner. */
static void aggregates(unsigned names) {
  length = 0;
  say("struct A{");
  for (unsigned k = 0; k < 32; k++)
    say(k ? ",m%u:u8" : "m%u:u8", k);
  say("}struct S{");
  for (unsigned k = 0; k < 8; k++)
    say(k ? ",p%u:A" : "p%u:A", k);
  say("}fn k(a:u8)->A{A{");
  for (unsigned k = 0; k < 32; k++)
    say(k ? ",m%u:a^%u" : "m%u:a^%u", k, k);
  say("}}fn mk(a:u8)->S{S{");
  for (unsigned k = 0; k < 8; k++)
    say(k ? ",p%u:k(a)" : "p%u:k(a)", k);
  say("}}fn use(s:S,v:u64[],w:u8[])->u64{"
      "cast(u64,s.p0.m1^s.p7.m31)+len(v)+len(w)}"
      "fn f(a:u64)->u64{let x=array(u64,4096) let mut b=own(u8,100) "
      "let mut r=0 ");
  for (unsigned k = 0; k < names; k++)
    say("let s%u=mk(%u) ", k, k);
  say("b=own(u8,200) region{let c=alloc(u64,9) r=len(c)} ");
  for (unsigned k = 0; k < names; k++)
    say("r=r+use(s%u,x[..],b[..]) ", k);
  say("r+len(b)}fn main()->u64{f(1)}");
  load();
  /* 1 ^ 31 from each struct, and the two lengths. */
  size_t enough = sweep_whole(loaded.text + loaded.entry[3],
                              9 + 200 + names * UINT64_C(4326));
  REQUIRE(enough > names * 2048 + 4096 * 8);
}
/* A frame of as many words as the witness allows. No source makes one, so the
   code of the generator for a small frame gets a larger one: the first and last
   instructions change, and in the claim the words, which count from the top. */
typedef struct {
  unsigned char code[8192];
  Link link[32];
  uint32_t block[8], turn[8], place[1024], global[1024];
  uint64_t live[128];
  Claim claim;
} Grown;
static Grown grown;
static unsigned frame_words;
static void take_steps(uint32_t *at, uint32_t bytes) {
  unsigned char *c = grown.code;
  c[(*at)++] = 0x48;
  c[(*at)++] = bytes < 128 ? 0x83 : 0x81;
  c[(*at)++] = 0xec;
  for (unsigned k = 0; k < (bytes < 128 ? 1u : 4u); k++)
    c[(*at)++] = (unsigned char)(bytes >> 8 * k);
}
static void grow(void *context, unsigned function, Claim *c) {
  (void)context;
  if (function != 1)
    return;
  Decoded d;
  uint32_t at = 0, from = 0, pushed = 0, words = 0;
  while (from < c->block[0]) {
    unsigned n = decode(c->code + from, c->size - from, &d);
    REQUIRE(n);
    if (d.op == D_PUSH) {
      memcpy(grown.code + at, c->code + from, n);
      at += n;
      pushed++;
    } else if (d.op == D_SUB)
      words += (uint32_t)d.b.value / 8;
    from += n;
  }
  words += pushed;
  REQUIRE(words % 2 && words < frame_words);
  uint32_t left = 8 * (frame_words - pushed);
  for (; left > LARGEST; left -= PAGE) {
    take_steps(&at, PAGE);
    memcpy(grown.code + at, "\x48\x89\x04\x24", 4);
    at += 4;
  }
  if (left)
    take_steps(&at, left);
  uint32_t moved = at - from, more = frame_words - words;
  REQUIRE(c->size + moved <= sizeof grown.code && c->nlinks <= 32 &&
          c->blocks < 8 && c->values <= 1024 && c->nglobal <= 1024 &&
          c->blocks * c->words <= 128);
  memcpy(grown.code + at, c->code + from, c->size - from);
  unsigned ends = 0;
  for (unsigned n; from < c->block[c->blocks]; from += n) {
    n = decode(c->code + from, c->size - from, &d);
    REQUIRE(n);
    if (d.op == D_ADD && d.a.at == AT_REG && d.a.reg == 4) {
      uint32_t up = 8 * (frame_words - pushed);
      REQUIRE(n == 7); /* room for any distance */
      for (unsigned k = 0; k < 4; k++)
        grown.code[from + moved + 3 + k] = (unsigned char)(up >> 8 * k);
      ends++;
    }
  }
  REQUIRE(ends);
  for (uint32_t k = 0; k < c->nlinks; k++)
    grown.link[k] = (Link){c->links[k].at + moved, c->links[k].target};
  for (uint32_t k = 0; k <= c->blocks; k++)
    grown.block[k] = c->block[k] + moved;
  for (uint32_t k = 0; k < c->values; k++)
    grown.place[k] = c->place[k] + (c->place[k] >= PLACE_FRAME ? more : 0);
  REQUIRE(c->turn && !c->nsteady);
  memcpy(grown.turn, c->turn, c->blocks * sizeof *c->turn);
  if (c->nglobal)
    memcpy(grown.global, c->global, c->nglobal * sizeof *c->global);
  if (c->words)
    memcpy(grown.live, c->live, (size_t)c->blocks * c->words * sizeof *c->live);
  grown.claim = *c;
  /* The workspace that these belong to is gone when the claim is read. */
  REQUIRE(!c->omit && !c->known && !c->nfacts);
  grown.claim.code = grown.code;
  grown.claim.size = c->size + moved;
  grown.claim.links = grown.link;
  grown.claim.block = grown.block;
  grown.claim.turn = grown.turn;
  grown.claim.place = grown.place;
  grown.claim.global = grown.global;
  grown.claim.live = grown.live;
}
/* The code that `grow` made, where it can run. */
static const unsigned char *placed(void) {
  static unsigned char *at;
  enum { ROOM = 2 * PAGE };
  if (!at)
    at = mmap(NULL, ROOM, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
              -1, 0);
  REQUIRE(at != MAP_FAILED && !mprotect(at, ROOM, PROT_READ | PROT_WRITE));
  memcpy(at, grown.code, grown.claim.size);
  /* Where version 2 of the runtime has its routines. */
  static const uint32_t routine[ROUTINES] = {0,     0x13f, 0x158,
                                             0x189, 0x1a8, 0x2b4};
  for (uint32_t k = 0; k < grown.claim.nlinks; k++) {
    const Link *l = &grown.link[k];
    uint32_t which = LINK_TRAP - l->target;
    const unsigned char *to =
        loaded.text + (l->target < loaded.functions ? loaded.entry[l->target]
                       : which == ROUTINE_TRAP
                           ? (uint32_t)loaded.size
                           : loaded.runtime + routine[which]);
    int64_t distance = to - (at + l->at + 4);
    REQUIRE(distance == (int32_t)distance);
    int32_t field = (int32_t)distance;
    memcpy(at + l->at, &field, sizeof field);
  }
  REQUIRE(!mprotect(at, ROOM, PROT_READ | PROT_EXEC));
  return at;
}
static void limit(unsigned words, bool allowed) {
  length = 0;
  say("struct T{a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,g:u64,h:u64}"
      "fn g(t:T,n:u64)->T{T{a:t.h+n,b:t.a,c:t.b,d:t.c,e:t.d,f:t.e,g:t.f,h:t.g}}"
      "fn f(a:u64)->u64{let mut x=array(u64,20) let mut b=own(u8,9) "
      "let mut s=T{a:a,b:2,c:3,d:4,e:5,f:6,g:7,h:8} x[19]=a s=g(s,len(b)) "
      "region{let c=alloc(u64,3) s=g(s,len(c))} b=own(u8,1000) "
      "s=g(s,len(b)) s.a+s.b*100000+s.h+x[19]}fn main()->u64{f(1)}");
  load();
  Error e = {0};
  Object o;
  Program *p = compile((const unsigned char *)text, length, &e);
  REQUIRE(p);
  frame_words = words;
  Observer watch = {.claimed = grow};
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &o, &e, &watch));
  free_object(&o);
  Layout layout;
  layout_all(&p->ir, &layout);
  Witness *w = witness_open(&p->ir, &layout);
  REQUIRE(w);
  bool accepted = witness_function(w, 1, &grown.claim);
  if (accepted != allowed)
    fprintf(stderr, "%u words: %s\n", words, witness_reason(w));
  REQUIRE(accepted == allowed);
  REQUIRE(allowed || !strcmp(witness_reason(w), "a frame is too large"));
  witness_close(w);
  release(p);
  if (!allowed)
    return;
  /* h, g and f come to the front one after the other. */
  size_t enough =
      sweep_whole(placed(), 6 + 1000 + (7 + 3) * UINT64_C(100000) + 5 + 1);
  /* Its own words, and one below for each call. */
  REQUIRE(enough > 8 * (size_t)words && enough < 8 * (size_t)words + PAGE);
}
/* Code by hand that leaves this much of the stack without a write before it
   calls. The witness refuses more than 4,088 bytes, see forged.c. One word more
   is what this test exists for: it has to see that write land under the guard.
 */
static bool passes_over(unsigned tail) {
  unsigned char code[] = {0x53,                         /* push rbx */
                          0x48, 0x81, 0xec, 0, 0, 0, 0, /* sub rsp, tail */
                          0xe8, 9,    0,    0, 0,       /* call the ret below */
                          0x48, 0x81, 0xc4, 0, 0, 0, 0, /* add rsp, tail */
                          0x5b, 0xc3, 0xc3};
  memcpy(code + 4, &tail, 4);
  memcpy(code + 16, &tail, 4);
  REQUIRE(!mprotect(loaded.text, loaded.room, PROT_READ | PROT_WRITE));
  memcpy(loaded.text, code, sizeof code);
  REQUIRE(!mprotect(loaded.text, loaded.room, PROT_READ | PROT_EXEC));
  bool passed = false;
  for (size_t left = 0; left < 3 * PAGE; left += 8) {
    enter(0, left);
    passed |= !untouched();
    memset(below, FILL, PAGE);
  }
  return passed;
}
int main(void) {
  (void)run_call;
  static unsigned char alternate[1 << 16];
  unsigned char *all = mmap(NULL, (PAGES + 2) * PAGE, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  REQUIRE(all != MAP_FAILED);
  below = all;
  guard = all + PAGE;
  stack = guard + PAGE;
  memset(below, FILL, PAGE);
  if (mprotect(guard, PAGE, PROT_NONE))
    REQUIRE(false);
  stack_t other = {.ss_sp = alternate, .ss_size = sizeof alternate};
  struct sigaction action = {.sa_sigaction = on_fault,
                             .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER};
  /* macOS says of a page without access that it is a fault of the bus. */
  REQUIRE(!sigaltstack(&other, NULL) && !sigaction(SIGSEGV, &action, NULL) &&
          !sigaction(SIGBUS, &action, NULL));
  for (unsigned names = 0; names < 12; names++) {
    frames(names, 0, 3, false);
    frames(names, 2, 1, true);
  }
  /* Every frame there is around one page. */
  for (unsigned names = 300; names < 332; names++)
    frames(names, 28, 1, names % 2);
  frames(380, 28, 3, true);
  static const unsigned sizes[] = {1, 9, 500, 1015, 2040, 4080};
  for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++)
    for (unsigned n = 0; n < (k < 2 ? 4u : 16u); n++)
      arrays(sizes[k] + n, n % 2);
  aggregates(12);
  aggregates(60);
  /* The largest frame that is aligned, one that ends on a page, and one that
     is too large. */
  limit(FRAME_WORDS - 1, true);
  limit(20 * PAGE / 8 - 1, true);
  limit(FRAME_WORDS + 1, false);
  /* The largest that may stay without a write occurs, and nothing larger. */
  REQUIRE(tails[LARGEST / 8]);
  for (unsigned k = LARGEST / 8 + 1; k <= PAGE / 8; k++)
    REQUIRE(!tails[k]);
  REQUIRE(!passes_over(LARGEST) && passes_over(PAGE));
  printf("entries: %lu, of them stopped at the guard: %lu\n", entries, stops);
  return 0;
}
#endif
