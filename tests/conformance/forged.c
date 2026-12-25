/* Functions written by hand for the witness, in pairs: one that does what its
   source says, and one that differs in a way that no change of a single byte
   reaches. Nothing here runs. */
#include "backend/check/check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, case %u\n", __LINE__, #x, number);  \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum { BLOCKS_MOST = 6, VALUES = 64 };
static unsigned number;
typedef struct {
  const char *source; /* the function is the last but main */
  bool fine;
  const char *code;
  size_t size;
  uint32_t block[BLOCKS_MOST + 1]; /* with the end of the last */
  unsigned blocks;
  uint32_t link; /* the only one, at the 4 bytes from here, or 0 */
  uint32_t target;
  /* `crossing` values from this one on, where they lie, and which blocks expect
     them. */
  uint32_t expected, place[2], value, crossing;
  /* Where edi and esi take the span and code of the first operation. */
  uint32_t report;
} Forged;
#define CODE(s) s, sizeof(s) - 1
#define DOWN8 "\x48\x83\xec\x08" /* sub rsp, 8 */
#define UP8 "\x48\x83\xc4\x08"   /* add rsp, 8 */
#define RET "\xc3"
#define RAX_RDI "\x48\x8b\xc7"     /* mov rax, rdi */
#define TOP_RDI "\x48\x89\x3c\x24" /* mov [rsp], rdi */
#define RAX_TOP "\x48\x8b\x04\x24" /* mov rax, [rsp] */
#define FIVE "\xb8\x05\0\0\0"      /* mov eax, 5 */
#define SIX "\xb8\x06\0\0\0"
#define SEVEN "\xb8\x07\0\0\0"
#define CALL "\xe8\0\0\0\0"
#define REPORT "\xbf\0\0\0\0\xbe\0\0\0\0"
#define PAGE_DOWN "\x48\x81\xec\0\x10\0\0" /* sub rsp, 4096 */
#define PAGE_UP "\x48\x81\xc4\0\x10\0\0"
#define NEARLY_TWO_UP "\x48\x81\xc4\xf8\x1f\0\0" /* add rsp, 8184 */
#define TOUCH "\x48\x89\x04\x24"                 /* mov [rsp], rax */
static const char calls[] = "fn g(){}fn f()->u64{g() 5}fn main()->u64{f()}",
                  same[] = "fn f(a:u64)->u64{a}fn main()->u64{f(1)}",
                  either[] = "fn f(a:u64)->u64{if a<1{return 5} 7}"
                             "fn main()->u64{f(1)}",
                  twice[] = "fn f(a:u64,b:u64)->u64{if a<b{return 5} "
                            "if a<b{return 6} 7}fn main()->u64{f(1,2)}",
                  eight[] = "fn g(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,h:u64,"
                            "i:u64){}fn f(a:u64)->u64{g(a,a,a,a,a,a,a,a) a}"
                            "fn main()->u64{f(1)}",
                  ratio[] = "fn f(a:u64,b:u64)->u64{a/b}fn main()->u64{f(6,3)}",
                  seventh[] = "fn f(a:u64,b:u64,c:u64,d:u64,e:u64,g:u64,h:u64)"
                              "->u64{let x=a^b if a<b{return x} x}"
                              "fn main()->u64{f(1,2,3,4,5,6,7)}",
                  sevens[] = "fn g(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,h:u64,"
                             "i:u64){}fn f(a:u64)->u64{if a<1{return 5} "
                             "g(7,7,7,7,7,7,7,7) 7}fn main()->u64{f(1)}";
#define FILL_ARGUMENTS                                                         \
  "\x48\x8b\xf7\x48\x8b\xd7\x48\x8b\xcf\x4c\x8b\xc7\x4c\x8b\xcf"               \
  "\x48\x89\x3c\x24\x48\x89\x7c\x24\x08\x48\x89\x7c\x24\x10"
#define FILL_SEVENS                                                            \
  "\xbf\x07\0\0\0\xbe\x07\0\0\0\xba\x07\0\0\0\xb9\x07\0\0\0"                   \
  "\x41\xb8\x07\0\0\0\x41\xb9\x07\0\0\0"
static const Forged cases[] = {
    {same,
     true,
     CODE(DOWN8 RAX_RDI UP8 RET),
     {4, 12},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* rbx belongs to the caller. */
    {same,
     false,
     CODE(DOWN8 "\x48\x8b\xdf" RAX_RDI UP8 RET),
     {4, 15},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    {same,
     true,
     CODE("\x53\x48\x8b\xdf" RAX_RDI "\x5b" RET),
     {1, 9},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* The word that keeps it is not one to write to. */
    {same,
     false,
     CODE("\x53" TOP_RDI RAX_RDI "\x5b" RET),
     {1, 10},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* rbx and rbp, restored in order and exchanged. */
    {same,
     true,
     CODE("\x53\x55" DOWN8 RAX_RDI UP8 "\x5d\x5b" RET),
     {6, 16},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    {same,
     false,
     CODE("\x53\x55" DOWN8 RAX_RDI UP8 "\x5b\x5d" RET),
     {6, 16},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* Only registers of the caller are kept, each once. */
    {same,
     false,
     CODE("\x57" RAX_RDI "\x5f" RET),
     {1, 6},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    {same,
     false,
     CODE("\x53\x53\x53" RAX_RDI "\x5b\x5b\x5b" RET),
     {3, 10},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* rsp as a value in the middle of a function. */
    {same,
     false,
     CODE(DOWN8 DOWN8 RAX_RDI UP8 UP8 RET),
     {4, 20},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* A second ret, and code between the ret and the end. */
    {same,
     false,
     CODE(DOWN8 RAX_RDI UP8 RET RET),
     {4, 13},
     1,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* Bytes after the blocks that are no trap: xor rax, rdi, twice. */
    {same,
     false,
     CODE(DOWN8 RAX_RDI UP8 RET "\x48\x33\xc7\x48\x33\xc7" CALL "\xcc"),
     {4, 12},
     1,
     19,
     LINK_TRAP,
     0,
     {0},
     0,
     0,
     0},
    /* A word that another block wrote, which no claim mentions. Its term would
       have the number of the constant 5 here. */
    {either,
     true,
     CODE(DOWN8 TOP_RDI "\x48\x83\xff\x01\x73\x0a" FIVE UP8 RET SEVEN UP8 RET),
     {4, 14, 24, 34},
     3,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    {either,
     false,
     CODE(DOWN8 TOP_RDI
          "\x48\x83\xff\x01\x73\x09" RAX_TOP UP8 RET SEVEN UP8 RET),
     {4, 14, 23, 33},
     3,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* The same for flags that another block set. */
    {twice,
     true,
     CODE(DOWN8 "\x48\x3b\xfe\x73\x0a" FIVE UP8 RET
                "\x48\x3b\xfe\x73\x0a" SIX UP8 RET SEVEN UP8 RET),
     {4, 9, 19, 24, 34, 44},
     5,
     0,
     0,
     1u << 2,
     {PLACE_REG + 7, PLACE_REG + 6},
     0,
     2,
     0},
    {twice,
     false,
     CODE(DOWN8 "\x48\x3b\xfe\x73\x0a" FIVE UP8 RET
                "\x73\x0a" SIX UP8 RET SEVEN UP8 RET),
     {4, 9, 19, 21, 31, 41},
     5,
     0,
     0,
     1u << 2,
     {PLACE_REG + 7, PLACE_REG + 6},
     0,
     2,
     0},
    /* After a call neither its registers nor its arguments on the stack hold
       what they did. */
    {eight,
     true,
     CODE("\x48\x83\xec\x18" FILL_ARGUMENTS CALL "\x48\x8b\x44\x24\x10"
          "\x48\x83\xc4\x18" RET),
     {4, 48},
     1,
     34,
     0,
     0,
     {0},
     0,
     0,
     0},
    {eight,
     false,
     CODE("\x48\x83\xec\x18" FILL_ARGUMENTS CALL RAX_TOP
          "\x48\x83\xc4\x18" RET),
     {4, 47},
     1,
     34,
     0,
     0,
     {0},
     0,
     0,
     0},
    {eight,
     false,
     CODE("\x48\x83\xec\x18" FILL_ARGUMENTS CALL RAX_RDI
          "\x48\x83\xc4\x18" RET),
     {4, 46},
     1,
     34,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* A link that no call uses. */
    {same,
     false,
     CODE(DOWN8 RAX_RDI UP8 RET),
     {4, 12},
     1,
     8,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* The upper half of a dividend, and a division before its check. */
    {ratio,
     true,
     CODE(DOWN8 "\x48\x85\xf6\x74\x0d" RAX_RDI
                "\x33\xd2\x48\xf7\xf6" UP8 RET REPORT CALL "\xcc"),
     {4, 22},
     1,
     33,
     LINK_TRAP,
     0,
     {0},
     0,
     0,
     22},
    {ratio,
     false,
     CODE(DOWN8 "\x48\x85\xf6\x74\x0d" RAX_RDI
                "\x33\xc9\x48\xf7\xf6" UP8 RET REPORT CALL "\xcc"),
     {4, 22},
     1,
     33,
     LINK_TRAP,
     0,
     {0},
     0,
     0,
     22},
    {ratio,
     false,
     CODE(DOWN8 RAX_RDI
          "\x33\xd2\x48\xf7\xf6\x48\x85\xf6\x74\x05" UP8 RET REPORT CALL
          "\xcc"),
     {4, 22},
     1,
     33,
     LINK_TRAP,
     0,
     {0},
     0,
     0,
     22},
    /* A trap for another condition before the one that is due. */
    {ratio,
     false,
     CODE(DOWN8 "\x48\x85\xff\x74\x12\x48\x85\xf6\x74\x0d" RAX_RDI
                "\x33\xd2\x48\xf7\xf6" UP8 RET REPORT CALL "\xcc"),
     {4, 27},
     1,
     38,
     LINK_TRAP,
     0,
     {0},
     0,
     0,
     27},
    /* A shift changes the flags. */
    {either,
     false,
     CODE(
         DOWN8
         "\x48\x83\xff\x01\x48\xc1\xe7\x01\x73\x0a" FIVE UP8 RET SEVEN UP8 RET),
     {4, 14, 24, 34},
     3,
     0,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* The eighth argument of a function that has seven. The number of its name
       is that of `x`. */
    {seventh,
     true,
     CODE(DOWN8 RAX_RDI
          "\x48\x33\xc6\x48\x89\x04\x24\x48\x3b\xfe\x73\x09" RAX_TOP UP8 RET
              RAX_TOP UP8 RET),
     {4, 19, 28, 37},
     3,
     0,
     0,
     6,
     {PLACE_FRAME},
     7,
     1,
     0},
    {seventh,
     false,
     CODE(DOWN8 RAX_RDI "\x48\x33\xc6\x48\x89\x04\x24\x48\x3b\xfe\x73\x0a"
                        "\x48\x8b\x44\x24\x18" UP8 RET RAX_TOP UP8 RET),
     {4, 19, 29, 38},
     3,
     0,
     0,
     6,
     {PLACE_FRAME},
     7,
     1,
     0},
    /* Arguments on the stack that another block wrote. */
    {sevens,
     false,
     CODE("\x48\x83\xec\x18" TOP_RDI "\x48\x89\x7c\x24\x08"
          "\x48\x83\xff\x01\x73\x0a" FIVE
          "\x48\x83\xc4\x18" RET FILL_SEVENS CALL SEVEN "\x48\x83\xc4\x18" RET),
     {4, 19, 29, 76},
     3,
     62,
     0,
     0,
     {0},
     0,
     0,
     0},
    {sevens,
     true,
     CODE("\x48\x83\xec\x18" TOP_RDI "\x48\x89\x7c\x24\x08"
          "\x48\x83\xff\x01\x73\x0a" FIVE "\x48\x83\xc4\x18" RET FILL_SEVENS
          "\x48\xc7\x04\x24\x07\0\0\0"
          "\x48\xc7\x44\x24\x08\x07\0\0\0" CALL SEVEN "\x48\x83\xc4\x18" RET),
     {4, 19, 29, 93},
     3,
     79,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* What stays below the last write of the prologue, up to the word of the
       call: 4,104 bytes, 4,096 and, after a write to the page, 8. */
    {calls,
     false,
     CODE("\x53" PAGE_DOWN CALL FIVE PAGE_UP "\x5b" RET),
     {8, 27},
     1,
     9,
     0,
     0,
     {0},
     0,
     0,
     0},
    {calls,
     true,
     CODE("\x48\x81\xec\xf8\x0f\0\0" CALL FIVE "\x48\x81\xc4\xf8\x0f\0\0" RET),
     {7, 25},
     1,
     8,
     0,
     0,
     {0},
     0,
     0,
     0},
    {calls,
     true,
     CODE("\x53" PAGE_DOWN TOUCH CALL FIVE PAGE_UP "\x5b" RET),
     {12, 31},
     1,
     13,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* Two pages, with a write to the first, to neither and to a word above. */
    {calls,
     true,
     CODE(PAGE_DOWN TOUCH
          "\x48\x81\xec\xf8\x0f\0\0" CALL FIVE NEARLY_TWO_UP RET),
     {18, 36},
     1,
     19,
     0,
     0,
     {0},
     0,
     0,
     0},
    {calls,
     false,
     CODE(PAGE_DOWN "\x48\x81\xec\xf8\x0f\0\0" CALL FIVE NEARLY_TWO_UP RET),
     {14, 32},
     1,
     15,
     0,
     0,
     {0},
     0,
     0,
     0},
    {calls,
     false,
     CODE(PAGE_DOWN "\x48\x89\x44\x24\x08\x48\x81\xec\xf8\x0f\0\0" CALL FIVE
              NEARLY_TWO_UP RET),
     {19, 37},
     1,
     20,
     0,
     0,
     {0},
     0,
     0,
     0},
    /* The rest in two steps, and a rest of a whole page. */
    {calls,
     false,
     CODE(PAGE_DOWN TOUCH DOWN8
          "\x48\x81\xec\xf0\x0f\0\0" CALL FIVE NEARLY_TWO_UP RET),
     {22, 40},
     1,
     23,
     0,
     0,
     {0},
     0,
     0,
     0},
    {calls,
     false,
     CODE("\x53" PAGE_DOWN TOUCH PAGE_DOWN CALL FIVE
          "\x48\x81\xc4\0\x20\0\0\x5b" RET),
     {19, 38},
     1,
     20,
     0,
     0,
     {0},
     0,
     0,
     0},
};
int main(void) {
  for (; number < sizeof cases / sizeof *cases; number++) {
    const Forged *c = &cases[number];
    Error e;
    Program *p = compile((const unsigned char *)c->source,
                         (unsigned)strlen(c->source), &e);
    REQUIRE(p);
    unsigned k = p->ir.nf - 2;
    const Function *f = &p->ir.f[k];
    REQUIRE(f->block_end - f->block == c->blocks &&
            f->end - f->first + f->slot_end - f->slot <= VALUES);
    Layout layout;
    layout_all(&p->ir, &layout);
    Witness *w = witness_open(&p->ir, &layout);
    REQUIRE(w);
    Link link = {c->link, c->target};
    uint32_t place[VALUES] = {0}, global[2] = {c->value, c->value + 1};
    place[c->value] = c->place[0];
    place[c->value + 1] = c->place[1];
    uint64_t live[BLOCKS_MOST] = {0};
    for (unsigned b = 0; b < c->blocks; b++)
      live[b] = c->expected >> b & 1 ? (1u << c->crossing) - 1 : 0;
    unsigned char code[256];
    REQUIRE(c->size <= sizeof code);
    memcpy(code, c->code, c->size);
    if (c->report) {
      const Inst *i = &p->ir.ins[f->first + f->arity];
      uint32_t start = i->at.start | 402u << 20, end = i->at.end;
      for (unsigned n = 0; n < 4; n++) {
        code[c->report + 1 + n] = (unsigned char)(start >> 8 * n);
        code[c->report + 6 + n] = (unsigned char)(end >> 8 * n);
      }
    }
    Claim claim = {.values = f->end - f->first + f->slot_end - f->slot,
                   .blocks = c->blocks,
                   .code = code,
                   .size = (uint32_t)c->size,
                   .links = &link,
                   .nlinks = c->link != 0,
                   .block = c->block,
                   .place = place,
                   .global = global,
                   .nglobal = c->crossing,
                   .live = live,
                   .words = 1};
    bool accepted = witness_function(w, k, &claim);
    if (accepted != c->fine)
      fprintf(stderr, "%s\n", witness_reason(w));
    REQUIRE(accepted == c->fine);
    witness_close(w);
    release(p);
  }
  printf("forged functions: %u\n", number);
  return 0;
}
