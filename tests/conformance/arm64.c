/* Native code for ARM64 on every host: whole programs as object files for
   macOS, followed by the processor of arm64_machine.c and compared with the
   interpreter, with each mapping refused in turn. Then every bit of every
   function is changed. The witness has to refuse that, or the program still has
   to do the same. That such files run on that system is shown there, by the
   suites that run programs. */
#include "arm64_machine.h"
#include "backend/native/native.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *now = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* Each returns a number that depends on all that it did, or traps. */
static const char *const programs[] = {
    /* every operation on 64 bits, with operands that are not constants */
    "fn f(a:u64,b:u64)->u64{let s=wrapping_add(a,b) let d=wrapping_sub(a,b) "
    "let p=wrapping_mul(a,b) let q=a/(b|1) let r=a%(b|1) let x=(s^d)&~p "
    "let y=(p<<(b&63))|(q>>(a&63)) wrapping_add(wrapping_mul(x,3),"
    "wrapping_add(y,wrapping_add(q,r)))}"
    "fn main()->u64{let mut t=0 let mut i=0 while i<40{"
    "t=wrapping_add(t,f(wrapping_mul(i,11400714819323198485),i*i+7)) i=i+1} t}",
    /* the same with a sign, and in types that are narrower */
    "fn f(a:i64,b:i64)->i64{let q=a/(b|1) let r=a%(b|1) let s=a>>cast(u64,b&7) "
    "if a<b{return wrapping_sub(q,r)} wrapping_add(s,q)}"
    "fn g(a:i8,b:u16,c:i32)->u64{let x=cast(i32,a)*3-c let y=cast(u32,b)/7 "
    "if x<0{return cast(u64,y)} cast(u64,x)}"
    "fn main()->u64{let mut t=0u64 let mut i=0i64 while i<30{"
    "let v=f(wrapping_mul(i-15,1234567891),i*3-40) "
    "if v>0{t=wrapping_add(t,cast(u64,v))} "
    "t=wrapping_add(t,g(cast(i8,i-15),cast(u16,i*2000),cast(i32,i*9-99))) "
    "i=i+1} t}",
    /* what each comparison says, as a value and as a branch */
    "fn f(a:u64,b:u64)->u64{let mut t=0 if a<b{t=t+1} if a<=b{t=t+2} "
    "if a==b{t=t+4} let c=a>b let d=a>=b let e=a!=b if c{t=t+8} "
    "if d && !e{t=t+16} if (a&b)==0{t=t+32} t}"
    "fn g(a:i32,b:i32)->u64{let mut t=0 if a<b{t=t+1} if a<=b{t=t+2} "
    "let c=a>b let d=a>=b if c{t=t+8} if d{t=t+16} t}"
    "fn main()->u64{let mut t=0 let mut i=0 while i<9{"
    "t=t*3+f(i,4)+g(cast(i32,i),4)+g(-cast(i32,i),-4) i=i+1} t}",
    /* remainders and products of which the parts are constants */
    "fn f(a:u64)->u64{a%1+a%2+a%3+a%7+a%10+a%64+a%1000003+a/3+a/7+a/4096}"
    "fn main()->u64{f(18446744073709551615/9)+f(0)+f(4096)+(8%1)/4"
    "+wrapping_add(wrapping_add(f(9),524288),11)+(f(3)*4097+(1<<20))}",
    /* more words than registers have room for, in both directions */
    "struct P{a:u64,b:u32,c:i8} struct Q{p:P,q:P,r:u64}"
    "fn h(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,g:u64,q:Q)->Q{"
    "Q{p:q.q,q:P{a:a+b*c,b:cast(u32,d+e),c:q.p.c},r:f+g*2+q.r}}"
    "fn main()->u64{let q=Q{p:P{a:1,b:2,c:-3},q:P{a:4,b:5,c:6},r:7}"
    "let x=h(1,2,3,4,5,6,7,q) let y=h(9,8,7,6,5,4,3,x)"
    "y.p.a*1000+y.q.a*100+cast(u64,y.p.b)+y.r}",
    /* values that live across calls, and a loop of them */
    "fn f(n:u64,k:u64)->u64{let mut t=n let mut i=0 while i<k{t=t+i*n i=i+1} t}"
    "fn a(m:u64,n:u64)->u64{let x=f(m,n) let y=f(n,m) let z=f(x%9,y%7) "
    "x*y+z*m-n+f(z,3)} fn main()->u64{let mut t=1 let mut i=1 while i<7{"
    "t=t%1000003+a(i,t%11+7)*f(i,3)+i i=i+1} t}",
    /* arrays of the frame, one of more than a page, and their loops */
    "fn f(b:u32[])->u64{let mut t=0 let mut i=0 while i<len(b){"
    "t=t+cast(u64,b[i]) i=i+1} t}"
    "fn main()->u64{let mut a=array(u32,3000) let mut c=array(u8,5) "
    "let mut i=0 while i<3000{a[i]=cast(u32,i*i) i=i+1} c[4]=9 "
    "f(a)+f(a[7..19])+cast(u64,c[4]+c[0])}",
    /* owners, regions and slices */
    "fn sum(b:u64[])->u64{let mut t=0 let mut i=0 while i<len(b){t=t+b[i] "
    "i=i+1} t} fn main()->u64{let mut a=own(100) let mut i=0 while i<100{"
    "a[i]=i*i i=i+1} let mut t=sum(a) region{let mut b=alloc(u16,700) "
    "b[699]=7 t=t+cast(u64,b[699])+len(b)} region{let mut c=alloc(8) c[3]=t "
    "let d=own(9) t=sum(c[2..5])+len(d)} t}",
    /* a value that comes from two sides, turned around in a loop */
    "fn main()->u64{let mut a=1 let mut b=2 let mut c=3 let mut i=0 "
    "while i<101{let d=a a=b b=c c=d if i%3==0{let e=a a=c c=e} i=i+1} "
    "a*100+b*10+c}",
    /* more values at once than there are registers, one at the end of the
       frame, and all of them large */
    "fn f(s:u64)->u64{let v0=wrapping_mul(s,11400714819323198485) let v"
    "1=wrapping_mul(v0,v0^7919) let v2=wrapping_mul(v1,v1^15838) let v3"
    "=wrapping_mul(v2,v2^23757) let v4=wrapping_mul(v3,v3^31676) let v5"
    "=wrapping_mul(v4,v4^39595) let v6=wrapping_mul(v5,v5^47514) let v7"
    "=wrapping_mul(v6,v6^55433) let v8=wrapping_mul(v7,v7^63352) let v9"
    "=wrapping_mul(v8,v8^71271) let v10=wrapping_mul(v9,v9^79190) let v"
    "11=wrapping_mul(v10,v10^87109) let v12=wrapping_mul(v11,v11^95028)"
    " let v13=wrapping_mul(v12,v12^102947) let v14=wrapping_mul(v13,v13"
    "^110866) let v15=wrapping_mul(v14,v14^118785) let v16=wrapping_mul"
    "(v15,v15^126704) let v17=wrapping_mul(v16,v16^134623) let v18=wrap"
    "ping_mul(v17,v17^142542) let v19=wrapping_mul(v18,v18^150461) let "
    "v20=wrapping_mul(v19,v19^158380) let v21=wrapping_mul(v20,v20^1662"
    "99) let v22=wrapping_mul(v21,v21^174218) let v23=wrapping_mul(v22,"
    "v22^182137) let v24=wrapping_mul(v23,v23^190056) let v25=wrapping_"
    "mul(v24,v24^197975) let v26=wrapping_mul(v25,v25^205894) let mut t"
    "=0 let mut i=0 while i<3{t=(t^v0)>>1 t=(t^v1)>>1 t=(t^v2)>>1 t=(t^"
    "v3)>>1 t=(t^v4)>>1 t=(t^v5)>>1 t=(t^v6)>>1 t=(t^v7)>>1 t=(t^v8)>>1"
    " t=(t^v9)>>1 t=(t^v10)>>1 t=(t^v11)>>1 t=(t^v12)>>1 t=(t^v13)>>1 t"
    "=(t^v14)>>1 t=(t^v15)>>1 t=(t^v16)>>1 t=(t^v17)>>1 t=(t^v18)>>1 t="
    "(t^v19)>>1 t=(t^v20)>>1 t=(t^v21)>>1 t=(t^v22)>>1 t=(t^v23)>>1 t=("
    "t^v24)>>1 t=(t^v25)>>1 t=(t^v26)>>1 i=i+1} t} fn main()->u64{f(7)}",
    /* traps */
    "fn f(a:u64)->u64{a+1} fn main()->u64{f(18446744073709551615)}",
    "fn f(a:u64)->u64{a*3} fn main()->u64{f(9223372036854775807)}",
    "fn f(a:i64)->i64{a*-3} fn main()->u64{cast(u64,f(4611686018427387904))}",
    "fn f(a:i64,b:i64)->i64{a/b} fn main()->u64{"
    "cast(u64,f(-9223372036854775807-1,-1))}",
    "fn f(a:u64,b:u64)->u64{a%b} fn main()->u64{f(9,f(9,3))}",
    "fn f(a:u8)->u8{a+200} fn main()->u64{cast(u64,f(56))}",
    "fn f(a:u64)->u64{1<<a} fn main()->u64{f(64)}",
    "fn f(b:u64[],i:u64)->u64{b[i]} fn main()->u64{let a=own(4) f(a,4)}",
    "fn f(b:u64[],i:u64)->u64{len(b[i..3])} fn main()->u64{let a=own(4) "
    "f(a,4)}",
    /* a struct of more parts than x86-64 has registers */
    "struct S{a:u32,b:u32,c:u32,d:u32,e:u32,f:u32,g:u32,h:u32,i:u32,j:u32,"
    "k:u32,l:u32,m:u32,n:u32,o:u32,p:u32,q:u32,r:u32,s:u32,t:u32,u:u32,v:u32}"
    "fn g(x:u32)->S{S{a:x,b:1,c:2,d:3,e:4,f:5,g:6,h:7,i:8,j:9,k:10,l:11,"
    "m:12,n:13,o:14,p:15,q:16,r:17,s:18,t:19,u:20,v:21}}"
    "fn main()->u64{let s=g(3) let t=g(4) cast(u64,s.a+s.b*2+s.k+s.q*3+s.v*5+"
    "t.a*7+t.u)}",
    "fn main()->u64{let a=own(1048576) let b=own(1) len(a)+len(b)}"};
enum { PROGRAMS = sizeof programs / sizeof *programs };
/* With streams, as a result and as an application. */
#define ECHO                                                                   \
  "import std::io fn main(){let mut b=array(u8,7) let mut n=io::read(b) "      \
  "while n.count>0{let w=io::write(b[..n.count]) let e=io::write_err("         \
  "b[..1]) n=io::read(b)} let c=io::write(b\"0123456789abcdefghijklmnopqrstu"  \
  "vwxyz, and more than one word of it\") 3}"
static Program *made(const char *text) {
  Error e;
  const Source s = {"root", (const unsigned char *)text, strlen(text)};
  static Source all[1 + STANDARD_MODULES];
  now = text;
  all[0] = s;
  for (unsigned k = 0; k < STANDARD_MODULES; k++)
    all[1 + k] = *standard_source(k);
  Program *p = compile_modules(all, 1, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
static ArmRun run;
static unsigned long changed, refused, same;
/* The changes of one function that the witness did not see. */
enum { SPARED = 4096 };
static struct {
  const Program *p;
  Witness *w;
  struct {
    unsigned function;
    uint32_t at, word;
  } spared[SPARED];
  unsigned count;
} attack;
static uint32_t get(const unsigned char *at) {
  return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
         (uint32_t)at[3] << 24;
}
static void set(unsigned char *at, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    at[k] = (unsigned char)(v >> (8 * k));
}
static void attempt(Claim *c, unsigned char *code, unsigned function,
                    uint32_t at) {
  changed++;
  if (!witness_function(attack.w, function, c)) {
    refused++;
    return;
  }
  /* What stands behind the last call of a function is never reached, so only
     the witness can say something about it. */
  REQUIRE(at + 4 < c->size);
  REQUIRE(attack.count < SPARED);
  attack.spared[attack.count].function = function;
  attack.spared[attack.count].at = at;
  attack.spared[attack.count++].word = get(code + at);
}
static void claimed(void *context, unsigned function, Claim *made_of) {
  Claim c = *made_of;
  unsigned char *code = malloc(c.size);
  (void)context;
  REQUIRE(code && c.size % 4 == 0);
  memcpy(code, c.code, c.size);
  c.code = code;
  REQUIRE(witness_function(attack.w, function, &c));
  for (uint32_t at = 0; at < c.size; at += 4) {
    const uint32_t was = get(code + at);
    for (unsigned bit = 0; bit < 32; bit++) {
      set(code + at, was ^ UINT32_C(1) << bit);
      attempt(&c, code, function, at);
    }
    /* And every other instruction of the function in its place. */
    for (uint32_t from = 0; from < c.size; from += 4)
      if (get(c.code + from) != was && from != at) {
        set(code + at, get(made_of->code + from));
        attempt(&c, code, function, at);
      }
    set(code + at, was);
  }
  free(code);
}
/* Changes of several instructions at once, each of which breaks one rule for
   the frame or for what a register still holds. Behind the first `find` at or
   after `skip` words `drop` are taken away, and `put` stands there instead. */
typedef struct {
  uint32_t find;
  unsigned from, drop;
  uint32_t put;
} Edit;
#define TOUCH 0xf90003ffu /* str xzr, [sp] */
#define ONE_ARRAY(n)                                                           \
  "fn f(a:u64)->u64{let mut b=array(u64," #n ") b[a]=1 b[2]+a}"                \
  "fn main()->u64{f(3)}"
static const struct {
  const char *source;
  Edit edit[2];
  bool same; /* and one of them only does something that is not needed */
} edits[] = {
    /* A value of the caller waits in a register that a product takes. */
    {"fn f(a:i64,b:i64)->i64{wrapping_add(a*b,a)} "
     "fn main()->u64{cast(u64,f(3,4))}",
     {{0x9b407c31, 0, 0, 0xaa0003f1}}, /* mov x17, x0; smulh x17, x1, x0 */
     true},
    {"fn f(a:i64,b:i64)->i64{wrapping_add(a*b,a)} "
     "fn main()->u64{cast(u64,f(3,4))}",
     {{0x9b407c31, 0, 0, 0xaa0003f1},
      {0x8b000021, 0, 1, 0x8b110021}}, /* add x1, x1, x17 for x0 */
     false},
    /* The same in one that a copy of an array takes. */
    {"fn f(a:u64)->u64{let mut b=array(u64,20) b[3]=a let c=copy(b) "
     "c[3]+b[3]+a} fn main()->u64{f(3)}",
     {{0x910003e0, 0, 0, 0xaa1303f0},  /* mov x16, x19; mov x0, sp */
      {0xab130021, 0, 1, 0xab100021}}, /* adds x1, x1, x16 for x19 */
     false},
    /* The address of an array is not there any more once it is filled. */
    {"fn g(b:u64[])->u64{b[7]+1} fn f(a:u64)->u64{let b=array(u64,20) g(b)+a} "
     "fn main()->u64{f(3)}",
     {{0xd2800281, 1, 1, 0}}, /* mov x1, #20; add x0, sp, #8 */
     false},
    /* The flags are those of another comparison with 0. */
    {"fn f(a:u64,b:u64)->u64{a*b} fn main()->u64{f(3,4)}",
     {{0xf100005f, 1, 0, 0xf1000009}}, /* cmp x2, #0; subs x9, x0, #0 */
     false},
    /* A page of the stack is passed over, by the frame or by who is called. */
    {ONE_ARRAY(1500), {{TOUCH, 0, 1, 0}}, false},
    {ONE_ARRAY(510), {{TOUCH, 0, 1, 0}}, false},
    /* A function that calls another does not keep where it came from. */
    {"fn g(a:u64)->u64{let mut b=a b+2} fn f(a:u64)->u64{g(a)*3} "
     "fn main()->u64{f(3)}",
     {{0xd10043ff, 0, 2, 0}, {0xf94007fe, 0, 2, 0}},
     false},
    /* What a function in C gives is in x0 and has to be moved. */
    {"import std::netx fn f(h:u64)->u64{let mut b=array(u8,8) "
     "let r=netx::recv(h,b[..]) r.count} fn main()->u64{f(3)}",
     {{0xaa0003e8, 0, 1, 0}}, /* mov x8, x0 */
     false}};
static struct {
  const Edit *edit;
  unsigned function;
  bool same, seen;
} hand;
/* The branches of a function that pass a place where bytes go and come. */
static void moved(unsigned char *code, uint32_t size, uint32_t at,
                  uint32_t gone, uint32_t more) {
  for (uint32_t k = 0; k < size; k += 4) {
    const uint32_t w = get(code + k);
    const bool far = w >> 26 == 5;
    if (!far && w >> 24 != 0x54)
      continue;
    const unsigned low = far ? 0 : 5, n = far ? 26 : 19;
    const uint32_t field = ((1u << n) - 1) << low;
    const uint32_t by = (w & field) >> low;
    const uint32_t to = k + 4 * (by - (by >> (n - 1) << n));
    if ((k < at) == (to <= at))
      continue;
    const uint32_t now_by =
        k < at ? by + (more - gone) / 4 : by - (more - gone) / 4;
    set(code + k, (w & ~field) | (now_by << low & field));
  }
}
static void edited(void *context, unsigned function, Claim *made_of) {
  enum { MOST = 4096 };
  static uint32_t block[BLOCKS + 1];
  static unsigned char code[MOST];
  static Link links[64];
  Claim c = *made_of;
  (void)context;
  if (function != hand.function)
    return;
  REQUIRE(c.size + 16 <= MOST && c.nlinks <= 64);
  memcpy(code, c.code, c.size);
  memcpy(block, c.block, (c.blocks + 1) * sizeof *block);
  if (c.nlinks)
    memcpy(links, c.links, c.nlinks * sizeof *links);
  c.code = code;
  c.block = block;
  c.links = links;
  for (const Edit *e = hand.edit; e < hand.edit + 2 && e->find; e++) {
    uint32_t at = 0;
    while (at < c.size && get(code + at) != e->find)
      at += 4;
    REQUIRE(at < c.size);
    at += 4 * e->from;
    const uint32_t gone = 4 * e->drop, more = e->put ? 4 : 0;
    REQUIRE(at + gone < c.size);
    moved(code, c.size, at, gone, more);
    memmove(code + at + more, code + at + gone, c.size - at - gone);
    if (more)
      set(code + at, e->put);
    c.size += more - gone;
    for (uint32_t k = 0; k <= c.blocks; k++)
      if (block[k] > at || (block[k] == at && !more))
        block[k] += more - gone;
    for (uint32_t k = 0; k < c.nlinks; k++)
      if (links[k].at >= at)
        links[k].at += more - gone;
  }
  const bool ok = witness_function(attack.w, function, &c);
  if (ok != hand.same)
    fprintf(stderr, "edit %td: %s\n", hand.edit - edits[0].edit,
            ok ? "accepted" : witness_reason(attack.w));
  REQUIRE(ok == hand.same);
  hand.seen = true;
}
/* The last block goes before the first one, with every branch still to the
   block that it went to. The code then begins with a block that is not the
   first. */
static void turned(void *context, unsigned function, Claim *made_of) {
  static unsigned char code[256];
  Claim c = *made_of;
  uint32_t block[4], turn[3] = {2, 0, 1};
  (void)context;
  if (function)
    return;
  REQUIRE(c.blocks == 3 && c.turn[1] == 1 && c.size <= sizeof code);
  REQUIRE(c.block[3] == c.size); /* it has no trap */
  const uint32_t *b = c.block, last = b[3] - b[2], others = b[2] - b[0];
  memcpy(code, c.code, c.size);
  memcpy(code + b[0], c.code + b[2], last);
  memcpy(code + b[0] + last, c.code + b[0], others);
  bool branched = false;
  for (uint32_t at = b[0]; at < b[2]; at += 4) {
    const uint32_t w = get(c.code + at);
    if (w >> 24 != 0x54)
      continue;
    REQUIRE(at + 4 * (w >> 5 & 0x7ffff) == b[2]); /* forward, to the last */
    set(code + at + last,
        (w & ~(0x7ffffu << 5)) | (((b[0] - at - last) / 4 & 0x7ffff) << 5));
    branched = true;
  }
  REQUIRE(branched);
  block[0] = b[0];
  block[1] = b[0] + last;
  block[2] = block[1] + b[1] - b[0];
  block[3] = b[3];
  c.code = code;
  c.block = block;
  c.turn = turn;
  const bool ok = witness_function(attack.w, function, &c);
  REQUIRE(!ok && !strcmp(witness_reason(attack.w),
                         "a claim puts the blocks in no order"));
  hand.seen = true;
}
/* What the maker claims about the functions of a program goes to `to`. */
static void claims_of(const char *source, void (*to)(void *, unsigned, Claim *),
                      const Edit *edit, bool stays) {
  Program *p = made(source);
  Error e;
  Object o;
  Layout layout;
  Observer seen = {.claimed = to};
  hand.edit = edit;
  /* The one before main, or that of the library that calls the runtime. */
  hand.function = p->ir.nf - 2;
  for (unsigned k = 0; k < p->ir.nf; k++)
    for (unsigned j = p->ir.f[k].first; j < p->ir.f[k].end; j++)
      if (p->ir.ins[j].op == NETX_RECV)
        hand.function = k;
  hand.same = stays;
  hand.seen = false;
  layout_all(&p->ir, &layout);
  attack.w = witness_open(&p->ir, &layout);
  REQUIRE(attack.w);
  witness_arm64(attack.w);
  REQUIRE(emit_observed(p, find_target("aarch64-macos"), &o, &e, &seen) &&
          hand.seen);
  witness_close(attack.w);
  free_object(&o);
  release(p);
}
/* Where a function starts in the text of an object, by its name there. */
static unsigned char *function_of(const Object *o, unsigned function) {
  char name[32];
  const unsigned char *symbols = o->bytes + 32 + 152 + 24;
  snprintf(name, sizeof name, "_ery_f%u", function);
  for (uint32_t k = 0; k < get(symbols + 12); k++) {
    const unsigned char *s = o->bytes + get(symbols + 8) + 16 * (size_t)k;
    if (!strcmp((const char *)o->bytes + get(symbols + 16) + get(s), name))
      return o->bytes + get(o->bytes + 32 + 72 + 48) + get(s + 8);
  }
  fprintf(stderr, "a function has no name in its object\n");
  exit(1);
}
static void says(const char *want) {
  if (strcmp(run.output[0], want) || run.written[1])
    fprintf(stderr, "%s%s instead of %s", run.output[0], run.output[1], want);
  REQUIRE(!strcmp(run.output[0], want) && !run.written[1]);
}
static void program(const char *text) {
  char want[64], fault[64];
  Program *p = made(text);
  uint64_t value;
  Error e;
  Object o;
  Layout layout;
  Observer seen = {.claimed = claimed};
  if (evaluate(p, &value, &e))
    snprintf(want, sizeof want, "%" PRIu64 "\n", value);
  else
    snprintf(want, sizeof want, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  layout_all(&p->ir, &layout);
  attack.p = p;
  attack.count = 0;
  attack.w = witness_open(&p->ir, &layout);
  REQUIRE(attack.w);
  witness_arm64(attack.w);
  REQUIRE(emit_observed(p, find_target("aarch64-macos"), &o, &e, &seen));
  REQUIRE(!seen.repeated);
  run = (ArmRun){0};
  if (!arm64_run(&o, &run))
    fprintf(stderr, "%s\n", run.wrong);
  REQUIRE(!run.wrong && run.status == (want[0] == 'E'));
  says(want);
  /* Without a trap everything is given back. */
  const unsigned maps = run.maps;
  const uint64_t steps = run.steps;
  REQUIRE(want[0] == 'E' || run.unmaps == maps);
  for (unsigned k = 1; k <= maps; k++) {
    run = (ArmRun){.fail_map = k};
    REQUIRE(arm64_run(&o, &run) && run.status == 1);
    snprintf(fault, sizeof fault, "E406 ");
    REQUIRE(!strncmp(run.output[0], fault, strlen(fault)));
  }
  for (unsigned k = 0; k < attack.count; k++) {
    unsigned char *at =
        function_of(&o, attack.spared[k].function) + attack.spared[k].at;
    const uint32_t was = get(at);
    set(at, attack.spared[k].word);
    run = (ArmRun){.most = 4 * steps + 1000};
    if (!arm64_run(&o, &run) || strcmp(run.output[0], want)) {
      fprintf(stderr, "function %u at %u: %08x for %08x: %s%s\n",
              attack.spared[k].function, attack.spared[k].at,
              attack.spared[k].word, was, run.output[0],
              run.wrong ? run.wrong : "");
      exit(1); /* an accepted change changes what the program does */
    }
    same++;
    set(at, was);
  }
  witness_close(attack.w);
  free_object(&o);
  release(p);
}
static void streams(void) {
  static const char input[] = "sixteen bytes, 1";
  Program *p = made(ECHO);
  for (unsigned mode = 0; mode < 2; mode++) {
    Error e;
    Object o;
    Observer seen = {0};
    REQUIRE(emit_observed_mode(p, find_target("aarch64-macos"),
                               mode ? MODE_APPLICATION : MODE_RESULT, &o, &e,
                               &seen) &&
            !seen.repeated);
    run = (ArmRun){.input = input, .input_bytes = sizeof input - 1};
    REQUIRE(arm64_run(&o, &run));
    const char *want =
        "sixteen bytes, 10123456789abcdefghijklmnopqrstuvwxyz, and more than "
        "one word of it";
    REQUIRE(run.written[0] >= strlen(want) &&
            !memcmp(run.output[0], want, strlen(want)));
    if (mode)
      REQUIRE(run.status == 3 && run.written[0] == strlen(want) &&
              !strcmp(run.output[1], "s  "));
    else
      REQUIRE(!run.status && !strcmp(run.output[0] + strlen(want), "3\n"));
    free_object(&o);
  }
  release(p);
}
/* What an application asks of the system: its arguments, files and the clock.
   Each program ends with 7 if all is as it has to be. */
static void hosted(void) {
  static const char *const words[] = {"one", "", "three"};
  static const struct {
    const char *source, *made;
  } with[] = {
      {"import std::args fn main(){let mut b=array(u8,4) let a=args::get(0,b) "
       "let c=args::get(2,b) let d=args::get(1,b) let e=args::get(9,b) "
       "if args::count()==3 && a.count==3 && c.status==args::Status::Small && "
       "d.count==0 && d.status==args::Status::Ok && "
       "e.status==args::Status::Missing{return 7} 1}",
       NULL},
      {"import std::net fn main(){if net::now()==3000000007{return 7} 1}",
       NULL},
      {"import std::fs fn main(){let mut b=own(u8,32) "
       "let r=fs::read_file(b\"in\",b) if r.count!=11||b[10]!='d'{return 1} "
       "let s=fs::read_file(b\"in\",b[..5]) "
       "if s.status!=fs::Status::Small||s.count!=5{return 2} "
       "let m=fs::read_file(b\"no\",b) if m.status!=fs::Status::Missing"
       "{return 3} let v=fs::read_file(b\"a/b\",b) "
       "if v.status!=fs::Status::Invalid{return 4} "
       "let w=fs::create_file(b\"out\",b[..11]) "
       "if w.count!=11||w.status!=fs::Status::Ok{return 5} 7}",
       "out"}};
  for (unsigned k = 0; k < sizeof with / sizeof *with; k++) {
    Program *p = made(with[k].source);
    Error e;
    Object o;
    Observer seen = {0};
    REQUIRE(emit_observed_mode(p, find_target("aarch64-macos"),
                               MODE_APPLICATION, &o, &e, &seen) &&
            !seen.repeated);
    run = (ArmRun){
        .arguments = words, .count = 3, .file = "in", .content = "hello world"};
    if (!arm64_run(&o, &run))
      fprintf(stderr, "%s\n", run.wrong);
    REQUIRE(!run.wrong && run.maps == run.unmaps);
    if (run.status != 7)
      fprintf(stderr, "status %d\n", run.status);
    REQUIRE(run.status == 7 && !run.written[0] && !run.written[1]);
    if (with[k].made)
      REQUIRE(!strcmp(run.made[0], "out") &&
              !strcmp(run.made[1], "hello world"));
    free_object(&o);
    release(p);
  }
  /* Linux on this processor has none of it, and says so. */
  Program *p = made(with[0].source);
  Error e;
  Object o;
  REQUIRE(!emit_native(p, find_target("aarch64-linux"), &o, &e) &&
          e.code == 503 && !o.bytes);
  release(p);
}
/* Mappings of 16 KiB to 256 KiB, 16 bytes of them for the buffer to begin with,
   come again without the system, with every byte
   0, and larger ones and what is above the limit of each class go back. */
static void reused(void) {
  static const struct {
    unsigned bytes, rounds, maps;
  } with[] = {{16368, 40, 2}, {20000, 40, 2}, {262128, 40, 2}, {262129, 5, 6},
              {1, 40, 1},     {65537, 40, 2}, {16369, 40, 2}};
  for (unsigned k = 0; k < sizeof with / sizeof *with; k++) {
    char source[256], want[32];
    snprintf(source, sizeof source,
             "fn main()->u64{let mut t=0 let mut i=0 while i<%u{let mut "
             "a=own(u8,%u) t=t+cast(u64,a[0])+cast(u64,a[%u]) a[0]=9 a[%u]=7 "
             "i=i+1} t+1}",
             with[k].rounds, with[k].bytes, with[k].bytes - 1,
             with[k].bytes - 1);
    Program *p = made(source);
    Error e;
    Object o;
    REQUIRE(emit_native(p, find_target("aarch64-macos"), &o, &e));
    run = (ArmRun){0};
    if (!arm64_run(&o, &run))
      fprintf(stderr, "%s\n", run.wrong);
    snprintf(want, sizeof want, "1\n");
    says(want);
    if (run.maps != with[k].maps)
      fprintf(stderr, "%u bytes: %u mappings\n", with[k].bytes, run.maps);
    REQUIRE(run.maps == with[k].maps && run.unmaps == run.maps);
    for (unsigned fail = 1; fail <= with[k].maps; fail++) {
      run = (ArmRun){.fail_map = fail};
      REQUIRE(arm64_run(&o, &run) && !strncmp(run.output[0], "E406 ", 5));
    }
    free_object(&o);
    release(p);
  }
}
/* A library, called as C on this system does it: narrow integers with noise
   above them, arguments that lie on the stack by their own size, slices, a
   result behind an address, and traps. The memory lent has noise around what
   each call may reach, and nothing beyond may be touched. */
static void called(void) {
  static const char text[] =
      "pub fn wide(a:u8[],b:i16[],c:u8[],d:i8,e:bool,f:u16,g:i32,h:u64)->i64{"
      "let mut t=cast(i64,len(a)+len(b)*2+len(c)*3) if e{t=t+1000} "
      "t+cast(i64,a[0])+cast(i64,b[1])+cast(i64,d)*13+cast(i64,f)*17+"
      "cast(i64,g)*19+cast(i64,h)*23}"
      "pub fn find(a:u8[],b:u8,from:u64)->u64{let mut i=from while i<len(a){"
      "if a[i]==b{return i} i=i+1} len(a)}"
      "pub fn fill(a:mut u8[],v:u8)->bool{let mut i=0 while i<len(a){a[i]=v "
      "i=i+1} true}"
      "pub fn owns(n:u64)->u32{let mut a=own(u8,n) a[n-1]=5 "
      "cast(u32,a[n-1])+cast(u32,len(a))}"
      "fn main()->u64{1}";
  now = text;
  Error e;
  Object o;
  const Source s = {"root", (const unsigned char *)text, strlen(text)};
  Program *p = made(text);
  if (!emit_library(p, find_target("aarch64-macos"), &s, &o, &e))
    fprintf(stderr, "E%u %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(o.bytes);
  enum { NOISE = 0xc3, AT = 64 };
#define FRESH() memset(arm64_lent, NOISE, sizeof arm64_lent)
#define RESULT (ARM64_LENT_AT + 8)
#define DONE()                                                                 \
  do {                                                                         \
    if (!arm64_run(&o, &run))                                                  \
      fprintf(stderr, "%s\n", run.wrong);                                      \
    REQUIRE(!run.wrong);                                                       \
  } while (0)
  const uint64_t high = UINT64_C(0xa5a5a5a500000000);
  FRESH();
  memcpy(arm64_lent + AT, (const unsigned char[]){9, 0, 0xfe, 0xff}, 4);
  run = (ArmRun){.entry = "_ery_wide",
                 .given = {ARM64_LENT_AT + AT, 3, ARM64_LENT_AT + AT, 2, 0, 0,
                           high | 0x55555500 | 0x80, high | 0xffffff00 | 1}};
  /* f at 0, g at 4, h at 8 and the address for the result at 16, with noise
     in what is between them. */
  memset(run.stack, 0x5a, sizeof run.stack);
  memcpy(run.stack, (const unsigned char[]){0x39, 0xf0}, 2);
  memcpy(run.stack + 4, (const unsigned char[]){0xfd, 0xff, 0xff, 0xff}, 4);
  memcpy(run.stack + 8, (const unsigned char[]){9, 0, 0, 0, 0, 0, 0, 0}, 8);
  for (unsigned k = 0; k < 8; k++)
    run.stack[16 + k] = (unsigned char)(RESULT >> 8 * k);
  DONE();
  const int64_t want =
      3 + 2 * 2 + 1000 + 9 - 2 - 128 * 13 + 0xf039 * 17 - 3 * 19 + 9 * 23;
  REQUIRE(!run.answer[0] && !run.answer[1] &&
          (int64_t)((uint64_t)get(arm64_lent + 8) |
                    (uint64_t)get(arm64_lent + 12) << 32) == want);
  REQUIRE(arm64_lent[7] == NOISE && arm64_lent[16] == NOISE);
  FRESH();
  arm64_lent[AT + 20] = 'x';
  run = (ArmRun){.entry = "_ery_find",
                 .given = {ARM64_LENT_AT + AT, 30, 'x', 3, RESULT}};
  DONE();
  REQUIRE(!run.answer[0] && get(arm64_lent + 8) == 20);
  /* A length above the limit is refused before the function begins. */
  run = (ArmRun){.entry = "_ery_find",
                 .given = {ARM64_LENT_AT + AT, (1 << 20) + 1, 'x', 3, RESULT}};
  DONE();
  REQUIRE(run.answer[0] == UINT64_C(410) && !run.answer[1]);
  FRESH();
  run = (ArmRun){.entry = "_ery_fill",
                 .given = {ARM64_LENT_AT + AT, 9, high | 0x1100 | 7, RESULT}};
  DONE();
  REQUIRE(!run.answer[0] && arm64_lent[8] == 1 && arm64_lent[9] == NOISE &&
          arm64_lent[AT - 1] == NOISE && arm64_lent[AT] == 7 &&
          arm64_lent[AT + 8] == 7 && arm64_lent[AT + 9] == NOISE);
  FRESH();
  run = (ArmRun){.entry = "_ery_owns", .given = {40000, RESULT}};
  DONE();
  REQUIRE(!run.answer[0] && get(arm64_lent + 8) == 40005 &&
          arm64_lent[12] == NOISE && run.maps && run.maps == run.unmaps);
  /* A trap in it, and one of the system, give everything back too. */
  FRESH();
  run = (ArmRun){.entry = "_ery_owns", .given = {0, RESULT}};
  DONE();
  REQUIRE((uint32_t)run.answer[0] == 401 && get(arm64_lent + 8) == 0xc3c3c3c3 &&
          run.maps == run.unmaps);
  for (unsigned k = 1; k <= 2; k++) {
    run =
        (ArmRun){.entry = "_ery_owns", .given = {40000, RESULT}, .fail_map = k};
    DONE();
    REQUIRE((uint32_t)run.answer[0] == 406 && run.unmaps == k - 1);
  }
  free_object(&o);
  release(p);
}
/* The operations on bytes, with every length up to some vectors, from places
   that no vector is aligned to, held against loops over the same bytes in the
   same program. */
static void vectors(void) {
  static const char text[] =
      "import std::text fn find(a:u8[],b:u8,from:u64)->u64{let mut i=from "
      "while i<len(a){if a[i]==b{return i} i=i+1} len(a)}"
      "fn count(a:u8[],b:u8,from:u64)->u64{let mut i=from let mut n=0 "
      "while i<len(a){if a[i]==b{n=n+1} i=i+1} n}"
      "fn same(a:u8[],b:u8[])->bool{if len(a)!=len(b){return false} "
      "let mut i=0 while i<len(a){if a[i]!=b[i]{return false} i=i+1} true}"
      "fn main(){let mut s=own(u8,96) let mut c=own(u8,96) let mut i=0 "
      "while i<96{s[i]=cast(u8,i*7%11) c[i]=s[i] i=i+1} let mut n=0 "
      "while n<70{let mut at=0 while at<18{let v=s[at..at+n] "
      "let mut b=0u8 while b<12{let from=cast(u64,b)*5%(n+1) "
      "if text::find_byte(v,b,from).index!=find(v,b,from){return 1} "
      "if text::count_byte(v,b,from)!=count(v,b,from){return 2} b=b+3} "
      "if !text::equals(v,c[at..at+n]){return 3} "
      "if n>0{let k=(n*5+at)%n c[at+k]=99 "
      "if text::equals(v,c[at..at+n]){return 4} "
      "if text::starts_with(s[at..],c[at..at+n]){return 5} "
      "c[at+k]=s[at+k]} "
      "if !text::starts_with(s[at..at+n+3],c[at..at+n]){return 6} "
      "if n>1 && text::starts_with(s[at..at+n-1],c[at..at+n]){return 7} "
      "at=at+1} n=n+1} 9}";
  Program *p = made(text);
  Error e;
  Object o;
  Observer seen = {0};
  REQUIRE(emit_observed_mode(p, find_target("aarch64-macos"), MODE_APPLICATION,
                             &o, &e, &seen) &&
          !seen.repeated);
  run = (ArmRun){.most = UINT64_C(1) << 28};
  if (!arm64_run(&o, &run))
    fprintf(stderr, "%s\n", run.wrong);
  if (run.status != 9)
    fprintf(stderr, "status %d\n", run.status);
  REQUIRE(!run.wrong && run.status == 9);
  free_object(&o);
  release(p);
}
/* Frames of every size around one, two and three pages, with each number of
   registers that a function saves: an odd one leaves a word without a store. */
static void frames(void) {
  for (unsigned pages = 1; pages <= 3; pages++)
    for (unsigned kept = 0; kept <= 11; kept++)
      for (unsigned n = 512 * pages - 24; n <= 512 * pages + 4; n++) {
        char text[1024], want[32];
        int at = snprintf(text, sizeof text,
                          "fn g(a:u64)->u64{let mut b=a b+1} fn f(a:u64)->u64{"
                          "let mut x=array(u64,%u) x[a]=a x[%u]=a+1 ",
                          n, n - 1);
        uint64_t sum = 4 + 3 + 4;
        for (unsigned k = 0; k < kept; k++) {
          at += snprintf(text + at, sizeof text - (size_t)at, "let v%u=a*%u ",
                         k, k + 2);
          sum += 3 * (k + 2);
        }
        at += snprintf(text + at, sizeof text - (size_t)at,
                       "let r=g(a) r+x[a]+x[%u]", n - 1);
        for (unsigned k = 0; k < kept; k++)
          at += snprintf(text + at, sizeof text - (size_t)at, "+v%u", k);
        snprintf(text + at, sizeof text - (size_t)at, "} fn main()->u64{f(3)}");
        snprintf(want, sizeof want, "%" PRIu64 "\n", sum);
        now = text;
        Program *p = made(text);
        const char *wrong = arm64_differs(p, want, 0);
        if (wrong)
          fprintf(stderr, "%s\n", wrong);
        REQUIRE(!wrong);
        release(p);
      }
}
int main(void) {
  frames();
  for (unsigned k = 0; k < PROGRAMS; k++)
    program(programs[k]);
  for (unsigned k = 0; k < sizeof edits / sizeof *edits; k++)
    claims_of(edits[k].source, edited, edits[k].edit, edits[k].same);
  claims_of("fn f(c:bool)->u64{if c{return 1} 2} fn main()->u64{f(true)}",
            turned, NULL, false);
  streams();
  hosted();
  reused();
  vectors();
  called();
  printf("arm64: %u programs, %lu changes, %lu refused, %lu of the others do "
         "the same\n",
         (unsigned)PROGRAMS, changed, refused, same);
  return 0;
}
