/* How native functions hand values to each other, from both sides. Signatures
   are random mixes of scalars, structs, views, loans and owners. Assembly of
   the test calls a function f with words in the places that
   docs/internals/native.md gives, and reads its results from there. Then a
   stand-in of the test takes the place of f, looks at what g passes on and
   hands results back, with every register that a call may change set to
   something else. What each type has for words is written here as a string and
   not asked of the compiler. For Linux and macOS on x86-64, and elsewhere there
   is nothing to run. */
#include "../differential/run.h"
#include "once.h"
#include <inttypes.h>
#include <stdio.h>
#if !RUNS_NATIVE
int main(void) {
  puts("abi: not run on this host");
  return 0;
}
#else
#include <stdarg.h>
#include <stdlib.h>
enum { IN_REGISTERS = 6, OUT_REGISTERS = 3, WORDS = 96, PARAMETERS = 8 };
static char text[BYTES + 1];
static size_t length;
static unsigned round_;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, round %u\n%s\n", __LINE__, #x,      \
              round_, text);                                                   \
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
static uint64_t seed = 5;
static uint64_t random64(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  return seed ^= seed << 17;
}
static unsigned pick(unsigned n) { return (unsigned)(random64() >> 33) % n; }

/* The words of each type in order: b B h H i I q Q for u8 i8 u16 i16 u32 i32
   u64 i64, t for a bool, P for an address and N for a length. */
static const char declared[] =
    "struct S{a:u8,b:i64}struct T{x:S,y:i16,z:bool}"
    "struct O{n:u32,d:own u8[]}struct U{o:O,e:own i32[],k:i8}\n";
typedef enum { VALUE, OWNER, SHARED, EXCLUSIVE } Sort;
static const struct {
  const char *name, *words;
  Sort sort;
} types[] = {{"u8", "b", VALUE},
             {"i8", "B", VALUE},
             {"u16", "h", VALUE},
             {"i16", "H", VALUE},
             {"u32", "i", VALUE},
             {"i32", "I", VALUE},
             {"u64", "q", VALUE},
             {"i64", "Q", VALUE},
             {"bool", "t", VALUE},
             {"S", "bQ", VALUE},
             {"T", "bQHt", VALUE},
             {"own u16[]", "PN", OWNER},
             {"O", "iPN", OWNER},
             {"U", "iPNPNB", OWNER},
             {"u64[]", "PN", SHARED},
             {"i64[]", "PN", SHARED},
             {"mut u64[]", "PN", EXCLUSIVE},
             {"mut i64[]", "PN", EXCLUSIVE}};
enum { TYPES_OF = sizeof types / sizeof *types, ELEMENTS = 4 };
static uint64_t storage[PARAMETERS][ELEMENTS];
/* A word of a type as every register and frame holds it. */
static uint64_t word(char kind, unsigned parameter, bool real) {
  uint64_t v = pick(4) ? random64() : pick(2) ? 0 : UINT64_MAX;
  switch (kind) {
  case 'b':
    return (uint8_t)v;
  case 'B':
    return (uint64_t)(int64_t)(int8_t)v;
  case 'h':
    return (uint16_t)v;
  case 'H':
    return (uint64_t)(int64_t)(int16_t)v;
  case 'i':
    return (uint32_t)v;
  case 'I':
    return (uint64_t)(int64_t)(int32_t)v;
  case 't':
    return v & 1;
  case 'P': /* an owner that is only handed on is never followed */
    return real ? (uint64_t)(uintptr_t)storage[parameter] : random64();
  case 'N':
    return real ? ELEMENTS : random64();
  default:
    return v;
  }
}

/* Calls a function with `n` words, and takes `m` back. Words on the stack are
   followed by two that nobody may change. */
extern uint64_t abi_words[WORDS] ASM_NAME(abi_words);
extern uint64_t abi_results[WORDS] ASM_NAME(abi_results);
uint64_t abi_words[WORDS], abi_results[WORDS];
uint64_t abi_enter(const void *function, uint64_t stack, uint64_t r15)
    ASM_NAME(abi_enter);
/* The stand-in: what it saw, what it gives and how many of each. */
extern uint64_t abi_seen[WORDS] ASM_NAME(abi_seen);
extern uint64_t abi_given[WORDS] ASM_NAME(abi_given);
extern uint64_t abi_stacked ASM_NAME(abi_stacked);
extern uint64_t abi_returned ASM_NAME(abi_returned);
uint64_t abi_seen[WORDS], abi_given[WORDS], abi_stacked, abi_returned;
void abi_stub(void) ASM_NAME(abi_stub);
__asm__(ASM_FUNCTION(
    abi_enter) "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush "
               "%r15\n"
               "mov %rsp,%rbp\npush %rdx\npush %rsi\n"
               /* the stack: `stack` words, an even number */
               "lea 0(,%rsi,8),%rax\nsub %rax,%rsp\n"
               "mov %rdi,%r11\nmov %rdx,%r15\nmov %rsi,%r10\n"
               "xor %ecx,%ecx\n"
               "1: cmp %r10,%rcx\nje 2f\n"
               "lea abi_words(%rip),%rax\nmov 48(%rax,%rcx,8),%rax\n"
               "mov %rax,(%rsp,%rcx,8)\ninc %rcx\njmp 1b\n"
               "2: mov abi_words(%rip),%rdi\nmov abi_words+8(%rip),%rsi\n"
               "mov abi_words+16(%rip),%rdx\nmov abi_words+24(%rip),%rcx\n"
               "mov abi_words+32(%rip),%r8\nmov abi_words+40(%rip),%r9\n"
               "mov $0x1111,%ebx\nmov $0x2222,%r12d\nmov $0x3333,%r13d\n"
               "mov $0x4444,%r14d\n"
               "call *%r11\n"
               "mov %rax,abi_results(%rip)\nmov %rdx,abi_results+8(%rip)\n"
               "mov %rcx,abi_results+16(%rip)\n"
               "mov -16(%rbp),%r10\nxor %ecx,%ecx\n"
               "3: cmp %r10,%rcx\nje 4f\n"
               "mov (%rsp,%rcx,8),%rax\nlea abi_results(%rip),%rdx\n"
               "mov %rax,24(%rdx,%rcx,8)\ninc %rcx\njmp 3b\n"
               "4: xor $0x1111,%rbx\nxor $0x2222,%r12\nxor $0x3333,%r13\n"
               "xor $0x4444,%r14\nxor -8(%rbp),%r15\n"
               "mov %rbx,%rax\nor %r12,%rax\nor %r13,%rax\nor %r14,%rax\nor "
               "%r15,%rax\n"
               "mov %rbp,%rsp\n"
               "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop "
               "%rbx\nret\n" ASM_END(abi_enter) ASM_FUNCTION(
                   abi_stub) "mov %rdi,abi_seen(%rip)\nmov "
                             "%rsi,abi_seen+8(%rip)\n"
                             "mov %rdx,abi_seen+16(%rip)\nmov "
                             "%rcx,abi_seen+24(%rip)\n"
                             "mov %r8,abi_seen+32(%rip)\nmov "
                             "%r9,abi_seen+40(%rip)\n"
                             "lea abi_seen(%rip),%r8\nlea "
                             "abi_given(%rip),%r9\nxor %ecx,%ecx\n"
                             "1: cmp abi_stacked(%rip),%rcx\nje 2f\n"
                             "mov 8(%rsp,%rcx,8),%rax\nmov "
                             "%rax,48(%r8,%rcx,8)\n"
                             "movq $-1,8(%rsp,%rcx,8)\n" /* they are the
                                                            callee's to change
                                                          */
                             "inc %rcx\njmp 1b\n"
                             "2: xor %ecx,%ecx\n"
                             "3: cmp abi_returned(%rip),%rcx\nje 4f\n"
                             "mov 24(%r9,%rcx,8),%rax\nmov "
                             "%rax,8(%rsp,%rcx,8)\ninc %rcx\njmp 3b\n"
                             "4: mov (%r9),%rax\nmov 8(%r9),%rdx\nmov "
                             "16(%r9),%rcx\n"
                             "mov $-1,%rsi\nmov %rsi,%rdi\nmov %rsi,%r8\nmov "
                             "%rsi,%r9\n"
                             "mov %rsi,%r10\nmov %rsi,%r11\nret\n" ASM_END(
                                 abi_stub));

typedef struct {
  unsigned type[PARAMETERS], n, first[PARAMETERS], words;
  /* The result: which word of the arguments each of its words is, or one more
     than all of them and an element of a view. */
  char kind[WORDS];
  unsigned from[WORDS], results;
} Probe;
static void expect(Probe *s, char kind, unsigned from) {
  REQUIRE(s->results < WORDS);
  s->kind[s->results] = kind;
  s->from[s->results++] = from;
}
static void whole(Probe *s, unsigned k) {
  const char *w = types[s->type[k]].words;
  for (unsigned n = 0; w[n]; n++)
    expect(s, w[n], s->first[k] + n);
}
enum { ELEMENT = 1000 }; /* + parameter: element 1 of its storage */
/* f hands back every owner, and some of the rest in any order. g does nothing
   but call f. */
static void write_program(Probe *s) {
  memset(s, 0, sizeof *s);
  s->n = pick(PARAMETERS + 1);
  char fields[1600] = "", made[1600] = "", passed[400] = "", head[400] = "";
  size_t nf = 0, nm = 0, np = 0, nh = 0;
  unsigned order[PARAMETERS], count = 0;
  for (unsigned k = 0; k < s->n; k++) {
    s->type[k] = pick(3) ? pick(TYPES_OF) : pick(9);
    s->first[k] = s->words;
    s->words += (unsigned)strlen(types[s->type[k]].words);
    Sort sort = types[s->type[k]].sort;
    nh += (size_t)snprintf(head + nh, sizeof head - nh, "%sp%u:%s",
                           k ? "," : "", k, types[s->type[k]].name);
    np += (size_t)snprintf(passed + np, sizeof passed - np,
                           sort == VALUE   ? "%sp%u"
                           : sort == OWNER ? "%smove(p%u)"
                                           : "%sp%u[..]",
                           k ? "," : "", k);
    if (sort == OWNER || pick(3))
      order[count++] = k;
  }
  for (unsigned k = count; k > 1; k--) {
    unsigned j = pick(k), was = order[k - 1];
    order[k - 1] = order[j];
    order[j] = was;
  }
  for (unsigned n = 0; n < count; n++) {
    unsigned k = order[n];
    Sort sort = types[s->type[k]].sort;
    const char *element = types[s->type[k]].words[0] != 'P'       ? ""
                          : strstr(types[s->type[k]].name, "i64") ? "i64"
                                                                  : "u64";
    nf += (size_t)snprintf(fields + nf, sizeof fields - nf, "%sr%u:%s",
                           n ? "," : "", n,
                           sort <= OWNER ? types[s->type[k]].name : element);
    nm += (size_t)snprintf(made + nm, sizeof made - nm,
                           sort == VALUE   ? "%sr%u:p%u"
                           : sort == OWNER ? "%sr%u:move(p%u)"
                                           : "%sr%u:p%u[1]",
                           n ? "," : "", n, k);
    if (sort <= OWNER)
      whole(s, k);
    else
      expect(s, 'q', ELEMENT + k);
  }
  /* A scalar comes back as itself and not in a struct. */
  bool plain = count == 1 && types[s->type[order[0]]].sort == VALUE;
  length = 0;
  say("%s", declared);
  if (!count)
    say("fn f(%s){}\nfn g(%s){f(%s)}\n", head, head, passed);
  else if (plain)
    say("fn f(%s)->%s{p%u}\nfn g(%s)->%s{f(%s)}\n", head,
        types[s->type[order[0]]].name, order[0], head,
        types[s->type[order[0]]].name, passed);
  else
    say("struct R{%s}\nfn f(%s)->R{R{%s}}\nfn g(%s)->R{f(%s)}\n", fields, head,
        made, head, passed);
  say("fn main()->u64{0}\n");
}
static uint64_t given[WORDS];
static void fill_words(const Probe *s) {
  for (unsigned k = 0; k < PARAMETERS; k++)
    for (unsigned n = 0; n < ELEMENTS; n++)
      storage[k][n] = random64();
  for (unsigned k = 0; k < s->n; k++) {
    const char *w = types[s->type[k]].words;
    for (unsigned n = 0; w[n]; n++)
      given[s->first[k] + n] = word(w[n], k, types[s->type[k]].sort >= SHARED);
  }
}
/* Words beyond those that a call uses, which have to stay as they are. */
enum { SPARE = 2 };
static uint64_t canary[WORDS];
static unsigned over(unsigned n, unsigned registers) {
  return n > registers ? n - registers : 0;
}
static void enter(const Loaded *l, unsigned function, const Probe *s) {
  unsigned in = over(s->words, IN_REGISTERS),
           out = over(s->results, OUT_REGISTERS), room = in > out ? in : out,
           stack = (room + SPARE + 1) & ~1u;
  for (unsigned k = 0; k < WORDS; k++)
    abi_words[k] = canary[k] = random64();
  memcpy(abi_words, given, s->words * sizeof *given);
  uint64_t r15 = l->stateful ? (uint64_t)(uintptr_t)run_state : random64();
  REQUIRE(!abi_enter(l->text + l->entry[function], stack, r15));
  for (unsigned k = room; k < stack; k++)
    REQUIRE(abi_results[OUT_REGISTERS + k] == canary[IN_REGISTERS + k]);
}
static unsigned long words, stacked;
static void round_trip(void) {
  static Loaded direct, watched;
  Probe s;
  write_program(&s);
  Error e = {0};
  Object o;
  Program *p = compile((const unsigned char *)text, length, &e);
  if (!p || !emit_once(p, find_target("x86_64-linux"), &o, &e))
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p && o.size);
  void (*stub)(void) = abi_stub;
  const void *instead[1];
  memcpy(instead, &stub, sizeof stub);
  REQUIRE(run_load(&direct, &o, NULL, 0) && run_load(&watched, &o, instead, 1));
  for (unsigned times = 0; times < 4; times++) {
    /* f by itself, and g with the real f. */
    for (unsigned function = 0; function < 2; function++) {
      fill_words(&s);
      enter(&direct, function, &s);
      for (unsigned k = 0; k < s.results; k++)
        REQUIRE(abi_results[k] == (s.from[k] < ELEMENT
                                       ? given[s.from[k]]
                                       : storage[s.from[k] - ELEMENT][1]));
    }
    /* g with the stand-in, which gives back words of its own. */
    fill_words(&s);
    for (unsigned k = 0; k < WORDS; k++)
      abi_given[k] = k < s.results ? word(s.kind[k], 0, false) : random64();
    abi_stacked = over(s.words, IN_REGISTERS);
    abi_returned = over(s.results, OUT_REGISTERS);
    enter(&watched, 1, &s);
    REQUIRE(!memcmp(abi_seen, given, s.words * sizeof *given));
    REQUIRE(!memcmp(abi_results, abi_given, s.results * sizeof *given));
    words += s.words + s.results;
    stacked += abi_stacked + abi_returned;
  }
  free_object(&o);
  release(p);
}
int main(void) {
  (void)run_call;
  for (round_ = 0; round_ < 12000; round_++)
    round_trip();
  REQUIRE(stacked > 100000);
  printf("signatures: %u, words checked: %lu, of them on the stack: %lu\n",
         round_, words, stacked);
  return 0;
}
#endif
