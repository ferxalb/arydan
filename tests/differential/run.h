/* Runs the native code of a program inside the test, without a linker: maps the
   text of an object, resolves its calls and gives each trap to the test. It
   believes the object file, which other tests check. For Linux on x86-64, and
   elsewhere nothing here can run. */
#ifndef RUN_H
#define RUN_H
#include "erydan/ery.h"
#include <string.h>
#if defined(__linux__) && defined(__x86_64__)
#define RUNS_NATIVE 1
#include <setjmp.h>
#include <sys/mman.h>
typedef struct {
  bool trapped;
  uint64_t value;                    /* the whole result register */
  unsigned code, start, end, module; /* module: + 1, or 0 when left out */
  unsigned broken; /* registers that a call must keep and that changed */
} Outcome;
typedef struct {
  unsigned char *text;
  size_t size, room;
  uint32_t entry[64]; /* of the first functions */
  unsigned functions;
} Loaded;
static jmp_buf run_out;
static Outcome run_outcome;
static void run_trap(uint32_t a, uint32_t b) {
  run_outcome.trapped = true;
  run_outcome.start = a & 0xfffff;
  run_outcome.code = a >> 20;
  run_outcome.end = b & 0xfffff;
  run_outcome.module = b >> 20;
  longjmp(run_out, 1);
}
/* Calls a function with eight arguments and everything else in registers set to
   patterns, and counts the kept registers that came back changed. */
uint64_t run_probe(const void *function, const uint64_t *arguments,
                   unsigned *broken);
__asm__(".text\n.globl run_probe\n.type run_probe,@function\nrun_probe:\n"
        "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush %r15\n"
        "push %rdx\n"
        "mov %rdi,%r11\nmov %rsi,%r10\n"
        "pushq 56(%r10)\npushq 48(%r10)\n"
        "mov $0x1111111111111111,%rbx\nmov $0x2222222222222222,%rbp\n"
        "mov $0x3333333333333333,%r12\nmov $0x4444444444444444,%r13\n"
        "mov $0x5555555555555555,%r14\nmov $0x6666666666666666,%r15\n"
        "mov (%r10),%rdi\nmov 8(%r10),%rsi\nmov 16(%r10),%rdx\n"
        "mov 24(%r10),%rcx\nmov 32(%r10),%r8\nmov 40(%r10),%r9\n"
        "mov $0x7777777777777777,%rax\nmov %rax,%r10\n"
        "call *%r11\n"
        "add $16,%rsp\n"
        "xor %ecx,%ecx\n"
        "mov $0x1111111111111111,%rdx\ncmp %rdx,%rbx\nsetne %cl\n"
        "xor %esi,%esi\nmov $0x2222222222222222,%rdx\ncmp %rdx,%rbp\n"
        "setne %sil\nadd %esi,%ecx\n"
        "xor %esi,%esi\nmov $0x3333333333333333,%rdx\ncmp %rdx,%r12\n"
        "setne %sil\nadd %esi,%ecx\n"
        "xor %esi,%esi\nmov $0x4444444444444444,%rdx\ncmp %rdx,%r13\n"
        "setne %sil\nadd %esi,%ecx\n"
        "xor %esi,%esi\nmov $0x5555555555555555,%rdx\ncmp %rdx,%r14\n"
        "setne %sil\nadd %esi,%ecx\n"
        "xor %esi,%esi\nmov $0x6666666666666666,%rdx\ncmp %rdx,%r15\n"
        "setne %sil\nadd %esi,%ecx\n"
        "pop %rdx\nmov %ecx,(%rdx)\n"
        "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop %rbx\nret\n"
        ".size run_probe,.-run_probe\n");

static uint64_t run_get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  memcpy(&v, at, bytes);
  return v;
}
/* A jump to a routine of the test, wherever that is. */
enum { RUN_JUMP = 12, RUN_JUMPS = 64 };
static void run_jump(unsigned char *at, const void *to) {
  static const unsigned char code[RUN_JUMP] = {0x48, 0xb8, 0, 0, 0,    0,
                                               0,    0,    0, 0, 0xff, 0xe0};
  memcpy(at, code, sizeof code);
  memcpy(at + 2, &to, sizeof to);
}
/* Maps the text. `instead` may replace callees, by function, with routines of
   the test. Reuses the memory of the last program. */
static bool run_load(Loaded *l, const Object *o, const void *const *instead,
                     unsigned replaced) {
  const unsigned char *b = o->bytes, *table = b + run_get(b + 40, 8),
                      *text = table + 64, *rela = table + 128,
                      *symbols = b + run_get(table + 192 + 24, 8);
  size_t size = run_get(text + 32, 8),
         need = (size + (RUN_JUMPS + 1) * RUN_JUMP + 4095) & ~(size_t)4095;
  uint64_t count = run_get(table + 192 + 32, 8) / 24;
  if (need > l->room) {
    if (l->text)
      munmap(l->text, l->room);
    l->room = need;
    l->text = mmap(NULL, need, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (l->text == MAP_FAILED)
      return false;
  } else if (mprotect(l->text, l->room, PROT_READ | PROT_WRITE)) {
    return false;
  }
  l->size = size;
  memcpy(l->text, b + run_get(text + 24, 8), size);
  void (*report)(uint32_t, uint32_t) = run_trap;
  const void *trap;
  memcpy(&trap, &report, sizeof trap);
  run_jump(l->text + size, trap);
  for (unsigned k = 0; k < replaced && k < RUN_JUMPS; k++)
    if (instead[k])
      run_jump(l->text + size + (k + 1) * RUN_JUMP, instead[k]);
  l->functions = count - 3 < 64 ? (unsigned)count - 3 : 64;
  for (unsigned k = 0; k < l->functions; k++)
    l->entry[k] = (uint32_t)run_get(symbols + 24 * (k + 1) + 8, 8);
  const unsigned char *r = b + run_get(rela + 24, 8);
  for (uint64_t n = run_get(rela + 32, 8) / 24; n > 0; n--, r += 24) {
    uint64_t at = run_get(r, 8), symbol = run_get(r + 12, 4);
    uint64_t to = run_get(symbols + 24 * symbol + 8, 8);
    if (symbol == count - 2)
      to = size;
    else if (symbol - 1 < replaced && instead[symbol - 1])
      to = size + symbol * RUN_JUMP;
    uint32_t distance = (uint32_t)(to - at - 4);
    memcpy(l->text + at, &distance, 4);
  }
  return !mprotect(l->text, l->room, PROT_READ | PROT_EXEC);
}
static Outcome run_call(const Loaded *l, uint32_t entry,
                        const uint64_t arguments[8]) {
  unsigned broken = 0;
  memset(&run_outcome, 0, sizeof run_outcome);
  if (!setjmp(run_out)) {
    uint64_t value = run_probe(l->text + entry, arguments, &broken);
    run_outcome.value = value;
    run_outcome.broken = broken;
  }
  return run_outcome;
}
#else
#define RUNS_NATIVE 0
#endif
#endif
