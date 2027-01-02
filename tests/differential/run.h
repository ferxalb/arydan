/* Runs the native code of a program inside the test, without a linker: maps the
   text of an object, resolves its calls and gives each trap to the test. It
   believes the object file, which other tests check. For Linux and macOS on
   x86-64, and elsewhere nothing here can run. */
#ifndef RUN_H
#define RUN_H
#include "../native_host.h"
#include "erydan/ery.h"
#include <string.h>
#if RUNS_NATIVE
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
typedef struct {
  bool trapped;
  uint64_t value;                    /* the whole result register */
  unsigned code, start, end, module; /* module: + 1, or 0 when left out */
  unsigned broken; /* registers that a call must keep and that changed */
  unsigned held;   /* buffers and regions left when the function returned */
  unsigned maps;   /* mappings that the runtime made, */
  unsigned kept;   /* and those that it had not returned at the end */
} Outcome;
typedef struct {
  unsigned char *text;
  size_t size, room;
  uint32_t entry[64]; /* of the first functions */
  uint32_t runtime;   /* its entry */
  uint32_t main;      /* where the runtime calls */
  bool stateful;      /* it has the memory of regions and owners */
  uint32_t further;   /* how much, for the version that it has */
  unsigned functions;
} Loaded;
static jmp_buf run_out;
static Outcome run_outcome;
#define RUN_ALIGNED __attribute__((force_align_arg_pointer))
RUN_ALIGNED static void run_trap(uint32_t a, uint32_t b) {
  run_outcome.trapped = true;
  run_outcome.start = a & 0xfffff;
  run_outcome.code = a >> 20;
  run_outcome.end = b & 0xfffff;
  run_outcome.module = b >> 20;
  longjmp(run_out, 1);
}
/* The state of the runtime, which r15 points to while a program that allocates
   runs. In others r15 holds a pattern like the rest. */
enum { RUN_STATE = 304 + 8 * SOCKETS };
static uint64_t run_state[RUN_STATE / 8];
extern uint64_t run_r15 ASM_NAME(run_r15);
uint64_t run_r15;
/* The first and last steps of the runtime are not a part of a run here, so what
   it does between them is found by where version 2 has it. */
enum {
  RUN_KEPT = 291, /* the routines behind it that keep mappings, which no run
                     here reaches: each one that is asked for is seen */
  RUN_VERSION_2 = 916 + RUN_KEPT,
  RUN_MAP = 0x114,
  RUN_UNMAP = 0x133,
  RUN_CLEANUP = 0x33c,
  RUN_STREAMS = 1082 + RUN_KEPT, /* with the streams, all are further on */
  RUN_FURTHER = 0x3f,
  RUN_ARGUMENTS = 1215 + RUN_KEPT, /* and with arguments or files more so */
  RUN_FILES = 1603 + RUN_KEPT,
  RUN_FARTHER = 0x53,
  /* and sockets put this much between those of arguments and the rest, */
  RUN_NETWORK = 1373,
  RUN_SHUT = 0x5cc /* with a routine here that closes the one that r8 names */
};
/* The mappings it asks for. Each ends where a page without access begins, so
   no element after the last can be reached. */
enum { RUN_MAPS = 4097, RUN_PAGE = 4096 };
static struct {
  unsigned char *at, *base;
  size_t bytes, whole;
} run_mapping[RUN_MAPS];
static unsigned run_held, run_made, run_fail_at; /* 1-based, 0 for never */
static bool run_guarded;
static void run_broken(const char *what) {
  fprintf(stderr, "run: %s\n", what);
  abort();
}
RUN_ALIGNED static uint64_t run_map(uint64_t address, uint64_t bytes) {
  (void)address;
  if (!bytes || run_held == RUN_MAPS)
    run_broken("a mapping is asked for in another way");
  if (++run_made == run_fail_at)
    return (uint64_t)-12; /* ENOMEM */
  size_t whole = (bytes + RUN_PAGE - 1) / RUN_PAGE * RUN_PAGE,
         more = run_guarded ? RUN_PAGE : 0;
  unsigned char *base = mmap(NULL, whole + more, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (base == MAP_FAILED)
    run_broken("the host has no memory");
  if (more && mprotect(base + whole, more, PROT_NONE))
    run_broken("no guard");
  unsigned char *at = more ? base + whole - bytes : base;
  run_mapping[run_held].at = at;
  run_mapping[run_held].base = base;
  run_mapping[run_held].bytes = bytes;
  run_mapping[run_held++].whole = whole + more;
  return (uint64_t)(uintptr_t)at;
}
RUN_ALIGNED static uint64_t run_unmap(uint64_t address, uint64_t bytes) {
  for (unsigned k = 0; k < run_held; k++)
    if ((uint64_t)(uintptr_t)run_mapping[k].at == address) {
      if (run_mapping[k].bytes != bytes)
        run_broken("a mapping is released in part");
      munmap(run_mapping[k].base, run_mapping[k].whole);
      run_mapping[k] = run_mapping[--run_held];
      return 0;
    }
  run_broken("what is released is no mapping");
  return 0;
}
/* The transfers of a program, which go to the host of the test. */
static const Host *run_host;
static uint64_t run_transfer(int stream, unsigned char *at, uint64_t n) {
  if (!n)
    return 0;
  if (!run_host)
    run_broken("a stream is used that is not there");
  uint64_t moved =
      stream == STREAM_IN
          ? run_host->read(run_host->context, at, (size_t)n)
          : run_host->write(run_host->context, (Stream)stream, at, (size_t)n);
  return moved;
}
RUN_ALIGNED static uint64_t run_read(unsigned char *at, uint64_t n) {
  return run_transfer(STREAM_IN, at, n);
}
RUN_ALIGNED static uint64_t run_write(unsigned char *at, uint64_t n) {
  return run_transfer(STREAM_OUT, at, n);
}
RUN_ALIGNED static uint64_t run_error(unsigned char *at, uint64_t n) {
  return run_transfer(STREAM_ERR, at, n);
}
/* The arguments and files of a program, which also come from the test. What a
   routine has to say of them is worked out here from its contract. */
static const Grants *run_grants;
static uint64_t run_said(AccessOutcome what, uint64_t count) {
  return (uint64_t)what << OUTCOME_SHIFT | count;
}
RUN_ALIGNED static uint64_t run_count(void) {
  if (!run_grants)
    run_broken("arguments are asked for that are not there");
  return run_grants->count;
}
RUN_ALIGNED static uint64_t run_argument(uint64_t index, unsigned char *to,
                                         uint64_t n) {
  if (index >= run_count())
    return run_said(OUTCOME_MISSING, 0);
  const Argument *a = &run_grants->arguments[index];
  if (a->n > ARGUMENT_BYTES)
    return run_said(OUTCOME_LARGE, 0);
  if (a->n > n)
    return run_said(OUTCOME_SMALL, a->n);
  if (a->n)
    memcpy(to, a->bytes, a->n);
  return run_said(OUTCOME_OK, a->n);
}
static bool run_name(const unsigned char *path, uint64_t named,
                     char name[FILE_NAME_BYTES + 1]) {
  if (!run_grants || !run_grants->files)
    run_broken("files are asked for that are not there");
  if (named < 1 || named > FILE_NAME_BYTES || memchr(path, 0, named) ||
      memchr(path, '/', named))
    return false;
  memcpy(name, path, named);
  name[named] = 0;
  return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}
RUN_ALIGNED static uint64_t run_read_file(const unsigned char *path,
                                          uint64_t named, unsigned char *to,
                                          uint64_t n) {
  char name[FILE_NAME_BYTES + 1];
  if (!run_name(path, named, name))
    return run_said(OUTCOME_INVALID, 0);
  const Files *f = run_grants->files;
  Moved m = f->read(f->context, name, to, (size_t)n);
  return run_said(m.outcome, m.count);
}
RUN_ALIGNED static uint64_t run_create_file(const unsigned char *path,
                                            uint64_t named,
                                            const unsigned char *from,
                                            uint64_t n) {
  char name[FILE_NAME_BYTES + 1];
  if (!run_name(path, named, name))
    return run_said(OUTCOME_INVALID, 0);
  const Files *f = run_grants->files;
  Moved m = f->create(f->context, name, from, (size_t)n);
  return run_said(m.outcome, m.count);
}
/* The sockets of a program. The places are those of the state of the runtime,
   whose drop and leave ask for them, with the number of a place in each instead
   of a descriptor. */
enum { RUN_PLACES = 304 };
#define RUN_BEGUN UINT32_C(0x80000000)
static uint32_t *run_place(unsigned k) {
  return (uint32_t *)run_state + RUN_PLACES / 4 + 2 * k;
}
static uint64_t run_net(NetAnswer said) {
  return (uint64_t)said.outcome << OUTCOME_SHIFT | said.count;
}
static const Net *run_wire(void) {
  if (!run_grants || !run_grants->net)
    run_broken("a socket is asked for that is not there");
  return run_grants->net;
}
/* How far the first byte of a cell is from the first block, and 1 more, or 0.
 */
static uint32_t run_cell(const unsigned char *cell, uint64_t n) {
  const uint64_t far = (uint64_t)(uintptr_t)cell - run_state[0] - 65536;
  return !n || !run_state[0] || far >= UINT64_C(4096) * 1024
             ? 0
             : (uint32_t)far + 1;
}
/* The place with that number, or SOCKETS. */
static unsigned run_find(uint32_t number) {
  unsigned k = 0;
  while (k < SOCKETS && run_place(k)[1] != number)
    k++;
  return k;
}
static void run_keep(unsigned k, uint32_t number, bool begun) {
  run_place(k)[0] = k | (begun ? RUN_BEGUN : 0);
  run_place(k)[1] = number;
}
RUN_ALIGNED static uint64_t run_clock(void) {
  return run_wire()->now(run_wire()->context);
}
RUN_ALIGNED static uint64_t run_listen(uint64_t endpoint,
                                       const unsigned char *cell, uint64_t n) {
  const uint32_t number = run_cell(cell, n);
  const Net *net = run_wire();
  if (!number || endpoint >> 48)
    return run_net((NetAnswer){NET_INVALID, 0});
  if (run_find(number) < SOCKETS)
    return run_net((NetAnswer){NET_BUSY, 0});
  const unsigned k = run_find(0);
  if (k == SOCKETS)
    return run_net((NetAnswer){NET_EXHAUSTED, 0});
  const NetAnswer said = net->listen(net->context, k, endpoint);
  if (said.outcome == NET_OK)
    run_keep(k, number, false);
  return run_net(said);
}
RUN_ALIGNED static uint64_t run_connect(uint64_t endpoint,
                                        const unsigned char *cell, uint64_t n) {
  const uint32_t number = run_cell(cell, n);
  const Net *net = run_wire();
  if (!number || endpoint >> 48)
    return run_net((NetAnswer){NET_INVALID, 0});
  unsigned k = run_find(number);
  const bool begun = k < SOCKETS;
  if (begun && !(run_place(k)[0] & RUN_BEGUN))
    return run_net((NetAnswer){NET_BUSY, 0});
  if (!begun && (k = run_find(0)) == SOCKETS)
    return run_net((NetAnswer){NET_EXHAUSTED, 0});
  const NetAnswer said = net->connect(net->context, k, endpoint, begun);
  if (said.outcome == NET_OK || said.outcome == NET_AGAIN)
    run_keep(k, number, said.outcome == NET_AGAIN);
  else
    run_place(k)[0] = run_place(k)[1] = 0;
  return run_net(said);
}
static uint64_t run_have(const unsigned char *cell, uint64_t n, unsigned *k) {
  const uint32_t number = run_cell(cell, n);
  *k = SOCKETS;
  if (!number)
    return run_net((NetAnswer){NET_INVALID, 0});
  *k = run_find(number);
  return run_net((NetAnswer){*k < SOCKETS ? NET_OK : NET_MISSING, 0});
}
static uint64_t run_wait(uint64_t until, const unsigned char *cell, uint64_t n,
                         unsigned char wants) {
  unsigned k;
  const uint64_t bad = run_have(cell, n, &k);
  const Net *net = run_wire();
  if (bad)
    return bad;
  NetAsk one = {k, wants, 0};
  return run_net(
      (NetAnswer){net->wait(net->context, &one, 1, until).outcome, 0});
}
RUN_ALIGNED static uint64_t run_any(uint64_t until, unsigned char *cells,
                                    uint64_t n) {
  const uint32_t number = run_cell(cells, n);
  const Net *net = run_wire();
  NetAsk asked[SOCKETS];
  unsigned count = 0;
  if (!number)
    return run_net((NetAnswer){NET_INVALID, 0});
  for (unsigned k = 0; k < SOCKETS; k++) {
    const uint32_t at = run_place(k)[1] - number;
    if (run_place(k)[1] && at < n && cells[at] & 3)
      asked[count++] = (NetAsk){k, cells[at] & 3, 0};
  }
  if (!count)
    return run_net((NetAnswer){NET_MISSING, 0});
  const NetAnswer said = net->wait(net->context, asked, count, until);
  for (unsigned k = 0; k < count; k++)
    if (said.outcome == NET_OK || said.outcome == NET_EXPIRED)
      cells[run_place(asked[k].place)[1] - number] = asked[k].ready;
  return run_net(said);
}
RUN_ALIGNED static uint64_t
run_readable(uint64_t until, const unsigned char *cell, uint64_t n) {
  return run_wait(until, cell, n, NET_TO_RECEIVE);
}
RUN_ALIGNED static uint64_t
run_writable(uint64_t until, const unsigned char *cell, uint64_t n) {
  return run_wait(until, cell, n, NET_TO_SEND);
}
RUN_ALIGNED static uint64_t run_accept(const unsigned char *from, uint64_t m,
                                       const unsigned char *cell, uint64_t n) {
  unsigned listener;
  const uint64_t bad = run_have(from, m, &listener);
  const Net *net = run_wire();
  if (bad)
    return bad;
  const uint32_t number = run_cell(cell, n);
  if (!number)
    return run_net((NetAnswer){NET_INVALID, 0});
  if (run_find(number) < SOCKETS)
    return run_net((NetAnswer){NET_BUSY, 0});
  const unsigned k = run_find(0);
  if (k == SOCKETS)
    return run_net((NetAnswer){NET_EXHAUSTED, 0});
  const NetAnswer said = net->accept(net->context, listener, k);
  if (said.outcome == NET_OK)
    run_keep(k, number, false);
  return run_net(said);
}
RUN_ALIGNED static uint64_t run_receive(const unsigned char *cell, uint64_t m,
                                        unsigned char *to, uint64_t n) {
  unsigned k;
  const uint64_t bad = run_have(cell, m, &k);
  const Net *net = run_wire();
  return bad  ? bad
         : !n ? 0
              : run_net(net->receive(net->context, k, to, (size_t)n));
}
RUN_ALIGNED static uint64_t run_send(const unsigned char *cell, uint64_t m,
                                     const unsigned char *from, uint64_t n) {
  unsigned k;
  const uint64_t bad = run_have(cell, m, &k);
  const Net *net = run_wire();
  return bad  ? bad
         : !n ? 0
              : run_net(net->send(net->context, k, from, (size_t)n));
}
RUN_ALIGNED static uint64_t run_shut_place(uint32_t *at) {
  const unsigned k = at[0] & ~RUN_BEGUN;
  const Net *net = run_wire();
  at[0] = at[1] = 0;
  return net->close(net->context, k).outcome == NET_OK ? 0 : (uint64_t)-5;
}
RUN_ALIGNED static uint64_t run_close(const unsigned char *cell, uint64_t n) {
  unsigned k;
  const uint64_t bad = run_have(cell, n, &k);
  if (bad)
    return bad;
  return run_shut_place(run_place(k)) ? run_net((NetAnswer){NET_FAILED, 0}) : 0;
}
/* What drop calls, with the place in r8, which it needs again. */
void run_shut(void) ASM_NAME(run_shut);
extern uint64_t (*run_shut_to)(uint32_t *) ASM_NAME(run_shut_to);
uint64_t (*run_shut_to)(uint32_t *) = run_shut_place;
__asm__(ASM_FUNCTION(run_shut) "push %r8\nmov %r8,%rdi\ncall "
                               "*run_shut_to(%rip)\npop %r8\nret\n" ASM_END(
                                   run_shut));
/* A trap or the end of a process closes what is open, which the system does for
   the real one. */
static void run_close_all(void) {
  for (unsigned k = 0; k < SOCKETS; k++)
    if (run_place(k)[1])
      run_shut_place(run_place(k));
}
/* Calls a function with eight arguments and everything else in registers set to
   patterns, and counts the kept registers that came back changed. */
uint64_t run_probe(const void *function, const uint64_t *arguments,
                   unsigned *broken) ASM_NAME(run_probe);
__asm__(ASM_FUNCTION(
    run_probe) "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush "
               "%r15\n"
               "push %rdx\n"
               "mov %rdi,%r11\nmov %rsi,%r10\n"
               "pushq 56(%r10)\npushq 48(%r10)\n"
               "mov $0x1111111111111111,%rbx\nmov $0x2222222222222222,%rbp\n"
               "mov $0x3333333333333333,%r12\nmov $0x4444444444444444,%r13\n"
               "mov $0x5555555555555555,%r14\nmov run_r15(%rip),%r15\n"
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
               "xor %esi,%esi\nmov run_r15(%rip),%rdx\ncmp %rdx,%r15\n"
               "setne %sil\nadd %esi,%ecx\n"
               "pop %rdx\nmov %ecx,(%rdx)\n"
               "pop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop "
               "%rbx\nret\n" ASM_END(run_probe));

static uint64_t run_get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  memcpy(&v, at, bytes);
  return v;
}
/* A jump to a routine of the test, wherever that is. */
enum { RUN_JUMP = 12, RUN_JUMPS = 64, RUN_WAYS = 17 };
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
         need = (size + (RUN_JUMPS + 1 + RUN_WAYS) * RUN_JUMP + 4095) &
                ~(size_t)4095;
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
  const char *names = (const char *)b + run_get(table + 256 + 24, 8);
  uint64_t trap_symbol = 1;
  while (strcmp(names + run_get(symbols + 24 * trap_symbol, 4), "ery_trap"))
    if (++trap_symbol >= count)
      return false;
  l->runtime = (uint32_t)run_get(symbols + 24 * (count - 1) + 8, 8);
  size_t runtime = size - l->runtime;
  const bool network = runtime == RUN_ARGUMENTS + RUN_NETWORK ||
                       runtime == RUN_FILES + RUN_NETWORK;
  runtime -= network ? RUN_NETWORK : 0;
  const bool grants = runtime == RUN_ARGUMENTS || runtime == RUN_FILES;
  l->stateful = runtime == RUN_VERSION_2 || runtime == RUN_STREAMS || grants;
  l->further = runtime == RUN_STREAMS ? RUN_FURTHER : grants ? RUN_FARTHER : 0;
  void (*report)(uint32_t, uint32_t) = run_trap;
  uint64_t (*map)(uint64_t, uint64_t) = run_map,
                            (*unmap)(uint64_t, uint64_t) = run_unmap;
  const void *to_c;
  memcpy(&to_c, &report, sizeof to_c);
  run_jump(l->text + run_get(symbols + 24 * trap_symbol + 8, 8), to_c);
  if (l->stateful) {
    memcpy(&to_c, &map, sizeof to_c);
    run_jump(l->text + l->runtime + l->further + RUN_MAP, to_c);
    memcpy(&to_c, &unmap, sizeof to_c);
    run_jump(l->text + l->runtime + l->further + RUN_UNMAP, to_c);
  }
  if (network) {
    void (*shut)(void) = run_shut;
    memcpy(&to_c, &shut, sizeof to_c);
    run_jump(l->text + l->runtime + RUN_SHUT, to_c);
  }
  for (unsigned k = 0; k < replaced && k < RUN_JUMPS; k++)
    if (instead[k])
      run_jump(l->text + size + (k + 1) * RUN_JUMP, instead[k]);
  /* The routines of the streams are too short for a jump, so calls of them go
     to one behind the text, and so do those of arguments, files and sockets. */
  static const char *const way[RUN_WAYS] = {
      "ery_read",     "ery_write",     "ery_error",       "ery_count",
      "ery_argument", "ery_read_file", "ery_create_file", "ery_clock",
      "ery_listen",   "ery_connect",   "ery_wait",        "ery_readable",
      "ery_writable", "ery_accept",    "ery_receive",     "ery_send",
      "ery_close"};
  uint64_t (*const transfer[3])(unsigned char *,
                                uint64_t) = {run_read, run_write, run_error};
  uint64_t (*const count_of)(void) = run_count,
                   (*const argument_of)(uint64_t, unsigned char *, uint64_t) =
                       run_argument,
                   (*const read_of)(const unsigned char *, uint64_t,
                                    unsigned char *, uint64_t) = run_read_file,
                   (*const create_of)(const unsigned char *, uint64_t,
                                      const unsigned char *, uint64_t) =
                       run_create_file;
  const void *goes[RUN_WAYS];
  memcpy(goes, transfer, sizeof transfer);
  memcpy(goes + 3, &count_of, sizeof *goes);
  memcpy(goes + 4, &argument_of, sizeof *goes);
  memcpy(goes + 5, &read_of, sizeof *goes);
  memcpy(goes + 6, &create_of, sizeof *goes);
  uint64_t (*const at_endpoint[])(uint64_t, const unsigned char *, uint64_t) = {
      run_listen, run_connect, run_readable, run_writable};
  uint64_t (*const any_of)(uint64_t, unsigned char *, uint64_t) = run_any;
  uint64_t (*const clock)(void) = run_clock,
                   (*const accept_of)(const unsigned char *, uint64_t,
                                      const unsigned char *, uint64_t) =
                       run_accept,
                   (*const receive_of)(const unsigned char *, uint64_t,
                                       unsigned char *, uint64_t) = run_receive,
                   (*const send_of)(const unsigned char *, uint64_t,
                                    const unsigned char *, uint64_t) = run_send,
                   (*const close_of)(const unsigned char *, uint64_t) =
                       run_close;
  memcpy(goes + 7, &clock, sizeof *goes);
  memcpy(goes + 8, at_endpoint, 2 * sizeof *goes);
  memcpy(goes + 10, &any_of, sizeof *goes);
  memcpy(goes + 11, at_endpoint + 2, 2 * sizeof *goes);
  memcpy(goes + 13, &accept_of, sizeof *goes);
  memcpy(goes + 14, &receive_of, sizeof *goes);
  memcpy(goes + 15, &send_of, sizeof *goes);
  memcpy(goes + 16, &close_of, sizeof *goes);
  uint64_t way_symbol[RUN_WAYS] = {0};
  for (unsigned k = 0; k < RUN_WAYS; k++) {
    run_jump(l->text + size + (RUN_JUMPS + 1 + k) * RUN_JUMP, goes[k]);
    for (uint64_t j = trap_symbol; j < count; j++)
      if (!strcmp(names + run_get(symbols + 24 * j, 4), way[k]))
        way_symbol[k] = j;
  }
  l->functions = trap_symbol - 1 < 64 ? (unsigned)trap_symbol - 1 : 64;
  for (unsigned k = 0; k < l->functions; k++)
    l->entry[k] = (uint32_t)run_get(symbols + 24 * (k + 1) + 8, 8);
  const unsigned char *r = b + run_get(rela + 24, 8);
  for (uint64_t n = run_get(rela + 32, 8) / 24; n > 0; n--, r += 24) {
    uint64_t at = run_get(r, 8), symbol = run_get(r + 12, 4);
    uint64_t to = run_get(symbols + 24 * symbol + 8, 8);
    if (symbol < trap_symbol && symbol - 1 < replaced && instead[symbol - 1])
      to = size + symbol * RUN_JUMP;
    for (unsigned k = 0; k < RUN_WAYS; k++)
      if (symbol == way_symbol[k])
        to = size + (RUN_JUMPS + 1 + k) * RUN_JUMP;
    l->main = (uint32_t)to; /* of the last link, in the end */
    uint32_t distance = (uint32_t)(to - at - 4);
    memcpy(l->text + at, &distance, 4);
  }
  return !mprotect(l->text, l->room, PROT_READ | PROT_EXEC);
}
static Outcome run_call(const Loaded *l, uint32_t entry,
                        const uint64_t arguments[8]) {
  static const uint64_t none[8];
  unsigned broken = 0;
  memset(&run_outcome, 0, sizeof run_outcome);
  memset(run_state, 0, sizeof run_state);
  run_made = 0;
  run_r15 = l->stateful ? (uint64_t)(uintptr_t)run_state
                        : UINT64_C(0x6666666666666666);
  if (!setjmp(run_out)) {
    uint64_t value = run_probe(l->text + entry, arguments, &broken);
    run_outcome.value = value;
    run_outcome.broken = broken;
    run_outcome.held = (unsigned)run_state[2] + (unsigned)run_state[4];
  }
  if (l->stateful && run_grants && run_grants->net)
    run_close_all();
  if (l->stateful)
    run_probe(l->text + l->runtime + l->further + RUN_CLEANUP, none, &broken);
  run_outcome.maps = run_made;
  run_outcome.kept = run_held;
  return run_outcome;
}
#endif
#endif
