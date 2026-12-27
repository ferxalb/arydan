/* Calls that need no code, since the function does nothing but give a constant.
   Which of them the generator leaves out, that both agree on it, and that the
   witness accepts none whose function does more: the claim for a program with
   such a call is given to it together with programs in which the function is
   another one. Nothing here runs. */
#include "../ir_tables.h"
#include "backend/native/native.h"
#include "once.h"
#include <stdio.h>
#include <stdlib.h>
static const char *now = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, %s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *source) {
  Error e;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  now = source;
  if (!p)
    fprintf(stderr, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  REQUIRE(p);
  return p;
}
typedef struct {
  const Program *made, *told; /* the second, or NULL to look only */
  unsigned function;
  unsigned char add, drop; /* bits of the claim for every call */
  unsigned operands;       /* that the call is said to have */
  unsigned slots, blocks;  /* and how many more than it has its function */
  unsigned op;             /* or what its instruction is */
  const char *reason;      /* NULL if it has to be accepted, "" for any */
  unsigned spared, called, judged;
} Setting;
static void claimed(void *context, unsigned function, Claim *made) {
  Setting *s = context;
  if (function != s->function)
    return;
  const IR *ir = &s->made->ir;
  const Function *f = &ir->f[function];
  static unsigned char omit[OPS];
  const unsigned n = f->end - f->first;
  memset(omit, 0, n);
  if (made->omit)
    memcpy(omit, made->omit, n);
  s->spared = 0;
  for (unsigned k = 0; k < n; k++)
    s->spared += (omit[k] & OMIT_CALL) != 0;
  s->called = 0;
  for (uint32_t k = 0; k < made->nlinks; k++)
    s->called += made->links[k].target < ir->nf;
  if (!s->told)
    return;
  Program *said = calloc(1, sizeof *said);
  REQUIRE(said);
  ir_copy(&said->ir, &s->told->ir);
  Function *g = &said->ir.f[function];
  REQUIRE(g->end - g->first == n);
  for (unsigned k = 0; k < n; k++)
    if (said->ir.ins[g->first + k].op == CALL) {
      omit[k] = (unsigned char)((omit[k] | s->add) & ~s->drop);
      if (s->operands)
        said->ir.ins[g->first + k].n = (unsigned char)s->operands;
    }
  if (s->op)
    said->ir.ins[0].op = (unsigned char)s->op;
  said->ir.f[0].slot_end += s->slots;
  said->ir.f[0].block_end += s->blocks;
  Claim claim = *made;
  claim.omit = omit;
  Layout layout;
  layout_all(&said->ir, &layout);
  Witness *w = witness_open(&said->ir, &layout);
  REQUIRE(w);
  const bool fine = witness_function(w, function, &claim);
  const bool right =
      fine
          ? !s->reason
          : s->reason && (!*s->reason || !strcmp(s->reason, witness_reason(w)));
  if (!right)
    fprintf(stderr, "%s\n", fine ? "accepted" : witness_reason(w));
  REQUIRE(right);
  s->judged++;
  witness_close(w);
  ir_discard(&said->ir);
  release(said);
}
static void emit(Setting *s) {
  Observer o = {.context = s, .claimed = claimed};
  Object object;
  Error e;
  REQUIRE(emit_observed(s->made, find_target("x86_64-linux"), &object, &e, &o));
  REQUIRE(!o.repeated);
  free_object(&object);
}
/* How many calls the main function of a program leaves out, and makes. */
static void counts(const char *source, unsigned spared, unsigned called) {
  Program *p = build(source);
  Setting s = {.made = p, .function = p->ir.main_id};
  emit(&s);
  if (s.spared != spared || s.called != called)
    fprintf(stderr, "%u left out, %u made\n", s.spared, s.called);
  REQUIRE(s.spared == spared && s.called == called);
  release(p);
}
#define MAIN "fn main()->u64{let x=a() x+1}"
/* The code for the first program, said to be that of the second. */
static void told(const char *made, const char *said, unsigned char add,
                 unsigned char drop, unsigned operands, const char *reason) {
  Program *p = build(made), *q = build(said);
  Setting s = {.made = p,
               .told = q,
               .function = p->ir.main_id,
               .add = add,
               .drop = drop,
               .operands = operands,
               .reason = reason};
  REQUIRE(p->ir.main_id == q->ir.main_id);
  emit(&s);
  REQUIRE(s.judged == 1);
  release(p);
  release(q);
}
/* A function of one instruction that is said to have a slot or a block more, or
   to read the clock or count the arguments. */
static void larger(unsigned slots, unsigned blocks, unsigned op) {
  Program *p = build("fn a()->u64{7} " MAIN);
  Setting s = {.made = p,
               .told = p,
               .function = p->ir.main_id,
               .slots = slots,
               .blocks = blocks,
               .op = op,
               .reason = "a call is left out that gives more than a constant"};
  emit(&s);
  REQUIRE(s.judged == 1);
  release(p);
}
/* A function that is refused is made again with every call in it. */
static void denied(void *context, unsigned function, Claim *made) {
  unsigned *times = context;
  static const unsigned char nothing[OPS];
  if (made->omit && !(*times)++)
    made->omit = nothing;
  (void)function;
}
static void again(void) {
  Program *p = build("fn a()->u64{7} " MAIN);
  unsigned times = 0;
  Observer o = {.context = &times, .claimed = denied};
  Object object;
  Error e;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o));
  REQUIRE(times && o.repeated == 1);
  free_object(&object);
  release(p);
}
int main(void) {
  again();
  larger(1, 0, 0);
  larger(0, 1, 0);
  larger(0, 0, CLOCK);
  larger(0, 0, ARG_COUNT);
  counts("fn a()->u64{7} " MAIN, 1, 0);
  counts("struct T{a:u64,b:u8} fn a()->u64{sizeof(T)} " MAIN, 1, 0);
  counts("struct T{a:u16,b:u8} fn a()->u64{alignof(T)} " MAIN, 1, 0);
  counts("enum E:u8{A=3,B=4} fn a(){E::B} "
         "fn main(){if a()==E::B{return 1} 0}",
         1, 0);
  counts("fn a(){true} fn main(){if a(){return 1} 0}", 1, 0);
  counts("fn a(){-5i8} fn main(){if a()<0i8{return 1} 0}", 1, 0);
  /* As an index, a bound, a divisor, a shift, an argument and in a loop. */
  counts("fn a(){3} fn g(n:u64){n+a()} fn main(){let mut b=array(u8,8) "
         "let mut i=0 while i<a(){b[a()]=b[i]+1 i=i+1} "
         "let w=b[a()..a()+a()] let n=len(w)/a()+(1<<a())%a() "
         "g(a())+n+cast(u64,w[0])+a()-a()*a()/a()}",
         13, 1);
  counts("fn a()->u64{3+4} " MAIN, 0, 1);
  counts("fn a()->u64{let x=7 x} " MAIN, 1, 0);
  counts("fn a()->u64{let mut x=7 x} " MAIN, 0, 1);
  counts("fn a(b:u64)->u64{let mut c=b 7} fn main()->u64{a(1)+1}", 0, 1);
  /* This one is put in where it is called: see tests/conformance/inline.c. */
  counts("fn a(b:u64)->u64{7} fn main()->u64{a(1)+1}", 0, 0);
  counts("fn b()->u64{7} fn a()->u64{b()} " MAIN, 0, 1);
  counts("fn a()->u64{let x=7 let y=1-2 x} " MAIN, 0, 1);
  counts("fn a()->u64{let b=array(u8,2) 7} " MAIN, 0, 1);
  counts("fn a()->u64{let b=own(1) 7} " MAIN, 0, 1);
  counts("fn a()->u64{if true{return 7} 7} " MAIN, 0, 1);

  static const char seven[] = "fn a()->u64{7} " MAIN,
                    more[] = "a call is left out that gives more than a "
                             "constant",
                    missing[] = "a call is missing or goes elsewhere",
                    result[] = "the result is not what the function returns";
  told(seven, seven, 0, 0, 0, NULL);
  told("fn a()->u64{8} " MAIN, "fn a()->u64{sizeof(u64)} " MAIN, 0, 0, 0, NULL);
  told("fn a()->u64{8} " MAIN, "fn a()->u64{alignof(u64)} " MAIN, 0, 0, 0,
       NULL);
  told(seven, "fn a()->u64{8} " MAIN, 0, 0, 0, result);
  told(seven, "fn a()->u64{sizeof(u64)} " MAIN, 0, 0, 0, result);
  told(seven, "fn a()->u64{alignof(u8)} " MAIN, 0, 0, 0, result);
  /* Functions that give 7, or not, and do something besides. */
  static const char *const does[] = {"fn a()->u64{3+4} ",
                                     "fn a()->u64{1-2} ",
                                     "fn a()->u64{let mut x=7 x} ",
                                     "fn a()->u64{let b=array(u8,2) 7} ",
                                     "fn a()->u64{let b=own(1) 7} ",
                                     "fn a()->u64{region{let b=alloc(1)} 7} ",
                                     "fn a()->u64{while true{} 7} ",
                                     "fn a()->u64{if true{return 7} 8} ",
                                     "fn a()->u64{let x=8 7} ",
                                     "fn a()->u64{let x=7 let y=1-2 x} ",
                                     "fn a()->u64{let x=7 let y=own(1) x} "};
  for (unsigned k = 0; k < sizeof does / sizeof *does; k++) {
    char source[200];
    snprintf(source, sizeof source, "%s%s", does[k], MAIN);
    told(seven, source, 0, 0, 0, more);
  }
  told(seven, seven, 0, 0, 1, more); /* a call that takes something */
  told(seven, seven, 0, OMIT_CALL, 0, missing);
  /* A call that is made and said to be left out. */
  told("fn a()->u64{3+4} " MAIN, seven, OMIT_CALL, 0, 0, "");
  told("fn a()->u64{3+4} " MAIN, "fn a()->u64{3+4} " MAIN, OMIT_CALL, 0, 0,
       more);
  told("fn a()->u64{3+4} " MAIN, "fn a()->u64{3+4} " MAIN, 0, 0, 0, NULL);
  /* No other bit leaves a call out. */
  told(seven, seven, OMIT_FIRST | OMIT_SECOND | OMIT_ACCESS, OMIT_CALL, 0,
       missing);
  printf("calls that need no code: checked\n");
  return 0;
}
