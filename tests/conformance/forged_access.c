/* The witness's rules on arguments and files, each broken by one thing that is
   wrong, as forged_streams.c does for the streams: the generator's own code for
   a function is taken, and then either the code is changed or the function that
   it is said to be. Nothing here runs. */
#include "../ir_tables.h"
#include "backend/native/native.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned number;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, case %u\n", __LINE__, #x, number);  \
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
                  /* Blocks after an operation with facts on a window. */
    ended[] = F "let w=b[2..n+1] let mut s=0 let mut i=0 "
                "if n<1{s=cast(u64,w[i])} s=s+cast(u64,w[i+1]) "
                "s=s+len(p) if n<1{i=i+1} s" MAIN;
/* The code of `two` for operations on files, by hand: the bytes are in rbx and
   rbp, the name in r12 and r13, the first result in r14. */
enum {
  NAME_ADDRESS = 0x14,
  NAME_LENGTH = 0x17,
  BYTES_ADDRESS = 0x1a,
  BYTES_LENGTH = 0x1d,
  FIRST_CALL = 0x20,
  RESULT = 0x25,
  SECOND_ADDRESS = 0x2e,
  SECOND_RESULT = 0x39,
  /* That of `one` for an argument, whose index comes in r8, */
  ARGUMENT_INDEX = 0x10,
  /* and that of `twice` for a file: the address is in rbx, the byte in rbp. */
  AGAIN = 0x26
};
typedef enum {
  NOTHING,
  COUNTED,  /* one operand less */
  NARROW,   /* the result is of another type */
  ELEMENT,  /* the bytes are signed */
  SELF,     /* the bytes are the operation itself */
  FIRST,    /* the same of the name or index */
  SAME,     /* the name is the buffer */
  VIEWED,   /* the bytes are the view */
  UNLINKED, /* the first call is left out */
  RELINKED  /* the routine is that of the operation it is said to be */
} Wrong;
typedef struct {
  const char *source, *reason; /* NULL if nothing is wrong */
  unsigned char made[2], told[2];
  unsigned at;
  const char *was, *is;
  unsigned bytes;
  Wrong wrong;
} Case;
static const char routine[] = "a routine of the runtime is not called as it "
                              "must be",
                  other[] = "an access is asked for something else",
                  may_not[] = "an access reaches what it may not",
                  nothing[] = "an access has no parameter",
                  operands[] = "an access has other operands",
                  index_of[] = "an argument has no index",
                  over[] = "a file is read over its name",
                  extra[] = "a return is missing",
                  result[] = "the result is not what the function returns",
                  stale[] = "an element is not read as it must be",
                  lost[] = "memory is reached through something that is no "
                           "address",
                  hidden[] = "a value is used that did not reach its block";
#define MADE(...) .made = {__VA_ARGS__}, .told = {__VA_ARGS__}
#define TOLD(...) .told = {__VA_ARGS__}
#define EDIT(a, n, from, to) .at = a, .bytes = n, .was = from, .is = to
static const Case cases[] = {
    {one, NULL, MADE(ARG_COUNT)},
    {one, NULL, MADE(ARG_GET)},
    {one, NULL, MADE(READ_FILE)},
    {one, NULL, MADE(CREATE_FILE)},
    {two, NULL, MADE(READ_FILE, CREATE_FILE)},
    {two, NULL, MADE(ARG_GET, ARG_COUNT)},
    {twice, NULL, MADE(READ_FILE)},
    {twice, NULL, MADE(ARG_GET)},
    /* The generator says nothing of a window that these have made stale. */
    {ended, NULL, MADE(ARG_GET)},
    {ended, NULL, MADE(READ_FILE)},
    {window, NULL, MADE(CREATE_FILE)},
    {window, NULL, MADE(ARG_COUNT)},
    /* Another operation than is said. Reading and creating have the same
       operands, so only the routine tells them apart. */
    {one, routine, .made = {READ_FILE}, TOLD(CREATE_FILE)},
    {one, routine, .made = {CREATE_FILE}, TOLD(READ_FILE)},
    {one, routine, .made = {ARG_COUNT}, TOLD(ARG_GET)},
    {one, routine, .made = {ARG_GET}, TOLD(ARG_COUNT)},
    {one, routine, .made = {ARG_GET}, TOLD(READ_FILE)},
    {one, routine, .made = {WRITE_OUT}, TOLD(ARG_GET)},
    {one, routine, .made = {ARG_GET}, TOLD(READ_IN)},
    {one, other, .made = {ARG_GET}, TOLD(READ_FILE), .wrong = RELINKED},
    {one, other, .made = {ARG_COUNT}, TOLD(ARG_GET), .wrong = RELINKED},
    /* Two that are exchanged, one that nothing asks for, one left out. */
    {two, routine, .made = {READ_FILE, CREATE_FILE},
     TOLD(CREATE_FILE, READ_FILE)},
    {two, routine, .made = {ARG_GET, ARG_COUNT}, TOLD(ARG_COUNT, ARG_GET)},
    {two, extra, .made = {CREATE_FILE, CREATE_FILE}, TOLD(CREATE_FILE, 0)},
    {two, extra, .made = {CREATE_FILE, CREATE_FILE}, TOLD(0, CREATE_FILE)},
    {two, routine, MADE(CREATE_FILE, READ_FILE), .wrong = UNLINKED,
     EDIT(FIRST_CALL, 5, "\xe8\0\0\0\0", "\xb8\x02\0\0\0")},
    /* Each part of the name and of the bytes. */
    {two, other, MADE(CREATE_FILE, READ_FILE),
     EDIT(NAME_ADDRESS, 3, "\x49\x8b\xfc", "\x48\x8b\xfb")},
    {two, other, MADE(CREATE_FILE, READ_FILE),
     EDIT(NAME_LENGTH, 3, "\x49\x8b\xf5", "\x48\x8b\xf5")},
    {two, other, MADE(CREATE_FILE, READ_FILE),
     EDIT(BYTES_ADDRESS, 3, "\x48\x8b\xd3", "\x49\x8b\xd4")},
    {two, other, MADE(READ_FILE, CREATE_FILE),
     EDIT(BYTES_LENGTH, 3, "\x48\x8b\xcd", "\x49\x8b\xcd")},
    {two, other, MADE(CREATE_FILE, READ_FILE),
     EDIT(SECOND_ADDRESS, 3, "\x48\x8b\xd3", "\x49\x8b\xd4")},
    {one, other, MADE(ARG_GET),
     EDIT(ARGUMENT_INDEX, 3, "\x49\x8b\xf8", "\x48\x8b\xfa")},
    /* The result of the one for that of the other. */
    {two, result, MADE(CREATE_FILE, READ_FILE),
     EDIT(RESULT, 3, "\x4c\x8b\xf0", "\x4c\x8b\xf5")},
    {two, result, MADE(CREATE_FILE, READ_FILE),
     EDIT(SECOND_RESULT, 3, "\x48\x8b\xf0", "\x49\x8b\xf6")},
    /* The byte that was there before the read, and an address in a register
       that the routine may have changed. */
    {twice, stale, MADE(READ_FILE),
     EDIT(AGAIN, 3, "\x0f\xb6\x33", "\x48\x8b\xf5")},
    {twice, lost, MADE(READ_FILE),
     EDIT(AGAIN, 3, "\x0f\xb6\x33", "\x0f\xb6\x32")},
    /* A window that was made before the read. */
    {window, hidden, .made = {CREATE_FILE}, TOLD(READ_FILE), .wrong = RELINKED},
    /* What no validator would let through is asked again. */
    {one, operands, MADE(ARG_GET), .wrong = COUNTED},
    {one, operands, MADE(READ_FILE), .wrong = COUNTED},
    {one, operands, MADE(CREATE_FILE), .wrong = COUNTED},
    {one, operands, MADE(ARG_COUNT), .wrong = COUNTED},
    {one, operands, MADE(ARG_COUNT), .wrong = NARROW},
    {one, operands, MADE(READ_FILE), .wrong = NARROW},
    {one, may_not, MADE(ARG_GET), .wrong = ELEMENT},
    {one, may_not, MADE(READ_FILE), .wrong = ELEMENT},
    {one, may_not, MADE(CREATE_FILE), .wrong = ELEMENT},
    {one, may_not, MADE(ARG_GET), .wrong = VIEWED},
    {one, nothing, MADE(ARG_GET), .wrong = SELF},
    {one, nothing, MADE(READ_FILE), .wrong = SELF},
    {one, nothing, MADE(CREATE_FILE), .wrong = SELF},
    {one, index_of, MADE(ARG_GET), .wrong = FIRST},
    {one, index_of, MADE(ARG_GET), .wrong = SAME},
    {one, nothing, MADE(READ_FILE), .wrong = FIRST},
    {one, over, MADE(READ_FILE), .wrong = SAME},
    {one, other, MADE(CREATE_FILE), .wrong = SAME},
};
static void set_operations(IR *p, const unsigned char op[2]) {
  unsigned k = 0;
  for (unsigned r = 0; r < p->f[0].end; r++) {
    Inst *i = &p->ins[r];
    if (i->op != LEN && !is_host(i->op) && !is_access(i->op))
      continue;
    REQUIRE(k < 2);
    i->op = op[k] ? op[k] : LEN;
    k++;
    i->n = 1;
    i->arg[0] = B;
    i->arg[1] = 0;
    if (i->op == ARG_COUNT)
      i->n = 0;
    else if (is_access(i->op)) {
      i->n = 2;
      i->arg[0] = i->op == ARG_GET ? N : P;
      i->arg[1] = B;
    }
  }
}
static unsigned refused;
static uint32_t routine_of(unsigned op) {
  return op == ARG_COUNT     ? LINK_ROUTINE(ROUTINE_COUNT)
         : op == ARG_GET     ? LINK_ROUTINE(ROUTINE_ARGUMENT)
         : op == READ_FILE   ? LINK_ROUTINE(ROUTINE_READ_FILE)
         : op == CREATE_FILE ? LINK_ROUTINE(ROUTINE_CREATE_FILE)
                             : 0;
}
/* Called with the claim of each function before the witness sees it. */
static void changed(void *context, unsigned function, Claim *made) {
  const Case *c = &cases[number];
  if (function)
    return;
  const Program *p = context;
  Program *said = calloc(1, sizeof *said);
  unsigned char code[512];
  Link links[16];
  REQUIRE(said && made->size <= sizeof code && made->nlinks <= 16);
  ir_copy(&said->ir, &p->ir);
  IR *ir = &said->ir;
  set_operations(ir, c->told);
  memcpy(code, made->code, made->size);
  memcpy(links, made->links, made->nlinks * sizeof *links);
  Claim claim = *made;
  claim.code = code;
  claim.links = links;
  Inst *i = NULL;
  for (unsigned r = 0; r < ir->f[0].end && !i; r++)
    if (is_access(ir->ins[r].op) || is_host(ir->ins[r].op))
      i = &ir->ins[r];
  REQUIRE(i);
  if (c->bytes) {
    REQUIRE(!memcmp(code + c->at, c->was, c->bytes));
    memcpy(code + c->at, c->is, c->bytes);
  }
  const uint16_t self = (uint16_t)(i - ir->ins);
  switch (c->wrong) {
  case COUNTED:
    i->n = 1;
    break;
  case NARROW:
    i->type = U32;
    break;
  case ELEMENT:
    ir->ins[B].elem = I8;
    break;
  case SELF:
    i->arg[1] = self;
    break;
  case FIRST:
    i->arg[0] = self;
    break;
  case SAME:
    i->arg[0] = B;
    break;
  case VIEWED:
    i->arg[1] = P;
    break;
  case UNLINKED:
    claim.nlinks--;
    memmove(links, links + 1, claim.nlinks * sizeof *links);
    break;
  case RELINKED: {
    uint32_t k = 0;
    while (k < claim.nlinks && links[k].target != routine_of(c->made[0]))
      k++;
    REQUIRE(k < claim.nlinks);
    links[k].target = routine_of(c->told[0]);
    break;
  }
  case NOTHING:
    break;
  }
  Layout layout;
  layout_all(ir, &layout);
  Witness *w = witness_open(ir, &layout);
  REQUIRE(w);
  bool accepted = witness_function(w, 0, &claim);
  const char *reason = witness_reason(w);
  if (accepted ? c->reason != NULL : !c->reason || strcmp(reason, c->reason))
    fprintf(stderr, "%s\n", accepted ? "accepted" : reason);
  REQUIRE(accepted == !c->reason);
  REQUIRE(accepted || !strcmp(reason, c->reason));
  refused += !accepted;
  witness_close(w);
  ir_discard(&said->ir);
  release(said);
}
int main(void) {
  for (; number < sizeof cases / sizeof *cases; number++) {
    const Case *c = &cases[number];
    Error e;
    Program *p =
        compile((const unsigned char *)c->source, strlen(c->source), &e);
    REQUIRE(p);
    set_operations(&p->ir, c->made);
    REQUIRE(check_ir(&p->ir) == IR_VALID);
    Observer o = {.context = p, .claimed = changed};
    Object object;
    REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
            !o.repeated);
    free_object(&object);
    release(p);
  }
  printf("forged accesses: %u, refused: %u\n", number, refused);
  return 0;
}
