/* Storage that is reached when it must not be. EryIR is changed after it was
   validated, so that a function uses a buffer that was moved, released or
   closed, loses one, or writes where it may only read. The generator believes
   it and makes code and claims that agree with it. The witness has to refuse
   each of them by itself, for the reason that is written here, and code that
   leaves out or moves a check is refused in the same way. Nothing here runs. */
#include "backend/check/decode.h"
#include "backend/native/native.h"
#include "holding.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *source;
static unsigned number;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\ncase %u: %s\n", __LINE__, #x,       \
              number, source);                                                 \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *text) {
  source = text;
  Error e = {0};
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
/* The n-th instruction of a kind in the program, from 0. */
static unsigned find(const IR *p, unsigned op, unsigned n) {
  for (unsigned k = 0; k < p->count; k++)
    if (p->ins[k].op == op && !n--)
      return k;
  REQUIRE(false && "no such instruction");
  return 0;
}
static bool uses_operands(const Inst *i) { return i->op == MAKE; }
static void renumber(unsigned *r, unsigned a) {
  *r = *r == a ? a + 1 : *r == a + 1 ? a : *r;
}
/* Instructions a and a + 1 change places, and with them their registers. */
static void exchange(IR *p, unsigned a) {
  Inst first = p->ins[a];
  p->ins[a] = p->ins[a + 1];
  p->ins[a + 1] = first;
  for (unsigned k = 0; k < p->count; k++)
    if (!uses_operands(&p->ins[k]))
      for (unsigned n = 0; n < p->ins[k].n; n++)
        renumber(&p->ins[k].arg[n], a);
  for (unsigned k = 0; k < p->noperands; k++)
    renumber(&p->operands[k], a);
  for (unsigned b = 0; b < p->nb; b++)
    renumber(&p->blocks[b].value, a);
}
/* An instruction that does nothing takes the place of one. */
static void nothing(Inst *i) {
  *i = (Inst){.op = CONSTANT, .type = U64, .at = i->at};
}
static void after_move(IR *p) { /* len(b) becomes len(a) */
  p->ins[find(p, LEN, 0)].arg[0] = p->ins[find(p, MOVE, 0)].arg[0];
}
static void after_drop(IR *p) { exchange(p, find(p, DROP, 0) - 1); }
static void twice(IR *p) {
  unsigned drop = find(p, DROP, 0), unused = find(p, CONSTANT, 1);
  REQUIRE(unused + 1 < drop && p->ins[unused].value == 77);
  Inst again = p->ins[drop];
  p->ins[unused] = again;
}
static void no_drop(IR *p) { nothing(&p->ins[find(p, DROP, 0)]); }
static void later_drop(IR *p) { nothing(&p->ins[find(p, DROP, 1)]); }
/* The first instruction of one kind moves to behind the last of another. */
static void sink(IR *p, unsigned op, unsigned past) {
  unsigned at = find(p, op, 0), last = at;
  for (unsigned k = at; k < p->count; k++)
    last = p->ins[k].op == past ? k : last;
  for (; at < last; at++)
    exchange(p, at);
}
static void stale(IR *p) { /* the write goes behind the view that it ends */
  sink(p, SET, SLICE);
}
static void closed(IR *p) { /* the last read is of the region's buffer */
  p->ins[find(p, INDEX, 0)].arg[0] = find(p, ALLOC, 0);
}
static void elsewhere(IR *p) { /* an array that only one way makes */
  p->ins[find(p, INDEX, 0)].arg[0] = find(p, ARRAY, 0);
}
static void through_view(IR *p) {
  p->ins[find(p, SET, 0)].arg[0] = p->f[0].first;
}
static void lent_view(IR *p) {
  p->ins[find(p, BORROW, 0)].arg[0] = p->f[1].first;
}
static void copied(IR *p) { /* a member that owns is read like a number */
  Inst *i = &p->ins[find(p, EXTRACT, 0)];
  i->target = 1;
  i->type = HEAP;
  i->elem = U8;
}
static void escaping(IR *p) {
  p->f[0].returns = VIEW;
  p->f[0].elem = U64;
  p->blocks[p->f[0].block].value = p->f[0].first;
}
static void moved_in(IR *p) { /* the same owner in two members */
  p->operands[p->ins[find(p, MAKE, 0)].arg[0] + 1] =
      p->operands[p->ins[find(p, MAKE, 0)].arg[0]];
}
static void moved_call(IR *p) { /* what a call took is read after it */
  p->ins[find(p, LEN, 1)].arg[0] = find(p, NEW, 0);
}
static void passed_twice(IR *p) { /* one owner for two parameters */
  p->ins[find(p, NEW, 1)].op = MOVE;
  p->ins[find(p, MOVE, 0)].arg[0] = find(p, NEW, 0);
  p->ins[find(p, CALL, 0)].arg[0] = p->ins[find(p, CALL, 0)].arg[1];
}
static void struct_twice(IR *p) { /* the same with a struct */
  p->ins[find(p, CALL, 0)].arg[0] = p->ins[find(p, CALL, 0)].arg[1];
}
static void passed_and_lent(IR *p) { /* a view of what the call takes */
  p->ins[find(p, SLICE, 0)].arg[0] = p->ins[find(p, CALL, 0)].arg[0];
}
static void view_as_loan(IR *p) { /* a view for a parameter that is written */
  p->ins[find(p, CALL, 0)].arg[0] = p->f[1].first;
}
static void replaced_view(IR *p) { /* the view of a member after its end */
  sink(p, REPLACE, SLICE);
}
static void unowned(IR *p) { /* a struct that was moved is read */
  p->ins[find(p, EXTRACT, 0)].arg[0] = p->ins[find(p, MOVE, 0)].arg[0];
}
static void lent_out(IR *p) { /* a view goes on behind a call that writes */
  sink(p, CALL, SLICE);
}
static void copied_elsewhere(IR *p) { /* a copy of what only one way makes */
  p->ins[find(p, COPY, 0)].arg[0] = find(p, ARRAY, 0);
}
static void twice_replaced(IR *p) { /* what was moved goes into a member */
  p->ins[find(p, REPLACE, 0)].arg[1] = p->ins[find(p, MOVE, 0)].arg[0];
}
/* 0 leads to 4, 4 to 2 and 2 to 3, which reads the array that 1 makes. So what
   3 has is known only after the blocks were gone through more than once. */
static void backwards(IR *p) {
  Block *b = &p->blocks[p->f[0].block];
  uint32_t zero = p->f[0].block;
  REQUIRE(p->f[0].block_end - zero > 4 && b[3].term == RETURN);
  p->ins[find(p, INDEX, 1)].arg[0] = find(p, ARRAY, 0);
  b[0].term = b[4].term = b[2].term = JUMP;
  b[0].to = zero + 4;
  b[4].to = zero + 2;
  b[2].to = zero + 3;
}
static void late_read(IR *p) { /* a window outlives the move of its buffer */
  sink(p, CALL, MOVE);
}
/* A loop that nothing enters and nothing leaves, where a window is read before
   it is made. So only the buffer that is made again before it can end it. */
static void last_round(IR *p) {
  Block *b = &p->blocks[p->f[0].block];
  REQUIRE(p->f[0].block_end - p->f[0].block == 6 && b[1].term == BRANCH);
  b[0].to = b[1].other;
  b[1].term = JUMP;
  for (unsigned k = 0; k < p->count; k++)
    if (p->ins[k].op == DROP)
      nothing(&p->ins[k]);
  p->ins[find(p, INDEX, 0)].arg[0] = p->ins[find(p, INDEX, 1)].arg[0];
}
#define TWO "fn f(a:mut u64[],b:mut u64[]){a[0]=1 b[0]=2}"
#define AT_ONCE "storage is lent for writing and used at once"
static void outer_buffer(IR *p) { p->ins[find(p, ALLOC, 1)].target = 1; }
static void exits_change(IR *p) {
  unsigned a = find(p, REGION_EXIT, 0), b = find(p, REGION_EXIT, 1);
  uint32_t target = p->ins[a].target;
  p->ins[a].target = p->ins[b].target;
  p->ins[b].target = target;
}
static void no_exit(IR *p) { nothing(&p->ins[find(p, REGION_EXIT, 0)]); }
static void enters_again(IR *p) { p->ins[find(p, REGION_ENTER, 1)].target = 1; }
static void enters_elsewhere(IR *p) { /* what was inside of another is not */
  p->ins[find(p, REGION_ENTER, 2)].target = 2;
}
static void no_region(IR *p) {
  p->ins[find(p, ALLOC, 0)].target = p->ins[find(p, REGION_ENTER, 0)].target =
      p->ins[find(p, REGION_EXIT, 0)].target = p->nr + 1;
}
static void unled(IR *p) { /* nothing leads to the block with the region */
  Block *b = &p->blocks[p->f[0].block];
  REQUIRE(b->term == BRANCH);
  b->term = JUMP;
  b->to = b->other;
}
/* The window that is made second begins one element earlier, or where the
   storage does. */
static void overlaps(IR *p) {
  Inst *i = &p->ins[p->ins[find(p, BORROW, 1)].arg[1]];
  REQUIRE(i->op == CONSTANT && i->value);
  i->value--;
}
static void first_bound(IR *p) { /* it begins where the first one does */
  p->ins[find(p, BORROW, 1)].arg[1] = p->ins[find(p, BORROW, 0)].arg[1];
}
static void lent_twice(IR *p) {
  p->ins[find(p, CALL, 0)].arg[1] = p->ins[find(p, CALL, 0)].arg[0];
}
static void other_sign(IR *p) { /* n - k where it was n + k */
  p->ins[p->ins[find(p, BORROW, 1)].arg[1]].op = SUB;
}
static void narrower(IR *p) { /* the write of the slot goes between the loads */
  unsigned store = find(p, STORE, 1);
  unsigned second = p->ins[find(p, BORROW, 1)].arg[1];
  REQUIRE(p->ins[second].op == LOAD && store > second);
  while (store-- > second)
    exchange(p, store);
}
static void view_of_loan(IR *p) { /* what is read lies in what is written */
  p->ins[find(p, SLICE, 0)].arg[0] = p->ins[find(p, BORROW, 0)].arg[0];
}
static void window_of_window(IR *p) { /* the bounds count from elsewhere */
  p->ins[find(p, BORROW, 0)].arg[0] = p->ins[find(p, SLICE, 0)].arg[0];
}
/* The slot is written between the two loads, in a block that comes after both.
 */
static void written_later(IR *p) {
  Block *b = &p->blocks[p->f[p->nf - 2].block];
  REQUIRE(b[0].term == BRANCH && b[2].term == RETURN);
  nothing(&p->ins[find(p, DROP, 1)]);
  p->ins[find(p, BORROW, 1)].arg[1] = find(p, LOAD, 1);
  b[0].term = JUMP;
  b[0].to = b[0].other;
  b[2].term = JUMP;
  b[2].to = p->f[p->nf - 2].block + 1;
}
static const struct {
  const char *source, *reason;
  void (*edit)(IR *);
} edits[] = {
    {"fn main()->u64{let mut a=own(3) let b=move(a) len(b)}",
     "a value is used that did not reach its block", after_move},
    {"fn main()->u64{let a=own(3) a[0]}",
     "a value is used that did not reach its block", after_drop},
    {"fn main()->u64{let a=own(3) let z=77 let n=a[1] n}",
     "a value is used that did not reach its block", twice},
    {"fn main()->u64{let a=own(3) 5}",
     "a function returns and leaves a buffer behind", no_drop},
    {"fn main()->u64{let a=own(3) let n=a[0] if n<1{return 7} n}",
     "a buffer is lost on the way to the next block", later_drop},
    {"fn main()->u64{let mut a=own(3) a=own(4) len(a)}",
     "a buffer is lost to a new one", no_drop},
    {"fn main()->u64{let mut a=own(3) a[0]=1 let b=a[1..2] b[0]}",
     "a value is used that did not reach its block", stale},
    {"fn main()->u64{let k=array(3) region{let a=alloc(3)} k[0]}",
     "a value is used that did not reach its block", closed},
    {"fn f(c:bool)->u64{if c{let a=[1,2] return 1} let b=[3,4] b[0]}"
     "fn main()->u64{f(true)}",
     "a value is used that did not reach its block", elsewhere},
    {"fn g(v:u64[])->u64{let mut a=[1,2] a[1]=5 v[0]}fn main()->u64{let a=[1] "
     "g(a[..])}",
     "a view is written through", through_view},
    {"fn f(d:mut u64[]){d[0]=1}fn g(v:u64[])->u64{let mut a=[1,2] f(a[..]) "
     "v[0]}fn main()->u64{let a=[1] g(a[..])}",
     "a view is lent for writing", lent_view},
    {"struct P{n:u64,d:own u8[]}fn main()->u64{let p=P{n:1,d:own(u8,2)} "
     "let q=p.n q}",
     "an owner is copied", copied},
    {"fn f(a:u64[])->u64{len(a)}fn main()->u64{let a=[1] f(a[..])}",
     "a function returns storage that it borrows", escaping},
    {"struct P{l:own u8[],r:own u8[]}fn main()->u64{let a=own(u8,1) "
     "let b=own(u8,2) let p=P{l:move(a),r:move(b)} len(p.l)}",
     "a value is used that did not reach its block", moved_in},
    {"fn f(a:own u64[])->u64{len(a)}fn main()->u64{let a=own(3) let b=own(4) "
     "let n=f(move(a)) n+len(b)}",
     "a value is used that did not reach its block", moved_call},
    {"struct P{d:own u64[]}fn main()->u64{let mut p=P{d:own(2)} p.d=own(3) let "
     "v=p.d[..] v[0]}",
     "a value is used that did not reach its block", replaced_view},
    {"struct P{n:u64,d:own u8[]}fn main()->u64{let p=P{n:1,d:own(u8,2)} "
     "let q=move(p) q.n}",
     "a member is read of what owns nothing", unowned},
    {"fn g(v:u64[])->u64{v[0]}fn main()->u64{let a=own(3) let n=g(a[..]) let "
     "b=move(a) "
     "n+len(b)}",
     "a value is used that did not reach its block", late_read},
    {"fn f(a:u64)->u64{while a<1{let b=own(1) let k=[5] let n=k[0] if n<2{let "
     "z=1} let v=b[..] let m=v[0]} a}"
     "fn main()->u64{f(1)}",
     "a value is used that did not reach its block", last_round},
    {"fn f(a:u64)->u64{while a<1{let b=array(1) let k=[5] let n=k[0] if "
     "n<2{let "
     "z=1} let v=b[..] let m=v[0]} a}"
     "fn main()->u64{f(1)}",
     "a value is used that did not reach its block", last_round},
    {"fn g(d:mut u64[]){d[0]=1}fn main()->u64{let mut a=own(3) g(a[..]) let "
     "b=a[1..2] b[0]}",
     "a value is used that did not reach its block", lent_out},
    {"fn f(c:bool)->u64{if c{let a=[1,2] return 1} let b=[3,4] let d=copy(b) "
     "d[0]}fn main()->u64{f(true)}",
     "a value is used that did not reach its block", copied_elsewhere},
    {"fn f(a:u64)->u64{if a<1{let x=[1,2] return x[0]} if a<2{let y=[3,4] "
     "return y[0]} if a<3{return 3} 4}fn main()->u64{f(1)}",
     "a value is used that did not reach its block", backwards},
    {"fn main()->u64{let a=own(3) let mut i=a[0] while i<3{i=i+1} i}",
     "a buffer is lost on the way to the next block", no_drop},
    {"struct P{l:own u64[],r:own u64[]}fn main()->u64{let mut "
     "p=P{l:own(1),r:own(2)} p.r[0]=1 let v=p.r[..] let w=v[..1] w[0]}",
     "a value is used that did not reach its block", stale},
    /* A loop follows, which would find something else to refuse. */
    {"struct P{l:own u8[],r:own u8[]}fn main()->u64{let a=own(u8,1) "
     "let b=own(u8,2) let p=P{l:move(a),r:move(b)} let mut i=0 "
     "while i<3{i=i+1} i+len(p.l)}",
     "a value is used that did not reach its block", moved_in},
    {"struct P{d:own u64[]}fn main()->u64{let mut p=P{d:own(2)} let a=own(1) "
     "let b=move(a) p.d=own(3) let mut i=0 while i<3{i=i+1} i+len(p.d)}",
     "a value is used that did not reach its block", twice_replaced},
    {"fn f(a:own u8[],b:own u8[])->u64{len(a)+len(b)}fn main()->u64{let "
     "a=own(u8,1) let b=own(u8,1) f(move(a),move(b))}",
     "an owner is handed over and used at once", passed_twice},
    {"fn f(a:own u8[],v:u8[])->u64{len(a)+len(v)}fn main()->u64{let "
     "a=own(u8,1) let b=own(u8,1) f(move(a),b[..])}",
     "an owner is handed over and used at once", passed_and_lent},
    {"struct P{n:u64,d:own u8[]}fn f(a:P,b:P)->u64{a.n+b.n}fn main()->u64{"
     "let a=P{n:1,d:own(u8,1)} let b=P{n:2,d:own(u8,1)} f(move(a),move(b))}",
     "an owner is handed over and used at once", struct_twice},
    {"fn f(b:mut u8[]){b[0]=1}fn h(v:u8[]){let mut x=array(u8,2) f(x[..])}"
     "fn main()->u64{let y=own(u8,2) h(y[..]) 0}",
     "a view is lent for writing", view_as_loan},
    {"fn main()->u64{region{let a=alloc(3) region{let b=alloc(4) "
     "let n=b[0]}} 0}",
     "a buffer is not of the innermost region", outer_buffer},
    {"fn main()->u64{region{let a=alloc(3) region{let b=alloc(4)}} 0}",
     "a region closes before one inside of it", exits_change},
    {"fn main()->u64{region{let a=alloc(3)} 0}",
     "a function returns and leaves a region open", no_exit},
    {"fn f(c:bool)->u64{if c{region{let a=alloc(3)}} 0}fn main()->u64{"
     "f(true)}",
     "two ways to a block have other regions open", no_exit},
    {"fn main()->u64{region{let a=alloc(3) region{let n=1}} 0}",
     "a region opens that is open", enters_again},
    {"fn main()->u64{region{region{let n=1}} region{let n=2} 0}",
     "a region opens inside of two others", enters_elsewhere},
    {"fn main()->u64{region{let a=alloc(3)} 0}", "a region does not exist",
     no_region},
    {"fn f(c:bool)->u64{if c{region{let a=alloc(3)}} 0}fn main()->u64{"
     "f(true)}",
     "a region is used where nothing leads", unled},
    {TWO "fn main()->u64{let mut a=own(4) f(a[..2],a[2..]) 0}", AT_ONCE,
     overlaps},
    {TWO "fn main()->u64{let mut a=own(4) let n=len(a)/2 f(a[n..n+1],a[n+1..]) "
         "0}",
     AT_ONCE, first_bound},
    {TWO "fn main()->u64{let mut a=own(4) let mut b=own(4) f(a[..],b[..]) 0}",
     AT_ONCE, lent_twice},
    {TWO "fn main()->u64{let mut a=own(4) let n=len(a)/2 let k=n/2 "
         "f(a[..n],a[n+k..]) 0}",
     AT_ONCE, other_sign},
    {TWO "fn main()->u64{let mut a=own(4) let mut n=len(a)/2 let v=a[0] "
         "f(a[..n],a[n..]) n=v 0}",
     AT_ONCE, narrower},
    {"fn f(a:mut u64[],b:u64[]){a[0]=b[0]}fn main()->u64{let mut a=own(4) "
     "let b=own(4) f(a[..],b[..]) 0}",
     AT_ONCE, view_of_loan},
    {"fn f(a:mut u64[],b:u64[]){a[0]=b[0]}fn main()->u64{let a=own(4) let mut "
     "o=own(4) let v=a[2..] f(o[2..3],v[..1]) 0}",
     AT_ONCE, window_of_window},
    {TWO "fn g(c:bool)->u64{let mut a=own(4) let mut n=len(a)/2 let u=n if "
         "c{let w=n f(a[..u],a[u..]) return w} n=1 n}fn main()->u64{g(true)}",
     AT_ONCE, written_later},
};
/* What the witness has to find apart by itself, or in order. */
static const char *const fine[] = {
    TWO "fn main()->u64{let mut a=own(4) f(a[..2],a[2..]) 0}",
    TWO "fn main()->u64{let mut a=own(4) f(a[3..],a[1..2]) 0}",
    TWO "fn main()->u64{let mut a=own(9) let n=len(a)/2 let k=n/2 "
        "f(a[..n-k],a[n..]) f(a[k+n..],a[..n]) f(a[n+k+1..],a[1+k..n+k]) 0}",
    TWO "fn main()->u64{let mut a=own(9) let mut n=0 while n<8{"
        "f(a[..n+1],a[n+1..]) n=n+1} 0}",
    "fn f(a:mut u64[],b:mut u64[],c:mut u64[]){a[0]=1 b[0]=2 c[0]=3}"
    "fn main()->u64{let mut a=own(9) let i=len(a)/4 let j=len(a)/2 "
    "f(a[..i],a[j..],a[i..j]) f(a[..i],a[i..j],a[j..]) 0}",
    "struct P{l:own u64[],r:own u64[]}" TWO
    "fn main()->u64{let mut p=P{l:own(1),r:own(2)} f(p.l[..],p.r[..]) 0}",
    "fn f(c:u64)->u64{let mut i=0 while i<c{region{let a=alloc(3) if i==1{"
    "region{let b=alloc(4)}} else {region{let b=alloc(5)}}} i=i+1} i}"
    "fn main()->u64{f(3)}",
};
static void accepted_meaning(void) {
  for (number = 0; number < sizeof fine / sizeof *fine; number++) {
    Program *p = build(fine[number]);
    Object object;
    Error e = {0};
    Observer o = {0};
    bool made = emit_observed(p, find_target("x86_64-linux"), &object, &e, &o);
    if (!made)
      fprintf(stderr, "%s\n", o.reason ? o.reason : "");
    REQUIRE(made && !o.repeated);
    free_object(&object);
    release(p);
  }
}
static void changed_meaning(void) {
  for (number = 0; number < sizeof edits / sizeof *edits; number++) {
    Program *p = build(edits[number].source);
    Object object;
    Error e = {0};
    Observer o = {0};
    REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
            !o.repeated);
    free_object(&object);
    edits[number].edit(&p->ir);
    /* Validation refuses it as well, so no such program comes this far. */
    REQUIRE(!validate(&p->ir));
    bool made = emit_observed(p, find_target("x86_64-linux"), &object, &e, &o);
    if (made || e.code != 505 || !o.reason ||
        strcmp(o.reason, edits[number].reason))
      fprintf(stderr, "%s, E%u: %s\n", made ? "accepted" : "refused", e.code,
              o.reason ? o.reason : "");
    REQUIRE(!made && e.code == 505 && !object.bytes && o.reason &&
            !strcmp(o.reason, edits[number].reason));
    release(p);
  }
}

/* The code of a function and its claim, of which the code can be written. */
typedef struct {
  unsigned char code[4096];
  Link link[64];
  uint32_t block[64], place[512], global[512];
  uint64_t live[512];
  Claim claim;
  LeftOut out;
  unsigned values, blocks;
} Kept;
static Kept kept;
static const Program *current;
static unsigned wanted;
static void keep(void *context, unsigned k, Claim *c) {
  const Function *f = &current->ir.f[k];
  (void)context;
  if (k != wanted)
    return;
  kept.blocks = f->block_end - f->block;
  kept.values = values_of(&current->ir, f);
  REQUIRE(c->size <= sizeof kept.code && c->nlinks <= 64 && kept.blocks < 64 &&
          kept.values <= 512 && c->nglobal <= 512 &&
          (size_t)kept.blocks * c->words <= 512);
  kept.claim = *c;
  kept.claim.code = memcpy(kept.code, c->code, c->size);
  if (c->nlinks)
    memcpy(kept.link, c->links, c->nlinks * sizeof *c->links);
  kept.claim.links = kept.link;
  kept.claim.block =
      memcpy(kept.block, c->block, (kept.blocks + 1) * sizeof *c->block);
  kept.claim.place =
      memcpy(kept.place, c->place, kept.values * sizeof(uint32_t));
  if (c->nglobal)
    memcpy(kept.global, c->global, c->nglobal * sizeof *c->global);
  kept.claim.global = kept.global;
  if (c->words)
    memcpy(kept.live, c->live,
           (size_t)kept.blocks * c->words * sizeof *c->live);
  kept.claim.live = kept.live;
  free_left_out(&kept.out);
  kept.out = copy_left_out(&current->ir, k, c, &kept.claim);
}
/* The offsets of the instructions of the kept function. */
static uint32_t at_[2048];
static Decoded is[2048];
static unsigned instructions(void) {
  unsigned n = 0;
  for (uint32_t at = 0; at < kept.claim.size; n++) {
    unsigned size = decode(kept.code + at, kept.claim.size - at, &is[n]);
    REQUIRE(size && n + 1 < 2048);
    at_[n] = at;
    at += size;
  }
  at_[n] = kept.claim.size;
  return n;
}
/* xor eax, eax as often as it fits, and mov rax, rax for an odd rest. */
static void blank(uint32_t from, uint32_t to) {
  REQUIRE(to - from > 1);
  for (; to - from != 3 && from < to; from += 2)
    memcpy(kept.code + from, "\x33\xc0", 2);
  if (from < to)
    memcpy(kept.code + from, "\x48\x8b\xc0", 3);
}
/* An owner that a loop makes again while it holds the last one. The claim says
   that the loop expects it, so nothing is lost on an edge. That a way into the
   loop cannot bring it is why nothing leads there. */
static void made_again(const char *text) {
  Program *p = build(text);
  current = p;
  wanted = p->ir.nf - 2;
  const Function *f = &p->ir.f[wanted];
  Block *b = &p->ir.blocks[f->block];
  REQUIRE(f->block_end - f->block == 4 && b[1].term == BRANCH);
  unsigned owner = p->ir.ins[find(&p->ir, DROP, 0)].arg[0];
  no_drop(&p->ir);
  nothing(&p->ir.ins[find(&p->ir, LT, 0)]);
  b[0].to = b[1].other;
  b[1].term = JUMP;
  Object object;
  Error e;
  Observer o = {.claimed = keep};
  /* Nobody is told of what is lost where nothing returns. */
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
          !o.repeated);
  free_object(&object);
  uint32_t value = 0;
  for (unsigned r = f->first; r < owner; r++)
    value += reference(p->ir.ins[r].type) ? 2 : 1;
  REQUIRE(kept.claim.words < 2 && kept.claim.nglobal < 64);
  uint32_t mine = kept.claim.nglobal++;
  kept.global[mine] = value;
  kept.place[value] = PLACE_REG; /* rax, where it is made */
  for (unsigned k = 0; k < 4 && !kept.claim.words; k++)
    kept.live[k] = 0;
  kept.claim.words = 1;
  kept.live[1] |= UINT64_C(1) << mine;
  kept.live[2] |= UINT64_C(1) << mine;
  Layout layout;
  layout_all(&p->ir, &layout);
  Witness *w = witness_open(&p->ir, &layout);
  REQUIRE(w && !witness_function(w, wanted, &kept.claim));
  if (strcmp(witness_reason(w), "a buffer is lost to a new one"))
    fprintf(stderr, "%s\n", witness_reason(w));
  REQUIRE(!strcmp(witness_reason(w), "a buffer is lost to a new one"));
  witness_close(w);
  release(p);
}
static unsigned long refused;
/* The checks that cannot fail: 0 is not above anything and a length not above
   itself, so the open end of a range needs none, nor does a written index into
   storage of a written length. */
static unsigned certain(const char *text) {
  unsigned n = 0;
  for (const char *at = text; (at = strstr(at, "..")); at += 2)
    n += (at[-1] == '[' ? 1u : 0u) + (at[2] == ']' ? 1u : 0u);
  for (const char *at = text; (at = strchr(at, '[')); at++)
    if (at[1] >= '0' && at[1] <= '9' &&
        at[1 + strspn(at + 1, "0123456789")] == ']')
      n++;
  return n;
}
static void must_not(Witness *w, const char *what) {
  if (witness_function(w, wanted, &kept.claim)) {
    fprintf(stderr, "%s\n", what);
    REQUIRE(false && "accepted");
  }
  refused++;
}
static unsigned told; /* constants of allocations that were changed */
static bool asks_for_storage(uint32_t at) {
  for (uint32_t k = 0; k < kept.claim.nlinks; k++)
    if (kept.link[k].at == at)
      return kept.link[k].target == LINK_ROUTINE(ROUTINE_ALLOC) ||
             kept.link[k].target == LINK_ROUTINE(ROUTINE_NEW);
  return false;
}
/* Every check of bounds and every call of the runtime is left out in turn, and
   every call goes to each of the other routines. */
static void changed_code(const char *text) {
  unsigned spared = 0;
  Program *p = build(text);
  current = p;
  Layout layout;
  layout_all(&p->ir, &layout);
  Witness *w = witness_open(&p->ir, &layout);
  REQUIRE(w);
  for (wanted = 0; wanted < p->ir.nf; wanted++) {
    Object object;
    Error e;
    Observer o = {.claimed = keep};
    REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
            !o.repeated);
    free_object(&object);
    REQUIRE(witness_function(w, wanted, &kept.claim));
    unsigned n = instructions();
    static unsigned char was[sizeof kept.code];
    memcpy(was, kept.code, sizeof was);
    uint32_t traps = kept.block[kept.blocks];
    for (unsigned k = 1; k < n; k++) {
      /* A comparison and the jump to its trap. */
      if (is[k].op == D_JCC && at_[k + 1] + (uint32_t)is[k].distance >= traps &&
          (is[k - 1].op == D_CMP || is[k - 1].op == D_TEST)) {
        blank(at_[k - 1], at_[k + 1]);
        spared += witness_function(w, wanted, &kept.claim);
        refused++;
        memcpy(kept.code, was, sizeof was);
        blank(at_[k], at_[k + 1]);
        spared += witness_function(w, wanted, &kept.claim);
        refused++;
        memcpy(kept.code, was, sizeof was);
      }
    }
    /* What a routine is told: the width and the two halves of its trap. */
    for (unsigned k = 0, call; k < n; k++) {
      if (is[k].op != D_MOV || is[k].a.at != AT_REG || is[k].b.at != AT_VALUE)
        continue;
      for (call = k; call < n && is[call].op == D_MOV; call++)
        ;
      if (is[call].op != D_CALL || !asks_for_storage(at_[call] + 1))
        continue;
      kept.code[at_[k + 1] - 4] ^= 1; /* the constant stands last */
      must_not(w, "another constant for an allocation");
      told++;
      memcpy(kept.code, was, sizeof was);
    }
    uint32_t links = kept.claim.nlinks;
    for (uint32_t k = 0; k < links; k++) {
      uint32_t target = kept.link[k].target;
      for (unsigned r = 0; r < ROUTINES; r++) {
        kept.link[k].target = LINK_ROUTINE(r);
        if (kept.link[k].target != target)
          must_not(w, "another routine");
      }
      for (unsigned f = 0; f < p->ir.nf; f++) {
        kept.link[k].target = f;
        if (f != target)
          must_not(w, "another function");
      }
      kept.link[k].target = target;
      if (target == LINK_TRAP)
        continue;
      /* The call goes, with its link. */
      static Link all[64];
      memcpy(all, kept.link, sizeof all);
      blank(all[k].at - 1, all[k].at + 4);
      memmove(kept.link + k, kept.link + k + 1, (links - k - 1) * sizeof *all);
      kept.claim.nlinks--;
      must_not(w, "without a call");
      memcpy(kept.link, all, sizeof all);
      memcpy(kept.code, was, sizeof was);
      kept.claim.nlinks++;
    }
    REQUIRE(witness_function(w, wanted, &kept.claim));
  }
  /* Each was left out twice, with its comparison and without. */
  if (spared > 2 * certain(text))
    fprintf(stderr, "%u checks may be missing\n", spared);
  REQUIRE(spared <= 2 * certain(text));
  refused -= spared;
  witness_close(w);
  release(p);
}
int main(void) {
  accepted_meaning();
  changed_meaning();
  for (number = 0; number < HOLDING; number++)
    changed_code(holding[number]);
  /* A range from a constant on, and discriminants with a gap of one. */
  changed_code("fn f(v:u64[],n:u64)->u64{let w=v[2..n] len(w)}"
               "fn main()->u64{let a=[1,2,3] f(a,3)}");
  changed_code("enum E:u8{A=1,B=3}fn f(a:u8)->u64{let e=cast(E,a) "
               "cast(u64,cast(u8,e))}fn main()->u64{f(3u8)}");
  made_again("fn f(a:u64)->u64{while a<1{let b=own(1)} a}"
             "fn main()->u64{f(1)}");
  made_again("fn g()->own u64[]{own(1)}fn f(a:u64)->u64{while a<1{"
             "let b=g()} a}fn main()->u64{f(1)}");
  made_again("fn f(a:u64)->u64{while a<1{let b=own(1) let c=move(b)} a}"
             "fn main()->u64{f(1)}");
  REQUIRE(told > 20);
  /* Checks, calls and links of several functions were tried. */
  REQUIRE(refused > 300);
  printf("programs refused by the witness alone: %zu, changes of code: %lu\n",
         sizeof edits / sizeof *edits, refused);
  return 0;
}
