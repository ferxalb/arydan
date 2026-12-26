/* The witness's rules on sockets and the clock, each broken by one thing that
   is wrong, as forged_access.c does for files. Every one of the ten operations
   is made by the generator, and then its code is said to be that of each other
   one, with the routine as it was and with the right one for that, its operands
   are said to be others, and every register that it gives to a routine gets
   another value. Nothing here runs. */
#include "../ir_tables.h"
#include "backend/check/decode.h"
#include "backend/native/native.h"
#include <stdio.h>
#include <stdlib.h>
static const char *now = "nothing";
static unsigned cases, refused;
static unsigned made_op, told_op;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, %s, made %u, told %u\n", __LINE__,  \
              #x, now, made_op, told_op);                                      \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* The parameters of f. Each length in it becomes an operation. */
enum { B, P, N };
#define F "fn f(b:mut u8[],p:u8[],n:u64)->u64{"
#define MAIN "}fn main()->u64{let mut a=array(u8,2) f(a,b\"n\",1)}"
static const char one[] = F "len(b)" MAIN,
                  two[] = F "let x=len(b) let y=len(b) x^y" MAIN,
                  twice[] = F "let x=b[0] let r=len(b) cast(u64,x^b[0])" MAIN,
                  window[] = F "let w=b[1..2] let r=len(b) cast(u64,w[0])" MAIN,
                  ended[] = F "let w=b[2..n+1] let mut s=0 let mut i=0 "
                              "if n<1{s=cast(u64,w[i])} s=s+cast(u64,w[i+1]) "
                              "s=s+len(p) if n<1{i=i+1} s" MAIN;
static const char routine[] = "a routine of the runtime is not called as it "
                              "must be",
                  other[] = "a socket is asked for something else",
                  may_not[] = "an access reaches what it may not",
                  nothing[] = "an access has no parameter",
                  operands[] = "a socket has other operands",
                  numberless[] = "a socket has no number",
                  itself[] = "a socket is lent to itself",
                  stale[] = "an element is not read as it must be",
                  hidden[] = "a value is used that did not reach its block",
                  any[] = "";
static bool numbered(unsigned op) {
  return op >= NET_LISTEN && op <= NET_WRITABLE;
}
static bool paired(unsigned op) { return op >= NET_ACCEPT && op <= NET_SEND; }
static bool lends(unsigned op) {
  return op != CLOCK && op != NET_READABLE && op != NET_WRITABLE &&
         op != NET_SEND;
}
/* Whether a routine of one gets what one of the other does. */
static bool alike(unsigned a, unsigned b) {
  return a == b || (numbered(a) && numbered(b)) || (paired(a) && paired(b));
}
static void set_operations(IR *p, unsigned op) {
  for (unsigned r = 0; r < p->f[0].end; r++) {
    Inst *i = &p->ins[r];
    if (i->op != LEN && !is_net(i->op))
      continue;
    i->op = (unsigned char)op;
    i->n = op == CLOCK ? 0 : op == NET_CLOSE ? 1 : 2;
    i->arg[0] = numbered(op) ? N : paired(op) ? P : B;
    i->arg[1] = i->n == 2 ? B : 0;
  }
}
typedef enum {
  NOTHING,
  RELINKED, /* the routine is that of the operation it is said to be */
  COUNTED,  /* one operand more */
  FEWER,    /* or less */
  NARROW,   /* the result is of another type */
  ELEMENT,  /* the bytes are signed */
  SELF,     /* the last operand is the operation itself */
  FIRST,    /* and so is the first */
  SAME,     /* both are the buffer */
  VIEWED,   /* the last is the view */
  OLD,      /* the second byte of `twice` is the first one */
  UNLINKED, /* the first call is left out */
  MOVED     /* one of the registers has another value */
} Wrong;
typedef struct {
  const Program *program;
  const char *reason; /* NULL if nothing is wrong, `any` for some reason */
  Wrong wrong;
  unsigned which; /* of the moves, from 0 */
  bool found;
} Setting;
/* The copies of whole registers into those of arguments that are before the
   last call, one of which gets its value from the register after it. */
static bool divert(unsigned char *code, const Claim *c, unsigned which) {
  enum { SI = 6, DI = 7, DX = 2, CX = 1 };
  uint32_t first = c->links[0].at, last = 0;
  for (uint32_t k = 0; k < c->nlinks; k++)
    if (c->links[k].target > LINK_ROUTINE(ROUTINES) &&
        c->links[k].target != LINK_TRAP && c->links[k].at > last)
      last = c->links[k].at;
  Decoded d;
  for (uint32_t at = first + 4; at < last;) {
    const unsigned n = decode(code + at, c->size - at, &d);
    REQUIRE(n);
    const unsigned char *b = code + at;
    const unsigned to = b[2] >> 3 & 7;
    if (n == 3 && (b[0] & 0xfe) == 0x48 && b[1] == 0x8b && b[2] >> 6 == 3 &&
        (to == DI || to == SI || to == DX || to == CX) && !which--) {
      /* rbx, rbp and r12 to r15 are what lives over a call. */
      static const unsigned char kept[] = {3, 5, 12, 13, 14, 15};
      const unsigned from = (b[2] & 7u) | (b[0] & 1u) << 3;
      unsigned k = 0;
      while (kept[k] != from)
        REQUIRE(++k < sizeof kept);
      const unsigned next = kept[(k + 1) % 5];
      code[at] = (unsigned char)(0x48 | next >> 3);
      code[at + 2] = (unsigned char)((b[2] & 0xf8) | (next & 7));
      return true;
    }
    at += n;
  }
  return false;
}
/* Called with the claim of each function before the witness sees it. */
static void changed(void *context, unsigned function, Claim *made) {
  Setting *s = context;
  if (function)
    return;
  Program *said = calloc(1, sizeof *said);
  unsigned char code[512];
  Link links[16];
  REQUIRE(said && made->size <= sizeof code && made->nlinks <= 16);
  ir_copy(&said->ir, &s->program->ir);
  IR *ir = &said->ir;
  set_operations(ir, told_op);
  memcpy(code, made->code, made->size);
  memcpy(links, made->links, made->nlinks * sizeof *links);
  Claim claim = *made;
  claim.code = code;
  claim.links = links;
  Inst *i = NULL;
  for (unsigned r = 0; r < ir->f[0].end && !i; r++)
    if (is_net(ir->ins[r].op))
      i = &ir->ins[r];
  REQUIRE(i);
  const uint16_t self = (uint16_t)(i - ir->ins);
  const unsigned last = i->n ? i->n - 1u : 0;
  s->found = true;
  switch (s->wrong) {
  case RELINKED:
    for (uint32_t k = 0; k < claim.nlinks; k++)
      if (links[k].target == LINK_ROUTINE(ROUTINE_CLOCK + (made_op - CLOCK)))
        links[k].target = LINK_ROUTINE(ROUTINE_CLOCK + (told_op - CLOCK));
    break;
  case COUNTED:
    i->n++;
    break;
  case FEWER:
    i->n--;
    break;
  case NARROW:
    i->type = U32;
    break;
  case ELEMENT:
    ir->ins[B].elem = I8;
    break;
  case SELF:
    i->arg[last] = self;
    break;
  case FIRST:
    i->arg[0] = self;
    break;
  case SAME:
    i->arg[0] = B;
    break;
  case VIEWED:
    i->arg[last] = P;
    break;
  case OLD: { /* movzx esi, byte [rbx] becomes mov rsi, rbp */
    uint32_t at = links[0].at;
    while (at + 3 < claim.size && memcmp(code + at, "\x0f\xb6\x33", 3))
      at++;
    s->found = at + 3 < claim.size;
    memcpy(code + at, "\x48\x8b\xf5", s->found ? 3 : 0);
    break;
  }
  case UNLINKED:
    claim.nlinks--;
    memmove(links, links + 1, claim.nlinks * sizeof *links);
    break;
  case MOVED:
    s->found = divert(code, made, s->which);
    break;
  case NOTHING:
    break;
  }
  if (s->found) {
    Layout layout;
    layout_all(ir, &layout);
    Witness *w = witness_open(ir, &layout);
    REQUIRE(w);
    const bool accepted = witness_function(w, 0, &claim);
    const char *reason = witness_reason(w);
    const bool right = accepted ? !s->reason
                                : s->reason && (s->reason == any ||
                                                !strcmp(reason, s->reason));
    if (!right)
      fprintf(stderr, "%s\n", accepted ? "accepted" : reason);
    REQUIRE(right);
    cases++;
    refused += !accepted;
    witness_close(w);
  }
  ir_discard(&said->ir);
  release(said);
}
/* False if there is no such change. */
static bool forged(const char *name, const char *source, unsigned made,
                   unsigned told, Wrong wrong, const char *reason,
                   unsigned which) {
  now = name;
  made_op = made;
  told_op = told;
  Error e;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  REQUIRE(p);
  set_operations(&p->ir, made);
  REQUIRE(check_ir(&p->ir) == IR_VALID);
  Setting s = {p, reason, wrong, which, false};
  Observer o = {.context = &s, .claimed = changed};
  Object object;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
          !o.repeated);
  free_object(&object);
  release(p);
  return s.found;
}
int main(void) {
  for (unsigned op = CLOCK; op <= NET_CLOSE; op++) {
    const bool number = numbered(op), pair = paired(op), lent = lends(op);
    const unsigned halves = op == CLOCK       ? 0
                            : op == NET_CLOSE ? 2
                            : number          ? 3
                                              : 4;
    forged("as it is", one, op, op, NOTHING, NULL, 0);
    forged("as it is", two, op, op, NOTHING, NULL, 0);
    forged("as it is", twice, op, op, NOTHING, NULL, 0);
    /* A window that an operation makes stale is not in a valid program. */
    if (!lent)
      forged("as it is", window, op, op, NOTHING, NULL, 0);
    else
      forged("facts on a window", ended, op, op, NOTHING, NULL, 0);
    for (unsigned told = CLOCK; told <= NET_CLOSE; told++) {
      if (told == op)
        continue;
      forged("another operation", one, op, told, NOTHING,
             alike(op, told) ? routine : any, 0);
      /* The clock asks for nothing, so other registers do no harm, and its code
         leaves b where it came, which is where a cell goes. */
      forged("another operation with its routine", one, op, told, RELINKED,
             alike(op, told) || told == CLOCK ||
                     (op == CLOCK && told == NET_CLOSE)
                 ? NULL
                 : any,
             0);
      /* A window that was made before. */
      if (!lent && lends(told) && alike(op, told))
        forged("a window from before", window, op, told, RELINKED, hidden, 0);
    }
    /* A byte that was read before an operation which can change it. */
    REQUIRE(!lent ||
            forged("a byte from before", twice, op, op, OLD, stale, 0));
    /* Each half of each operand, of the second of two. */
    unsigned moves = 0;
    while (forged("a register", two, op, op, MOVED, other, moves))
      moves++;
    REQUIRE(moves == halves);
    forged("no routine", two, op, op, UNLINKED, any, 0);
    /* What no validator would let through is asked again. */
    forged("more operands", one, op, op, COUNTED, operands, 0);
    if (op != CLOCK)
      forged("fewer operands", one, op, op, FEWER, operands, 0);
    forged("another result", one, op, op, NARROW, operands, 0);
    if (op == CLOCK)
      continue;
    forged("signed bytes", one, op, op, ELEMENT, may_not, 0);
    forged("itself", one, op, op, SELF, nothing, 0);
    if (number)
      forged("itself as a number", one, op, op, FIRST, numberless, 0);
    else
      forged("itself as a cell", one, op, op, FIRST, nothing, 0);
    if (number)
      forged("a cell as a number", one, op, op, SAME,
             lent ? itself : numberless, 0);
    else if (pair)
      forged("one buffer twice", one, op, op, SAME, lent ? itself : other, 0);
    forged("a view", one, op, op, VIEWED,
           lent && pair ? itself
           : lent       ? may_not
                        : other,
           0);
  }
  printf("forged sockets: %u, refused: %u\n", cases, refused);
  return 0;
}
