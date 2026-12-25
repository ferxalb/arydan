/* Functions written by hand for the witness's rules on memory, each with the
   reason for which it must be refused, or none. Most differ from a sound one
   beside it by one thing that the generator never does and that no change of a
   single byte reaches. Nothing here runs. */
#include "backend/check/check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { ARRAYS_MOST = 2, BLOCKS_MOST = 3, VALUES = 64 };
static unsigned number;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, case %u\n", __LINE__, #x, number);  \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
typedef struct {
  const char *source; /* the function is the last but main */
  const char *reason; /* NULL if it does what the source says */
  const char *code;
  size_t size;
  uint32_t block[BLOCKS_MOST + 1]; /* with the end of the last */
  uint32_t array[ARRAYS_MOST];     /* the word of the frame of each array */
  Link link[2];
  unsigned links;
} Forged;
#define CODE(s) s, sizeof(s) - 1
#define RET "\xc3"
#define DOWN(n) "\x48\x83\xec" n /* sub rsp, n */
#define UP(n) "\x48\x83\xc4" n
#define CALL "\xe8\0\0\0\0"
#define RAX_RDI "\x48\x8b\xc7"                   /* mov rax, rdi */
#define RAX_RSI "\x48\x8b\xc6"                   /* mov rax, rsi */
#define RAX_TOP "\x48\x8b\x04\x24"               /* mov rax, [rsp] */
#define RAX_NEXT "\x48\x8b\x44\x24\x08"          /* mov rax, [rsp + 8] */
#define CLEAR_TOP "\x48\xc7\x04\x24\0\0\0\0"     /* mov qword [rsp], 0 */
#define CLEAR(n) "\x48\xc7\x44\x24" n "\0\0\0\0" /* the same at rsp + n */
#define RDI_TOP "\x48\x8d\x3c\x24"               /* lea rdi, [rsp] */
#define RSI_TOP "\x48\x8d\x34\x24"
#define EAX_0 "\x33\xc0"
#define ECX_9 "\xb9\x09\0\0\0"
#define FILL_ "\xf3\x48\xab" /* rep stosq */
#define MOVE_ "\xf3\x48\xa5" /* rep movsq */
/* Nine words are cleared at rsp, which has ten and the next ones. */
#define NINE RDI_TOP EAX_0 ECX_9 FILL_
#define DOWN_21 "\x48\x81\xec\xa8\0\0\0" /* 21 words */
#define UP_21 "\x48\x81\xc4\xa8\0\0\0"
#define TWICE NINE RSI_TOP "\x48\x8d\x7c\x24\x50" ECX_9 MOVE_
#define MAIN "fn main()->u64{cast(u64,f(1))}"
static const char
    one[] = "fn f(a:u64)->u64{let x=array(1) x[0]}" MAIN,
    beside[] = "fn f(a:u64)->u64{let x=array(1) a}" MAIN,
    two[] = "fn f(a:u64)->u64{let x=array(1) let y=array(1) x[0]}" MAIN,
    nine[] = "fn f(a:u64)->u64{let x=array(9) x[1]}" MAIN,
    length[] = "fn f(a:u64)->u64{let x=array(9) 9}" MAIN,
    twice[] = "fn f(a:u64)->u64{let x=array(9) let y=copy(x) y[1]}" MAIN,
    first[] = "fn f(a:u64)->u64{let x=array(9) let y=copy(x) x[1]}" MAIN,
    narrow[] = "fn f(a:u64)->i8{let x=array(i8,1) x[0]}" MAIN,
    four[] = "struct S{a:u64,b:u64,c:u64,d:u64}fn g()->S{S{a:1,b:2,c:3,d:4}}"
             "fn f(a:u64)->u64{let x=array(1) let s=g() x[0]}" MAIN,
    region_[] = "fn f(a:u64)->u64{region{} a}" MAIN,
    same[] = "fn f(a:u64)->u64{a}" MAIN,
    owning[] = "fn f(a:u64)->u64{a}fn main()->u64{let b=own(1) f(1)}",
    view[] = "fn f(v:u64[])->u64{len(v)}fn main()->u64{let a=[1] f(a[..])}",
    seventh[] = "fn f(a:u64,b:u64,c:u64,d:u64,e:u64,g:u64,h:u64)->u64{"
                "if a<b{return h} 5}fn main()->u64{f(1,2,3,4,5,6,7)}";
static const char gone[] = "a register is read that holds nothing known",
                  nowhere[] = "memory is reached through something that is no "
                              "address",
                  termless[] = "a value has no term",
                  other[] = "storage is filled with something else";
static const Forged cases[] = {
    /* An element goes to a register, which has to be saved. */
    {one, NULL, CODE(DOWN("\x18") CLEAR_TOP RAX_TOP UP("\x18") RET),
     .block = {4, 21}, .array = {2}},
    {one, "a register of the caller is changed",
     CODE(DOWN("\x18") CLEAR_TOP "\x48\x8b\x1c\x24\x48\x8b\xc3" UP("\x18") RET),
     .block = {4, 24}, .array = {2}},
    /* The word above an array is its own. */
    {beside, NULL,
     CODE("\x48\x83\xec\x18\x48\x89\x7c\x24\x10" CLEAR_TOP
          "\x48\x8b\x44\x24\x10" UP("\x18") RET),
     .block = {4, 27}, .array = {2}},
    {beside, "an array does not begin as it must",
     CODE("\x48\x83\xec\x18\x48\x89\x7c\x24\x08" CLEAR_TOP RAX_NEXT UP("\x18")
              RET),
     .block = {4, 27}, .array = {2}},
    /* So is the word of a saved register. */
    {one, NULL,
     CODE("\x53" DOWN("\x10") CLEAR_TOP RAX_TOP UP("\x10") "\x5b" RET),
     .block = {5, 23}, .array = {2}},
    {one, "an array lies outside the frame",
     CODE("\x53" DOWN("\x10") CLEAR("\x08") RAX_NEXT UP("\x10") "\x5b" RET),
     .block = {5, 25}, .array = {1}},
    /* Two arrays in one place. */
    {two, NULL,
     CODE(DOWN("\x28") CLEAR_TOP CLEAR("\x10") RAX_TOP UP("\x28") RET),
     .block = {4, 30}, .array = {4, 2}},
    {two, "two arrays share a part of the frame",
     CODE(DOWN("\x28") CLEAR_TOP CLEAR_TOP RAX_TOP UP("\x28") RET),
     .block = {4, 29}, .array = {4, 4}},
    /* A long array at once, from its address and with 0. */
    {nine, NULL, CODE(DOWN("\x58") NINE RAX_NEXT UP("\x58") RET),
     .block = {4, 28}, .array = {10}},
    {nine, other, CODE(DOWN("\x58") EAX_0 ECX_9 FILL_ RAX_NEXT UP("\x58") RET),
     .block = {4, 24}, .array = {10}},
    {nine, other,
     CODE(DOWN("\x58") RDI_TOP "\xb8\x05\0\0\0" ECX_9 FILL_ RAX_NEXT UP("\x58")
              RET),
     .block = {4, 31}, .array = {10}},
    {nine, "an array is not filled at once",
     CODE(DOWN("\x58") CLEAR_TOP CLEAR("\x08") CLEAR("\x10") CLEAR("\x18")
              CLEAR("\x20") CLEAR("\x28") CLEAR("\x30") CLEAR("\x38")
                  CLEAR("\x40") RAX_NEXT UP("\x58") RET),
     .block = {4, 94}, .array = {10}},
    /* The instruction has moved its registers on. */
    {nine, nowhere, CODE(DOWN("\x58") NINE "\x48\x8b\x47\x08" UP("\x58") RET),
     .block = {4, 27}, .array = {10}},
    {length, gone, CODE(DOWN("\x58") NINE "\x48\x8b\xc1" UP("\x58") RET),
     .block = {4, 26}, .array = {10}},
    {twice, NULL, CODE(DOWN_21 TWICE "\x48\x8b\x44\x24\x58" UP_21 RET),
     .block = {7, 51}, .array = {20, 10}},
    {first, NULL, CODE(DOWN_21 TWICE RAX_NEXT UP_21 RET), .block = {7, 51},
     .array = {20, 10}},
    {first, nowhere, CODE(DOWN_21 TWICE "\x48\x8b\x46\x08" UP_21 RET),
     .block = {7, 50}, .array = {20, 10}},
    /* An i8 that is extended with zeros. */
    {narrow, NULL,
     CODE(DOWN("\x18") CLEAR_TOP "\x48\x0f\xbe\x04\x24" UP("\x18") RET),
     .block = {4, 22}, .array = {2}},
    {narrow, "an element is not read as it must be",
     CODE(DOWN("\x18") CLEAR_TOP "\x0f\xb6\x04\x24" UP("\x18") RET),
     .block = {4, 21}, .array = {2}},
    /* The fourth value of a result goes to the lowest word. */
    {four, NULL, CODE(DOWN("\x28") CLEAR("\x08") CALL RAX_NEXT UP("\x28") RET),
     .block = {4, 28}, .array = {3}, .link = {{14, 0}}, .links = 1},
    {four, "a call has no room for what it hands over",
     CODE(DOWN("\x28") CLEAR_TOP CALL RAX_TOP UP("\x28") RET), .block = {4, 26},
     .array = {4}, .link = {{13, 0}}, .links = 1},
    /* A routine of the runtime changes registers as a function may. */
    {region_, NULL, CODE("\x53\x48\x8b\xdf" CALL CALL "\x48\x8b\xc3\x5b" RET),
     .block = {1, 19},
     .link = {{5, LINK_ROUTINE(ROUTINE_ENTER)},
              {10, LINK_ROUTINE(ROUTINE_LEAVE)}},
     .links = 2},
    {region_, gone, CODE(DOWN("\x08") CALL CALL RAX_RDI UP("\x08") RET),
     .block = {4, 22},
     .link = {{5, LINK_ROUTINE(ROUTINE_ENTER)},
              {10, LINK_ROUTINE(ROUTINE_LEAVE)}},
     .links = 2},
    /* r15 is the caller's, or the runtime's if the program allocates. */
    {same, NULL, CODE("\x41\x57" RAX_RDI "\x41\x5f" RET), .block = {2, 8}},
    {owning, "a function does not begin as it must",
     CODE("\x41\x57" RAX_RDI "\x41\x5f" RET), .block = {2, 8}},
    /* Addresses that something is computed from, though nothing uses it. */
    {view, NULL, CODE(DOWN("\x08") "\x48\x8d\x47\x08" RAX_RSI UP("\x08") RET),
     .block = {4, 16}},
    {view, termless,
     CODE(DOWN("\x08") "\x48\x83\xc7\x08" RAX_RSI UP("\x08") RET),
     .block = {4, 16}},
    {view, termless, CODE(DOWN("\x08") "\x8b\xc7" RAX_RSI UP("\x08") RET),
     .block = {4, 14}},
    {view, "a condition is tested that the flags do not hold",
     CODE(DOWN("\x08") "\x48\x3b\xfe\x0f\x92\xc0" RAX_RSI UP("\x08") RET),
     .block = {4, 18}},
    /* A number as an address, and an address as an index. */
    {view, nowhere,
     CODE(DOWN("\x08") "\x48\x8d\x46\x08" RAX_RSI UP("\x08") RET),
     .block = {4, 16}},
    {view, nowhere,
     CODE(DOWN("\x08") "\x48\x8d\x04\x3f" RAX_RSI UP("\x08") RET),
     .block = {4, 16}},
    /* Words of the caller: beyond the arguments, and an argument in a block
       that nothing told of it. */
    {same, "memory outside the frame is read",
     CODE(DOWN("\x08") "\x48\x8b\x44\x24\x18" UP("\x08") RET),
     .block = {4, 14}},
    {seventh, "an argument is read that is not there any more",
     CODE(DOWN("\x08") "\x48\x3b\xfe\x73\x0a\x48\x8b\x44\x24\x10" UP("\x08") RET
          "\xb8\x05\0\0\0" UP("\x08") RET),
     .block = {4, 9, 19, 29}},
};
int main(void) {
  unsigned refused = 0;
  for (; number < sizeof cases / sizeof *cases; number++) {
    const Forged *c = &cases[number];
    Error e;
    Program *p =
        compile((const unsigned char *)c->source, strlen(c->source), &e);
    REQUIRE(p);
    unsigned k = p->ir.nf - 2, blocks = 0, arrays = 0;
    const Function *f = &p->ir.f[k];
    while (blocks < BLOCKS_MOST && c->block[blocks + 1])
      blocks++;
    REQUIRE(f->block_end - f->block == blocks);
    Layout layout;
    layout_all(&p->ir, &layout);
    uint32_t place[VALUES] = {0}, value = 0;
    for (unsigned r = f->first; r < f->end; r++) {
      const Inst *i = &p->ir.ins[r];
      REQUIRE(value + 8 < VALUES);
      if (i->op == ARRAY || i->op == COPY) {
        REQUIRE(arrays < ARRAYS_MOST);
        place[value] = PLACE_FRAME + c->array[arrays++];
        value += 2;
      } else if (is_struct(&p->ir, i->type))
        value += 4;
      else
        value += reference(i->type) ? 2 : 1;
    }
    Witness *w = witness_open(&p->ir, &layout);
    REQUIRE(w);
    Claim claim = {.values = value,
                   .blocks = blocks,
                   .code = (const unsigned char *)c->code,
                   .size = (uint32_t)c->size,
                   .links = c->link,
                   .nlinks = c->links,
                   .block = c->block,
                   .place = place};
    bool accepted = witness_function(w, k, &claim);
    const char *reason = witness_reason(w);
    if (accepted ? c->reason != NULL
                 : !c->reason || strcmp(reason, c->reason) != 0)
      fprintf(stderr, "%s\n", accepted ? "accepted" : reason);
    REQUIRE(accepted == !c->reason);
    REQUIRE(accepted || !strcmp(reason, c->reason));
    refused += !accepted;
    /* A claim with another number of places or blocks is not even read. */
    for (unsigned n = 0; n < 2; n++) {
      Claim shorter = claim;
      shorter.values -= !n;
      shorter.blocks -= n;
      REQUIRE(!witness_function(w, k, &shorter) &&
              !strcmp(witness_reason(w), "a claim speaks of another function"));
    }
    witness_close(w);
    release(p);
  }
  printf("forged functions with memory: %u, refused: %u\n", number, refused);
  return 0;
}
