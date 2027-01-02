/* What a library has besides its functions: for each function that it exports
   an entry with the convention of C, and a runtime that ends calls and not the
   process.

   The state of the runtime, that of memory.c, lies in the frame of the entry.
   So each call from outside has one of its own, nothing outlives a call, and
   any number of threads can be in the library at once. The entry

     - saves the registers that belong to its caller, clears the 40 bytes of the
       state that anything reads before it is written, and keeps the address for
       the result, the last argument, behind them,
     - refuses a slice of more than 1048576 elements with trap 410 before any
       code of the program runs,
     - extends each narrow argument, as C leaves the upper part undefined, and
       takes the lowest bit of a bool,
     - calls the function, stores its result, as wide as it is, and leaves
       through the routine `return`.

   A trap, wherever it is, drops the frames below the entry. Both ways give back
   every mapping of the call and hand over 16 bytes in rax and rdx: the code, 0
   without a trap, the start, the end, and the module as trap has it.

   Nothing here enters the kernel but the two routines for mappings of memory.c,
   whose bytes from map to cleanup these are, but for one instruction: a mapping
   that the system does not take back is left, where a process of its own would
   stop. State that contradicts itself still stops at ud2. */
#include "backend/native/x64/x64.h"
#include <string.h>
enum {
  FROM = 0x114, /* map, in memory.c */
  TO = 0x394,   /* the end of cleanup */
  UNMAP_FAILS = 0x13c,
  SHIFT = 0x43, /* the routines start that much earlier than there */
  TRAP_AT = 0x53 - SHIFT,
  BROKEN_AT = 0xfa - SHIFT,
  RETURN_AT = TO - SHIFT,
  /* The frame of an entry, from the state upwards. */
  RESULT_AT = 0x130,
  FRAME = 0x138,
  STACKED = FRAME + 6 * 8 + 8, /* the first argument that no register has */
  LONGEST = 1 << 20,
  TOO_LONG = 410
};
static const unsigned char trap[] = {
    /* trap: edi = start | code << 20, esi = end | (module + 1) << 20 */
    0x41, 0x89, 0xfc,                         /* mov %edi,%r12d */
    0x41, 0x89, 0xf5,                         /* mov %esi,%r13d */
    0x4c, 0x89, 0xfc,                         /* mov %r15,%rsp */
    0xe8, 0xdb, 0x02, 0x00, 0x00,             /* call <cleanup> */
    0x44, 0x89, 0xe0,                         /* mov %r12d,%eax */
    0xc1, 0xe8, 0x14,                         /* shr $0x14,%eax */
    0x41, 0x81, 0xe4, 0xff, 0xff, 0x0f, 0x00, /* and $0xfffff,%r12d */
    0x49, 0xc1, 0xe4, 0x20,                   /* shl $0x20,%r12 */
    0x4c, 0x09, 0xe0,                         /* or %r12,%rax */
    0x44, 0x89, 0xea,                         /* mov %r13d,%edx */
    0x81, 0xe2, 0xff, 0xff, 0x0f, 0x00,       /* and $0xfffff,%edx */
    0x41, 0xc1, 0xed, 0x14,                   /* shr $0x14,%r13d */
    0x49, 0xc1, 0xe5, 0x20,                   /* shl $0x20,%r13 */
    0x4c, 0x09, 0xea,                         /* or %r13,%rdx */
    /* out: */
    0x48, 0x81, 0xc4, 0x38, 0x01, 0x00, 0x00, /* add $0x138,%rsp */
    0x41, 0x5f,                               /* pop %r15 */
    0x41, 0x5e,                               /* pop %r14 */
    0x41, 0x5d,                               /* pop %r13 */
    0x41, 0x5c,                               /* pop %r12 */
    0x5d,                                     /* pop %rbp */
    0x5b,                                     /* pop %rbx */
    0xc3,                                     /* ret */
};
static const unsigned char returns[] = {
    /* return: rsp is r15, and the result is where the caller wants it */
    0x41, 0x8b, 0x4f, 0x10,             /* mov 0x10(%r15),%ecx */
    0x41, 0x0b, 0x4f, 0x20,             /* or 0x20(%r15),%ecx */
    0x0f, 0x85, 0x00, 0x00, 0x00, 0x00, /* jne <broken> */
    0xe8, 0x00, 0x00, 0x00, 0x00,       /* call <cleanup> */
    0x31, 0xc0,                         /* xor %eax,%eax */
    0x31, 0xd2,                         /* xor %edx,%edx */
    0xe9, 0x00, 0x00, 0x00, 0x00,       /* jmp <out> */
};
enum { OUT_BYTES = 18, OUT_AT = TRAP_AT + sizeof trap - OUT_BYTES };
static void distance(unsigned char *at, uint32_t field, uint32_t to) {
  const uint32_t d = to - (field + 4);
  for (unsigned k = 0; k < 4; k++)
    at[field + k] = (unsigned char)(d >> (8 * k));
}
bool x64_library_runtime(Code *c, System system, uint32_t *entry,
                         uint32_t routine[ROUTINES]) {
  enum { SIZE = RETURN_AT + sizeof returns, CLEANUP_AT = 0x33c - SHIFT };
  _Static_assert(TRAP_AT + sizeof trap <= BROKEN_AT, "room before broken");
  if (!code_reserve(c, SIZE, 0))
    return false;
  unsigned char *at = c->text + c->size;
  const Runtime64 *memory = &x64_memory_runtime;
  memset(at, 0xcc, SIZE);
  memcpy(at + TRAP_AT, trap, sizeof trap);
  memcpy(at + BROKEN_AT, memory->bytes + 0xfa, 2);
  memcpy(at + FROM - SHIFT, memory->bytes + FROM, TO - FROM);
  /* test %eax,%eax and jne <broken> become two times two bytes of nothing */
  static const unsigned char nothing[] = {0x66, 0x90, 0x66, 0x90};
  memcpy(at + UNMAP_FAILS - 2 - SHIFT, nothing, sizeof nothing);
  memcpy(at + RETURN_AT, returns, sizeof returns);
  distance(at, RETURN_AT + 10, BROKEN_AT);
  distance(at, RETURN_AT + 15, CLEANUP_AT);
  distance(at, RETURN_AT + 24, OUT_AT);
  *entry = c->size;
  for (unsigned k = 0; k < ROUTINES; k++)
    routine[k] = memory->routine[k] ? c->size + memory->routine[k] - SHIFT : 0;
  routine[ROUTINE_RETURN] = c->size + RETURN_AT;
  c->size += SIZE;
  return (system == OS_MACOS ? x64_darwin : x64_kept)(c, *entry);
}

typedef struct {
  unsigned char *at;
  uint32_t n;
} Bytes;
static void bytes(Bytes *b, const char *hex) {
  static const char digit[] = "0123456789abcdef";
  for (; *hex; hex += 2)
    b->at[b->n++] = (unsigned char)((strchr(digit, hex[0]) - digit) << 4 |
                                    (strchr(digit, hex[1]) - digit));
}
static void wide(Bytes *b, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    b->at[b->n++] = (unsigned char)(v >> (8 * k));
}
static const unsigned char argument[] = {RDI, RSI, RDX, RCX, R8, R9};
enum { TAKEN = sizeof argument };
/* An instruction on an argument, by the word where C has it: `field` is its
   other register, or a part of the opcode. */
static void on(Bytes *b, unsigned word, bool full, const char *opcode,
               unsigned field) {
  const unsigned r = word < TAKEN ? argument[word] : R15,
                 rex = (full ? 8u : 0u) | field >> 3 << 2 | r >> 3;
  /* The low byte of rsi and rdi needs the prefix even without a bit of it. */
  if (rex || (!strcmp(opcode, "0fb6") && r > RBX))
    b->at[b->n++] = (unsigned char)(0x40 | rex);
  bytes(b, opcode);
  b->at[b->n++] = (unsigned char)((word < TAKEN ? 0xc0 : 0x80) |
                                  (field & 7) << 3 | (r & 7));
  if (word >= TAKEN)
    wide(b, STACKED + 8 * (word - TAKEN));
}
/* The whole register `to` from the part of an argument that a type has. */
static void extends(Bytes *b, unsigned word, unsigned type, unsigned to) {
  switch (type) {
  case U8:
    on(b, word, false, "0fb6", to);
    return;
  case U16:
    on(b, word, false, "0fb7", to);
    return;
  case I8:
    on(b, word, true, "0fbe", to);
    return;
  case I16:
    on(b, word, true, "0fbf", to);
    return;
  case I32:
    on(b, word, true, "63", to);
    return;
  case BOOL:
  case U32:
    on(b, word, false, "8b", to);
    break;
  default: /* 64 bits */
    if (word >= TAKEN)
      on(b, word, true, "8b", to);
    return;
  }
  if (type == BOOL) { /* and $0x1 */
    if (to > 7)
      bytes(b, "41");
    bytes(b, "83");
    b->at[b->n++] = (unsigned char)(0xe0 | (to & 7));
    bytes(b, "01");
  }
}
static void linked(Code *c, Bytes *b, uint32_t target) {
  c->links[c->nlinks++] = (Link){c->size + b->n, target};
  wide(b, 0);
}
bool x64_export(Code *c, const IR *p, uint32_t function) {
  enum { MOST = 512, LINKS = 3 }; /* two for each of 16 words is far below */
  const Function *f = &p->f[function];
  if (!code_reserve(c, MOST, LINKS))
    return false;
  Bytes b = {c->text + c->size, 0};
  unsigned char type[2 * ARGS];
  uint32_t refusals[ARGS];
  unsigned words = 0, slices = 0;
  bytes(&b, "5355415441554156"
            "4157"           /* push rbx, rbp and r12 to r15 */
            "4881ec38010000" /* sub $0x138,%rsp */
            "4989e7"         /* mov %rsp,%r15 */
            "31c0"           /* xor %eax,%eax */
            "498907"         /* mov %rax,(%r15) */
            "49894708"       /* and to the next four words */
            "49894710"
            "49894718"
            "49894720");
  for (unsigned k = 0; k < f->arity; k++) {
    const Inst *i = &p->ins[f->first + k];
    const bool slice = i->type == VIEW || i->type == LOAN;
    type[words++] = slice ? U64 : i->type;
    if (slice) {
      on(&b, words, true, "81", 7); /* cmp */
      wide(&b, LONGEST);
      bytes(&b, "0f87"); /* ja */
      refusals[slices++] = b.n;
      wide(&b, 0);
      type[words++] = U64;
    }
  }
  const bool result = f->returns != UNIT;
  if (result) {
    const unsigned from = words < TAKEN ? argument[words] : RAX;
    if (words >= TAKEN)
      on(&b, words, true, "8b", RAX);
    /* mov to 0x130(%r15) */
    b.at[b.n++] = (unsigned char)(0x49 | from >> 3 << 2);
    b.at[b.n++] = 0x89;
    b.at[b.n++] = (unsigned char)(0x87 | (from & 7) << 3);
    wide(&b, RESULT_AT);
  }
  if (words > TAKEN && words % 2)
    bytes(&b, "6a00"); /* the stack is at a multiple of 16 at every call */
  for (unsigned k = words; k-- > TAKEN;) {
    extends(&b, k, type[k], RAX);
    bytes(&b, "50"); /* push %rax */
  }
  for (unsigned k = 0; k < words && k < TAKEN; k++)
    extends(&b, k, type[k], argument[k]);
  bytes(&b, "e8");
  linked(c, &b, function);
  if (words > TAKEN)
    bytes(&b, "4c89fc"); /* mov %r15,%rsp */
  if (result) {
    bytes(&b, "498b8f30010000"); /* mov 0x130(%r15),%rcx */
    const unsigned width = type_bytes(f->returns);
    bytes(&b, width == 1   ? "8801"
              : width == 2 ? "668901"
              : width == 4 ? "8901"
                           : "488901");
  }
  bytes(&b, "e9");
  linked(c, &b, LINK_ROUTINE(ROUTINE_RETURN));
  if (slices) {
    for (unsigned k = 0; k < slices; k++)
      distance(b.at, refusals[k], b.n);
    bytes(&b, "bf"); /* mov the code to %edi, xor %esi,%esi and jmp */
    wide(&b, (uint32_t)TOO_LONG << 20);
    bytes(&b, "31f6e9");
    linked(c, &b, LINK_TRAP);
  }
  c->size += b.n;
  return true;
}
