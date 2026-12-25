/* What native code does to the stack below it. A stack of its own has one page
   without access under it, and under that a page that must never change. Every
   function is entered at every distance from the guard. Either there is room,
   and it returns or traps, or the first access outside the stack is one to the
   guard. For Linux on x86-64, and elsewhere there is nothing to run. */
/* For the registers in a signal context. */
#define _GNU_SOURCE
#include "../differential/run.h"
#include <stdio.h>
#if !RUNS_NATIVE
int main(void) {
  puts("guard: not run on this host");
  return 0;
}
#else
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <ucontext.h>
#include <unistd.h>
enum { PAGE = 4096, PAGES = 20, LARGEST = PAGE - 8, FILL = 0xa5 };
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
                     unsigned char *top);
void guard_left(void);
unsigned char *guard_home;
unsigned guard_trapped;
__asm__(".pushsection .text\n.globl guard_enter\n.type "
        "guard_enter,@function\nguard_enter:\n"
        "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush %r15\n"
        "mov %rsp,guard_home(%rip)\n"
        "mov %rdi,%r11\nmov %rsi,%r10\nlea 8(%rdx),%rsp\n"
        "mov 48(%r10),%rax\nmov %rax,(%rsp)\n"
        "mov 56(%r10),%rax\nmov %rax,8(%rsp)\n"
        "mov (%r10),%rdi\nmov 8(%r10),%rsi\nmov 16(%r10),%rdx\n"
        "mov 24(%r10),%rcx\nmov 32(%r10),%r8\nmov 40(%r10),%r9\n"
        "call *%r11\n"
        "1: mov guard_home(%rip),%rsp\n"
        "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop %rbx\nret\n"
        ".globl guard_left\n.type guard_left,@function\nguard_left:\n"
        "movl $1,guard_trapped(%rip)\njmp 1b\n"
        ".size guard_enter,.-guard_enter\n.popsection\n");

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
  memcpy(&state->uc_mcontext.gregs[REG_RIP], &left, sizeof left);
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
  REQUIRE(p && emit_native(p, find_target("x86_64-linux"), &o, &e));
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
  say("fn f0%sa^h}fn f1%s%s}", head, head, traps ? "a/(b^b)" : "b");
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
  REQUIRE(!sigaltstack(&other, NULL) && !sigaction(SIGSEGV, &action, NULL));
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
  /* The largest that may stay without a write occurs, and nothing larger. */
  REQUIRE(tails[LARGEST / 8]);
  for (unsigned k = LARGEST / 8 + 1; k <= PAGE / 8; k++)
    REQUIRE(!tails[k]);
  REQUIRE(!passes_over(LARGEST) && passes_over(PAGE));
  printf("entries: %lu, of them stopped at the guard: %lu\n", entries, stops);
  return 0;
}
#endif
