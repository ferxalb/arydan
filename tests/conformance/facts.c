/* Checks and loads that native code leaves out. For each program: how many are
   left out, and what it does with many arguments beside the interpreter, traps
   with their code and place among them. Then code that leaves out too much. It
   is made from the code of a program like it, where the same check may be left
   out: no change of one byte makes it right, and the witness says why. At the
   end, what happens to a function whose claim is refused. Code runs only on
   Linux and macOS on x86-64. */
#include "../differential/run.h"
#include "backend/native/native.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *source = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, source);       \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#define CHECK "a check is left out that is not shown to pass"
#define ENTRY "a fact does not hold on a way into its block"
#define READ "a read is left out of what is not known"
#define TESTS "a check is missing or tests something else"
typedef struct {
  unsigned checks, reads; /* that are left out in all functions */
  /* That are there, and that the witness does not let a claim leave out. */
  unsigned must_check, must_read;
  const char *source; /* the last function is go, without main */
} Kept;
static const Kept kept[] = {
    /* A sum that stays below 2^64 because of a constant close to it, or not. */
    {1, 0, 0, 0, "fn go(k:u64)->u64{((9223372036854775808-4)&k)+1}"},
    {0, 0, 1, 0, "fn go(k:u64)->u64{if k<=18446744073709551614{return k+1} 3}"},
    {0, 0, 1, 0, "fn go(k:u64)->u64{if k<=18446744073709551614{return k+2} 3}"},
    /* A division again, after one that only a slot nobody reads was given. */
    {1, 0, 0, 0, "fn go(k:u64)->u64{let mut v=k/3 let w=k/3 w}"},
    {2, 0, 0, 0, "fn go(k:u64)->u64{let mut v=k%7 v=1 let mut w=k%7 w+v}"},
    {1, 0, 0, 0,
     "fn go(k:u64)->u64{region{let a=alloc(1) let mut v=k/3} let w=0&(k/3) w}"},
    {0, 2, 0, 0, "fn go(k:u64)->u64{let v=[k,k] let mut a=v[1] let b=v[1] b}"},
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let c=cast(u32,k&9) let mut a=cast(u64,c) let "
     "b=cast(u64,c) b}"},
    /* Nothing gets past the difference, whose operand is far too small. */
    {1, 0, 2, 0,
     "fn go(k:u64)->u64{let a=9223372036854775808 let b=(k&3)-a b*8+k}"},
    {0, 0, 2, 0,
     "fn go(k:u64)->u64{(((k&3)-8446744073709551614)+8446744073709551614)*3}"},
    /* A divisor above a large constant, and a shift that always traps. */
    {0, 0, 0, 0, "fn go(k:u64)->u64{k/(9223372036854775808+(k&1))}"},
    {1, 0, 3, 0,
     "fn go(k:u64)->u64{let a=(0<<3)+(9223372036854775808>>2) let b=k>>a "
     "a*4+b}"},
    /* A constant too large to be at a distance from 0, and a bound below it. */
    {1, 0, 0, 0, "fn go(k:u64)->u64{let a=9223372036854775808+4-(k&1) a}"},
    {0, 0, 2, 0,
     "fn go(k:u64)->u64{let a=9223372036854775808+4 if k>4{return a-k}a-k}"},
    /* What is decided of a function does not depend on the one before it. */
    {1, 12, 10, 0,
     "fn f(a:u64)->u64{let v=[a,a,a] "
     "v[0]+v[0]+v[0]+v[0]+v[0]+v[0]+v[0]+v[0]+v[0]+v[0]+v[0]} fn "
     "go(k:u64)->u64{let v=[0,cast(u64,cast(u32,k&9))] if k>9{return v[1]%k} "
     "1}"},
    /* One element by two names, read again by the second. */
    {2, 1, 2, 0,
     "fn go(k:u64)->u64{let a=[1,2,3] let b=a[0..k] b[0]&(a[0]-b[0])}"},
    /* What is repeated was never read, or its slot has another value by then.
     */
    {2, 2, 1, 0, "fn go(k:u64)->u64{let mut a=k%3 let b=[k%3,k] b[0]*9+b[1]}"},
    {2, 1, 1, 0, "fn go(k:u64)->u64{let mut a=k%3 a=9 let b=[k%3,k] b[0]*9+a}"},
    {1, 1, 2, 1,
     "fn go(k:u64)->u64{let c=[k,3] let mut a=c[1] a=9 c[k%2]+c[1]+a}"},
    /* A difference that is the same value, which says nothing new. */
    {1, 0, 2, 1, "fn go(k:u64)->u64{let a=[1,2,3] let t=k-0 a[k]+t}"},
    /* A sum that passes 2^64 though both parts have bounds. */
    {0, 0, 1, 0, "fn go(k:u64)->u64{k%100+18446744073709551600}"},
    /* Another index that may be the same. */
    {5, 0, 2, 2,
     "fn go(k:u64)->u64{let mut a=[1,2,3] let i=k%2 let v=a[i+1] a[k%3]=9 "
     "v*10+a[i+1]}"},
    /* A check again, for the same values, and one that a constant decides. */
    {1, 1, 2, 1, "fn go(k:u64)->u64{let a=[1,2,3] a[k]+a[k]}"},
    {1, 0, 1, 1, "fn go(k:u64)->u64{let a=[1,2,3] a[2]+a[k%3]}"},
    {0, 0, 1, 1, "fn go(k:u64)->u64{let a=[1,2,3] a[k&3]}"},
    /* The same place read again is one value. A write there gives a new one. */
    {2, 1, 3, 1,
     "fn go(k:u64)->u64{let mut a=[1,2,3] let v=a[k] a[k]=v+5 v+a[k]}"},
    {1, 0, 1, 0,
     "fn go(k:u64)->u64{let mut a=array(u8,9) a[k]=200u8 cast(u64,a[k])}"},
    {1, 0, 1, 0,
     "fn go(k:u64)->u64{let mut a=array(i8,9) a[k]=-3i8 "
     "cast(u64,cast(u8,a[k]&127i8))}"},
    /* A write that may reach it, and those that cannot. */
    {1, 0, 1, 1,
     "fn go(k:u64)->u64{let mut a=[1,2,3] let v=a[1] a[k%3]=9 v*10+a[1]}"},
    {0, 1, 1, 0,
     "fn go(k:u64)->u64{let mut a=[1,2,3] let v=a[1] a[2]=9 v*10+a[1]}"},
    {1, 1, 3, 2,
     "fn go(k:u64)->u64{let mut a=[1,2,3] let mut b=[4,5,6] let v=a[1] "
     "b[k%3]=9 v*10+a[1]+b[1]}"},
    {4, 1, 2, 1,
     "fn go(k:u64)->u64{let mut a=[1,2,3,4] if k>2{return 0} let v=a[k] "
     "a[k+1]=9 v*10+a[k]}"},
    /* Two views of one array, and two that a caller gave. */
    {2, 0, 2, 1,
     "fn put(d:mut u64[],v:u64){d[0]=v}fn go(k:u64)->u64{let mut a=[1,2,3] let "
     "v=a[1] put(a[1..],7) v*10+a[1]}"},
    {5, 0, 4, 2,
     "fn f(d:mut u64[],e:u64[],k:u64)->u64{let v=e[0] d[k]=9 v*10+e[0]}fn "
     "go(k:u64)->u64{let mut a=[1,2,3] let b=[4,5] f(a[..],b[..],k%3)}"},
    /* A call that writes, and one that is given nothing to write. */
    {2, 0, 2, 1,
     "fn put(d:mut u64[],k:u64){d[k]=9}fn go(k:u64)->u64{let mut a=[1,2,3] let "
     "v=a[1] put(a[..],k) v*10+a[1]}"},
    {2, 0, 3, 2,
     "fn get(d:u64[],k:u64)->u64{d[k]}fn go(k:u64)->u64{let mut a=[1,2,3] let "
     "v=a[1] let t=get(a[..],k) v*10+a[1]+t}"},
    /* Buffers that are replaced and moved, and a region that ends. */
    {2, 0, 1, 1,
     "fn go(k:u64)->u64{let mut a=own(1+k%4) a[0]=7 let v=a[0] a=own(2) "
     "v*10+a[0]}"},
    {1, 0, 0, 1,
     "fn go(k:u64)->u64{let mut a=own(1+k%4) a[0]=7 let b=move(a) b[0]}"},
    {0, 0, 2, 2,
     "fn go(k:u64)->u64{let mut t=0 region{let mut a=alloc(3) a[k%3]=5 t=a[0]} "
     "region{let b=alloc(3) t=t*10+b[0]} t}"},
    /* Loops: up, down, over two arrays, and with an end that is not theirs. */
    {3, 0, 1, 1,
     "fn sum(d:u64[])->u64{let mut t=0 let mut i=0 while "
     "i<len(d){t=wrapping_add(t,d[i]) i=i+1} t}fn go(k:u64)->u64{let "
     "a=[1,2,3,4] sum(a[k..])}"},
    {2, 0, 1, 1,
     "fn go(k:u64)->u64{let a=[1,2,3,4] let mut t=0 let mut i=4 while "
     "i>0{i=i-1 t=t*3^a[i]} t}"},
    {3, 0, 1, 1,
     "fn sum(d:u64[],n:u64)->u64{let mut t=0 let mut i=0 while "
     "i<n{t=wrapping_add(t,d[i]) i=i+1} t}fn go(k:u64)->u64{let a=[1,2,3,4] "
     "sum(a[..],k%7)}"},
    {5, 0, 3, 4,
     "fn go(k:u64)->u64{let mut a=[1,2,3,4] let mut i=0 let last=3 while "
     "i<last{a[i]=a[i]*3^a[i+1] i=i+1} a[0]+a[k]}"},
    /* A counter that goes on in steps, or that something else changes. */
    {2, 0, 2, 1,
     "fn go(k:u64)->u64{let a=[1,2,3,4] let mut t=0 let mut i=0 while "
     "i<4{t=t+a[i] i=i+2} t+k%2}"},
    {1, 0, 3, 1,
     "fn go(k:u64)->u64{let a=[1,2,3,4] let mut t=0 let mut i=0 while i<4{if "
     "i==2{i=i+k%5} t=t+a[i] i=i+1} t}"},
    {0, 0, 3, 0,
     "fn go(k:u64)->u64{let mut i=k let mut n=0 while i!=0&&n<9{i=i-1 n=n+1} "
     "i+n}"},
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let mut i=0u8 let n=cast(u8,k) while i<n{i=i+100u8} "
     "cast(u64,i)}"},
    /* Overflow that a comparison excludes, and one that it does not. */
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let x=cast(u8,k) if x<200u8{return cast(u64,x+56u8)} "
     "cast(u64,x-200u8)}"},
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let x=cast(u8,k) if x<=200u8{return cast(u64,x+56u8)} "
     "cast(u64,x-201u8)}"},
    {1, 0, 1, 0, "fn go(k:u64)->u64{let x=k%1000 x*x+x}"},
    {2, 0, 0, 0, "fn go(k:u64)->u64{if k<10{return 10-k} k-10}"},
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let x=cast(i8,cast(u8,k&127)) if x<100i8{return "
     "cast(u64,x+28i8)} 0}"},
    /* Storage without elements. */
    {0, 0, 4, 2,
     "fn go(k:u64)->u64{let a=array(0) let mut t=0 let mut i=0 while "
     "i<len(a){t=t+a[i] i=i+1} t+a[k]}"},
    {2, 0, 2, 1,
     "fn last(d:u64[])->u64{d[len(d)-1]}fn go(k:u64)->u64{let a=[1,2,3] "
     "last(a[..k])}"},
    {2, 0, 2, 1,
     "fn go(k:u64)->u64{let mut a=own(k%2) let mut i=0 while i<len(a){a[i]=i+8 "
     "i=i+1} a[0]}"},
    /* The first trap comes first. */
    {1, 0, 4, 2, "fn go(k:u64)->u64{let a=[1,2,3] a[k]/(k%2)+a[k+1]}"},
    {4, 0, 4, 2,
     "fn go(k:u64)->u64{let a=[1,2,3] let q=100/k let r=100%k "
     "q+r+a[k]+a[k-1]}"},
    {2, 1, 2, 0, "fn go(k:u64)->u64{let mut a=[1,2,3] a[k]=100/(2-k) a[k]}"},
    /* Divisions by the same number, in one block and on both ways. */
    {2, 0, 2, 0, "fn go(k:u64)->u64{let d=k%5 if k>100{return 7/d} 9/d+k%d}"},
    {3, 0, 1, 0,
     "fn go(k:u64)->u64{let q=1000/k if q>9{return q+1000%k} 1000%k}"},
    {0, 0, 0, 0,
     "fn go(k:u64)->u64{let x=cast(i8,cast(u8,k&127)) let y=-1i8 "
     "cast(u64,(x/y+x%y)&127i8)}"},
};
/* The numbers go is called with: small ones, and those at the edges. */
static uint64_t argument(unsigned n) {
  static const uint64_t edge[] = {
      15,  16,  17,  100, 127,  128,   129,        250,        253,
      254, 255, 256, 257, 1000, 65535, UINT32_MAX, UINT64_MAX, 1ull << 63};
  if (n < 13)
    return n;
  n -= 13;
  if (n < sizeof edge / sizeof *edge)
    return edge[n];
  n -= (unsigned)(sizeof edge / sizeof *edge);
  return n < 4 ? UINT64_MAX - 1 - n : UINT32_MAX + UINT64_C(1) + n;
}
enum { ARGUMENTS = 13 + 18 + 8 };
static char text[4096];
static Program *build(const char *go, uint64_t k) {
  int n =
      snprintf(text, sizeof text, "%s fn main()->u64{go(%" PRIu64 ")}", go, k);
  REQUIRE(n > 0 && (size_t)n < sizeof text);
  source = text;
  Error e = {0};
  Program *p = compile((const unsigned char *)text, (size_t)n, &e);
  if (!p)
    fprintf(stderr, "E%u at %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(p);
  return p;
}
static unsigned checks, reads, must_check, must_read;
static unsigned bits(unsigned x) { return x ? (x & 1) + bits(x >> 1) : 0; }
/* What each operation has that a claim may leave out. */
static unsigned may_omit(const Inst *i) {
  switch (i->op) {
  case INDEX:
    return OMIT_FIRST | OMIT_ACCESS;
  case SLICE:
  case BORROW:
    return OMIT_FIRST | OMIT_SECOND;
  case SET:
  case ADD:
  case SUB:
  case MUL:
  case DIV:
  case REM:
  case SHL:
  case SHR:
    return OMIT_FIRST;
  default:
    return 0;
  }
}
/* Counts them, and leaves out one more at a time. Whatever the code does then,
   the witness has to stop at what the claim does not explain. */
static void count(void *context, unsigned k, Claim *c) {
  const IR *p = &((const Program *)context)->ir;
  const Function *f = &p->f[k];
  unsigned n = f->end - f->first;
  static unsigned char omit[OPS];
  if (k == p->nf - 1)
    return;
  memset(omit, 0, n);
  if (c->omit)
    memcpy(omit, c->omit, n);
  Layout layout;
  layout_all(p, &layout);
  Witness *w = witness_open(p, &layout);
  REQUIRE(w);
  Claim more = *c;
  more.omit = omit;
  for (unsigned i = 0; i < n; i++) {
    checks += bits(omit[i] & (OMIT_FIRST | OMIT_SECOND));
    reads += (omit[i] & OMIT_ACCESS) != 0;
    for (unsigned bit = 1; bit < 8; bit *= 2) {
      if (!(may_omit(&p->ins[f->first + i]) & ~(unsigned)omit[i] & bit))
        continue;
      omit[i] |= (unsigned char)bit;
      if (!witness_function(w, k, &more)) {
        must_check += !strcmp(witness_reason(w), CHECK);
        must_read += !strcmp(witness_reason(w), READ);
      }
      omit[i] &= (unsigned char)~bit;
    }
  }
  witness_close(w);
}
static unsigned long calls, traps;
static unsigned wrong;
/* With `rough`, how much is left out is not looked at. */
static void keeps(const Kept *c, bool rough) {
  Program *p = build(c->source, 0);
  Observer o = {.context = p, .claimed = count};
  Object object;
  Error e;
  checks = reads = must_check = must_read = 0;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o));
  if ((!rough && (checks != c->checks || reads != c->reads)) ||
      must_check != c->must_check || must_read != c->must_read || o.repeated) {
    fprintf(stderr,
            "%u checks and %u reads left out, %u and %u not, %u again (%s):\n"
            "%s\n",
            checks, reads, must_check, must_read, o.repeated,
            o.reason ? o.reason : "", c->source);
    wrong++;
  }
#if RUNS_NATIVE
  static Loaded loaded;
  REQUIRE(run_load(&loaded, &object, NULL, 0));
  uint32_t entry = loaded.entry[p->ir.nf - 2];
#endif
  for (unsigned n = 0; n < ARGUMENTS; n++) {
    uint64_t arguments[8] = {argument(n)}, value;
    Program *q = build(c->source, arguments[0]);
    bool ok = evaluate(q, &value, &e);
    REQUIRE(ok || (e.code >= 400 && e.code < 500));
    calls++;
    traps += !ok;
#if RUNS_NATIVE
    Outcome r = run_call(&loaded, entry, arguments);
    REQUIRE(r.trapped == !ok && !r.broken && !r.kept);
    if (ok)
      REQUIRE(r.value == value && !r.held);
    else
      REQUIRE(r.code == e.code && r.start == e.at.start && r.end == e.at.end);
#endif
    release(q);
  }
  free_object(&object);
  release(p);
}

/* The orders of a block fill their table one by one, and then a constant comes
   that brings one of its own, so in one of these it takes the last place. What
   follows asks for whatever is known by then. */
static void crowds(unsigned before) {
  static char go[4096];
  size_t n = (size_t)snprintf(go, sizeof go,
                              "fn go(k:u64)->u64{let m=k&7 let a=array(9) "
                              "let mut t=0 ");
  for (unsigned k = 0; k < before; k++)
    n += (size_t)snprintf(go + n, sizeof go - n, "t=t^a[k] ");
  for (unsigned k = 0; k < 125; k++)
    n += (size_t)snprintf(go + n, sizeof go - n, "t=t^(k-(k&m)) ");
  n += (size_t)snprintf(go + n, sizeof go - n,
                        "t=t^(k-9223372036854775808) t^a[k]^a[m]^(k-(k&m))}");
  REQUIRE(n < sizeof go);
  keeps(&(Kept){0, 0, 2, 2, go}, true);
}
/* Two programs that differ in one number. In the first the check or the read
   may be left out. With the number `fine` it still may, and with `wrong` not.
 */
typedef struct {
  const char *reason; /* why the witness refuses */
  const char *source; /* @ is the number */
  const char *first, *fine, *wrong;
} Forged;
static const Forged forged[] = {
    /* What is left between a constant and 2^64. */
    {CHECK, "fn go(k:u64)->u64{((18446744073709551612-2)&k)+@}", "1", "5", "6"},
    /* An index below a constant, and an end that is not that of the array. */
    {CHECK, "fn go(k:u64)->u64{let a=[11,12,13,14] if k<@{return a[k]} 0}", "3",
     "4", "5"},
    {CHECK, "fn go(k:u64)->u64{let a=[11,12,13,14] if k<@{return a[k+1]} 0}",
     "2", "3", "4"},
    {CHECK,
     "fn go(k:u64)->u64{let a=[11,12,13,14] let mut t=k let mut i=0 while "
     "i<@{t=t^a[i] i=i+1} t}",
     "3", "4", "5"},
    {CHECK, "fn go(k:u64)->u64{let a=[11,12,13,14] a[k&@]}", "1", "3", "5"},
    /* An array that is shorter. */
    {CHECK, "fn go(k:u64)->u64{let a=array(@) if k<9{return a[k]} 0}", "11",
     "10", "8"},
    /* Numbers that may go below 0, and round. */
    {CHECK, "fn go(k:u64)->u64{if k>@{return k-5} 0}", "5", "6", "3"},
    {CHECK, "fn go(k:u64)->u64{if k>5{return k-@} 0}", "3", "6", "7"},
    {CHECK, "fn go(k:u64)->u64{if k<4{return 0} let m=k-4 m+@}", "3", "4", "5"},
    {CHECK, "fn go(k:u64)->u64{if k<@{return k*1152921504606846976} 0}", "15",
     "16", "17"},
    {ENTRY, "fn go(k:u64)->u64{if k!=0{return k-@} 0}", "1", "1", "2"},
    /* A divisor that may be 0. */
    {CHECK, "fn go(k:u64)->u64{if k>=@{return 100/k} 0}", "2", "1", "0"},
    /* Loops whose first value is wrong, */
    {ENTRY,
     "fn go(k:u64)->u64{let a=[11,12,13,14] let mut t=k let mut i=@ while "
     "i<9{t=t^a[i-5] i=i+1} t}",
     "6", "7", "4"},
    /* and whose next one is. */
    {ENTRY,
     "fn go(k:u64)->u64{let mut t=k let mut n=0 let mut i=8 while "
     "n<k{t=t^100/i i=i+2-@ n=n+1} t}",
     "1", "2", "3"},
    /* A write to the element itself. No index is k alone: an address without a
       distance has another encoding, which no change of one byte makes. */
    {ENTRY,
     "fn go(k:u64)->u64{let mut a=[11,12,13,14,15,16] if k<3{let m=k+1 let "
     "v=a[m] a[k+@]=9 if v>12{return v+a[m]}} 0}",
     "3", "2", "1"},
    /* The element is then 9, and the check of the sum is of another one. */
    {TESTS,
     "fn go(k:u64)->u64{let mut a=[11,12,13,14,15,16] if k<3{let m=k+1 let "
     "v=a[m] a[k+@]=9 return v+a[m]} 0}",
     "3", "2", "1"},
    /* A read of another element than the one that is left out. */
    {READ,
     "fn go(k:u64)->u64{let mut a=[11,12,13,14,15,16] if k<3{let m=k+2 let "
     "v=a[k+@] a[k+3]=9 return v+a[m]} 0}",
     "2", "2", "1"},
};
static const Forged *under;
static Program *other;
static unsigned accepted, reasoned;
static unsigned long forgeries;
/* Every change of one byte of go, beside the EryIR of another program. A fact
   that speaks of the number then speaks of another one too. */
static void forge(void *context, unsigned k, Claim *c) {
  const Program *p = context;
  if (k != p->ir.nf - 2)
    return;
  Layout layout;
  layout_all(&other->ir, &layout);
  Witness *w = witness_open(&other->ir, &layout);
  unsigned char *code = malloc(c->size);
  Fact *facts = malloc((c->nfacts + 1) * sizeof *facts);
  REQUIRE(w && code && facts);
  memcpy(code, c->code, c->size);
  if (c->nfacts)
    memcpy(facts, c->facts, c->nfacts * sizeof *facts);
  Claim changed = *c;
  changed.code = code;
  changed.facts = facts;
  accepted = reasoned = 0;
  for (uint32_t at = 0; at < c->size; at++)
    for (unsigned by = 0; by < 256; by++) {
      code[at] = (unsigned char)(c->code[at] + by);
      bool spoken = true; /* a fact is what is wrong */
      for (uint32_t n = 0; spoken && n < 1 + 4 * c->nfacts; n++) {
        Fact *f = n ? &facts[(n - 1) / 4] : NULL;
        int64_t was = f ? f->k : 0;
        if (f)
          f->k += (const int[]){-2, -1, 1, 2}[(n - 1) % 4];
        forgeries++;
        bool ok = witness_function(w, k, &changed);
        accepted += ok;
        reasoned += !ok && !strcmp(witness_reason(w), under->reason);
        spoken = n || (!ok && (!strcmp(witness_reason(w), ENTRY) ||
                               !strcmp(witness_reason(w), CHECK)));
        if (f)
          f->k = was;
      }
      code[at] = c->code[at];
    }
  free(facts);
  free(code);
  witness_close(w);
}
static Program *numbered(const Forged *f, const char *number) {
  static char go[1024];
  const char *hole = strchr(f->source, '@');
  int n = snprintf(go, sizeof go, "%.*s%s%s", (int)(hole - f->source),
                   f->source, number, hole + 1);
  REQUIRE(n > 0 && (size_t)n < sizeof go);
  return build(go, 0);
}
static void forges(const Forged *f) {
  under = f;
  for (unsigned way = 0; way < 2; way++) {
    other = numbered(f, way ? f->wrong : f->fine);
    Program *p = numbered(f, f->first);
    Observer o = {.context = p, .claimed = forge};
    Object object;
    Error e;
    REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
            !o.repeated);
    if (way ? accepted || !reasoned : !accepted) {
      fprintf(stderr,
              "with %s: %u changes accepted, %u refused for the reason: %s\n",
              way ? f->wrong : f->fine, accepted, reasoned, source);
      wrong++;
    }
    free_object(&object);
    release(p);
    release(other);
  }
}

/* A claim that is wrong the first time, or always. The function is made again
   once, with every check, and witnessed like any other. */
static unsigned refusals, claims, left, times;
static void spoil(void *context, unsigned k, Claim *c) {
  const IR *p = &((const Program *)context)->ir;
  unsigned n = p->f[k].end - p->f[k].first;
  static unsigned char omit[OPS];
  if (k)
    return;
  claims++;
  left = 0;
  for (unsigned i = 0; c->omit && i < n; i++)
    left += c->omit[i];
  if (refusals) {
    refusals--;
    memset(omit, 0, n); /* the code lacks a check, and the claim is silent */
    c->omit = omit;
    c->nglobal += times == 2; /* and one that no check explains */
  }
}
static void again(void) {
  Program *p = build("fn go(k:u64)->u64{let a=[1,2,3,4,5] a[k%4]}", 6);
  for (times = 0; times < 3; times++) {
    refusals = times;
    claims = 0;
    Observer o = {.context = p, .claimed = spoil};
    Object object;
    Error e;
    bool ok = emit_observed(p, find_target("x86_64-linux"), &object, &e, &o);
    REQUIRE(ok == (times < 2) && claims == (times ? 2 : 1));
    REQUIRE(o.repeated == (times != 0));
    if (!ok) {
      REQUIRE(e.code == 505 && !object.bytes);
      continue;
    }
    REQUIRE(!left == (times == 1)); /* the second time nothing is left out */
#if RUNS_NATIVE
    static Loaded loaded;
    REQUIRE(run_load(&loaded, &object, NULL, 0));
    Outcome r = run_call(&loaded, loaded.main, (const uint64_t[8]){0});
    REQUIRE(!r.trapped && r.value == 3);
#endif
    free_object(&object);
  }
  release(p);
}
int main(void) {
  for (unsigned k = 0; k < sizeof kept / sizeof *kept; k++)
    keeps(&kept[k], false);
  for (unsigned k = 0; k < 24; k++)
    crowds(k);
  for (unsigned k = 0; k < sizeof forged / sizeof *forged; k++)
    forges(&forged[k]);
  again();
  REQUIRE(!wrong);
  printf("calls: %lu, of which trap: %lu, forgeries: %lu\n", calls, traps,
         forgeries);
  return 0;
}
