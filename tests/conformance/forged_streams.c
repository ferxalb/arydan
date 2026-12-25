/* The witness's rules on the streams, each broken by one thing that is wrong.
   The generator's own code for a function is taken, and then either the code is
   changed or the function that it is said to be. No change of one byte reaches
   most of these: a transfer that is left out, made twice, in another order, of
   other bytes or through a routine that the operation is not. Nothing here
   runs. */
#include "../ir_tables.h"
#include "../stream.h"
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
#define MAIN "fn main()->u64{let mut a=array(u8,2) f(a)}"
static const char
    one[] = "fn f(b:mut u8[])->u64{len(b)}" MAIN,
    two[] = "fn f(b:mut u8[])->u64{let x=len(b) let y=len(b) x^y}" MAIN,
    /* The same byte before and after. */
    twice[] = "fn f(b:mut u8[])->u64{let x=b[0] let r=len(b) "
              "cast(u64,x^b[0])}" MAIN,
    window[] = "fn f(b:mut u8[])->u64{let w=b[1..2] let r=len(b) "
               "cast(u64,w[0])}" MAIN,
    view[] = "fn f(b:u8[])->u64{len(b)}" MAIN;
/* The code of `two`, by hand: rdi and rsi are kept in rbx and rbp, the first
   result in r12, and the second is moved from rax to rsi. */
enum {
  FIRST_ADDRESS = 0x0a,
  FIRST_LENGTH = 0x0d,
  FIRST_CALL = 0x10,
  FIRST_RESULT = 0x15,
  SECOND_ADDRESS = 0x18,
  SECOND_LENGTH = 0x1b,
  SECOND_RESULT = 0x23,
  /* And that of `twice`: the address is in rbx, the first byte in rbp. */
  AGAIN = 0x1a
};
/* What is changed: bytes of the code, and the operation or its parameter in the
   function that the witness is told of. */
typedef enum { NOTHING, ANOTHER, ELEMENT, NUMBER, RESULT, UNLINKED } Wrong;
typedef struct {
  const char *source, *reason; /* NULL if nothing is wrong */
  unsigned char made[2], told[2];
  unsigned at, bytes;
  const char *was, *is;
  Wrong wrong;
} Case;
static const char routine[] = "a routine of the runtime is not called as it "
                              "must be",
                  other[] = "a transfer is asked for other bytes",
                  may_not[] = "a transfer reaches what it may not",
                  nothing[] = "a transfer has no parameter",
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
    {one, NULL, MADE(READ_IN)},
    {one, NULL, MADE(WRITE_OUT)},
    {one, NULL, MADE(WRITE_ERR)},
    {two, NULL, MADE(READ_IN, WRITE_OUT)},
    {twice, NULL, MADE(READ_IN)},
    {window, NULL, MADE(WRITE_OUT)},
    {view, NULL, MADE(WRITE_ERR)},
    /* Another stream than the operation says. */
    {one, routine, .made = {READ_IN}, TOLD(WRITE_OUT)},
    {one, routine, .made = {WRITE_OUT}, TOLD(READ_IN)},
    {one, routine, .made = {WRITE_OUT}, TOLD(WRITE_ERR)},
    {one, routine, .made = {WRITE_ERR}, TOLD(WRITE_OUT)},
    /* Two that are exchanged. */
    {two, routine, .made = {WRITE_OUT, WRITE_ERR}, TOLD(WRITE_ERR, WRITE_OUT)},
    {two, routine, .made = {READ_IN, WRITE_OUT}, TOLD(WRITE_OUT, READ_IN)},
    /* One that nothing asks for, before and after the one that is. */
    {two, extra, .made = {WRITE_OUT, WRITE_OUT}, TOLD(WRITE_OUT, 0)},
    {two, extra, .made = {WRITE_OUT, WRITE_OUT}, TOLD(0, WRITE_OUT)},
    /* One that is not made: its result is made up. */
    {two, routine, MADE(WRITE_OUT, WRITE_ERR), .wrong = UNLINKED,
     EDIT(FIRST_CALL, 5, "\xe8\0\0\0\0", "\xb8\x02\0\0\0")},
    /* Another address, and another length. */
    {two, other, MADE(WRITE_OUT, READ_IN),
     EDIT(FIRST_ADDRESS, 3, "\x48\x8b\xfb", "\x48\x8b\xfd")},
    {two, other, MADE(WRITE_OUT, READ_IN),
     EDIT(FIRST_LENGTH, 3, "\x48\x8b\xf5", "\x48\x8b\xf3")},
    {two, other, MADE(WRITE_OUT, READ_IN),
     EDIT(SECOND_ADDRESS, 3, "\x48\x8b\xfb", "\x48\x8b\xfd")},
    {two, other, MADE(WRITE_OUT, READ_IN), /* that is how many moved */
     EDIT(SECOND_LENGTH, 3, "\x48\x8b\xf5", "\x49\x8b\xf4")},
    /* A result that is not where it is said to be, and that of the other. */
    {two, result, MADE(WRITE_OUT, READ_IN),
     EDIT(FIRST_RESULT, 3, "\x4c\x8b\xe0", "\x4c\x8b\xe5")},
    {two, result, MADE(WRITE_OUT, READ_IN),
     EDIT(SECOND_RESULT, 3, "\x48\x8b\xf0", "\x49\x8b\xf4")},
    /* The byte that was there before the read. */
    {twice, stale, MADE(READ_IN),
     EDIT(AGAIN, 3, "\x0f\xb6\x33", "\x48\x8b\xf5")},
    /* An address in a register that the routine may have changed. */
    {twice, lost, MADE(READ_IN),
     EDIT(AGAIN, 3, "\x0f\xb6\x33", "\x0f\xb6\x37")},
    /* What no validator would let through is asked again. */
    {view, may_not, .made = {WRITE_OUT}, TOLD(READ_IN)},
    {one, may_not, MADE(READ_IN), .wrong = ELEMENT},
    {one, may_not, MADE(WRITE_OUT), .wrong = ELEMENT},
    {one, nothing, MADE(WRITE_OUT), .wrong = ANOTHER},
    {one, nothing, MADE(READ_IN), .wrong = NUMBER},
    {one, nothing, MADE(READ_IN), .wrong = RESULT},
    /* A window that was made before the read. */
    {window, hidden, .made = {WRITE_OUT}, TOLD(READ_IN), .wrong = NOTHING},
};
static void set_operations(IR *p, const unsigned char op[2]) {
  unsigned k = 0;
  for (unsigned r = 0; r < p->f[0].end; r++)
    if (p->ins[r].op == LEN || is_host(p->ins[r].op)) {
      REQUIRE(k < 2);
      p->ins[r].op = op[k] ? op[k] : LEN;
      k++;
    }
}
static unsigned refused;
/* Called with the claim of each function before the witness sees it. */
static void changed(void *context, unsigned function, Claim *made) {
  const Case *c = &cases[number];
  if (function)
    return;
  const Program *p = context;
  Program *said = calloc(1, sizeof *said);
  unsigned char code[256];
  Link links[8];
  REQUIRE(said && made->size <= sizeof code && made->nlinks <= 8);
  ir_copy(&said->ir, &p->ir);
  IR *ir = &said->ir;
  set_operations(ir, c->told);
  memcpy(code, made->code, made->size);
  memcpy(links, made->links, made->nlinks * sizeof *links);
  Claim claim = *made;
  claim.code = code;
  claim.links = links;
  /* The link of an operation names the routine it was made for, unless the
     case is about the parameter alone. */
  Inst *transfer = NULL;
  for (unsigned r = 0; r < ir->f[0].end && !transfer; r++)
    if (is_host(ir->ins[r].op))
      transfer = &ir->ins[r];
  REQUIRE(transfer);
  if (c->bytes) {
    REQUIRE(!memcmp(code + c->at, c->was, c->bytes));
    memcpy(code + c->at, c->is, c->bytes);
  }
  if (c->source == view && c->reason)
    links[0].target = LINK_ROUTINE(ROUTINE_READ);
  if (c->source == window && c->reason) {
    uint32_t k = 0;
    while (k < claim.nlinks && links[k].target != LINK_ROUTINE(ROUTINE_WRITE))
      k++;
    REQUIRE(k < claim.nlinks);
    links[k].target = LINK_ROUTINE(ROUTINE_READ);
  }
  switch (c->wrong) {
  case ANOTHER:
    transfer->n = 2;
    break;
  case ELEMENT:
    ir->ins[transfer->arg[0]].elem = I8;
    break;
  case NUMBER:
    transfer->arg[0] = (uint16_t)(transfer - ir->ins);
    break;
  case RESULT:
    transfer->type = U32;
    break;
  case UNLINKED:
    claim.nlinks--;
    memmove(links, links + 1, claim.nlinks * sizeof *links);
    break;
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
  printf("forged transfers: %u, refused: %u\n", number, refused);
  return 0;
}
