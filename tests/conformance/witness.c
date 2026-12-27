/* The witness of native code against code, claims and files that are wrong. All
   single bits of the machine code of several programs are inverted in turn. The
   witness may accept what is left only if it still does the same, and that is
   tried by running it. Claims, object files and executables are damaged in the
   same way, and random bytes are given for each of them. */
#include "../access.h"
#include "../differential/run.h"
#include "../network.h"
#include "backend/check/decode.h"
#include "backend/check/term.h"
#include "backend/native/native.h"
#include "holding.h"
#include "once.h"
#include <stdlib.h>
static const char *source;
static unsigned function;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\nfunction %u of %s\n", __LINE__, #x, \
              function, source);                                               \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
/* Every operation, branches, loops, calls, spills and traps. */
static const char *const programs[] = {
    "fn f(a:u8,b:u8)->u8{let c=a+b let d=c-b d*b}"
    "fn g(a:i16,b:i16)->i16{let c=a/b let d=a%b c+d}"
    "fn h(a:u64,b:u64)->u64{let mut s=0 let mut i=0 while s<a&&i<9{s=s+b "
    "i=i+1} s}"
    "fn main()->u64{cast(u64,f(3u8,4u8))+cast(u64,g(9i16,2i16))+h(7,2)}",
    "fn f(a:u64,b:u64)->u64{(a<<(b%64))/7+(a>>(b%8))%10+a*b}"
    "fn g(a:i64,b:i64)->i64{if a<b{return -a} if a==b||b>9i64{return b-a} "
    "~(a^b)}"
    "fn h(a:u32)->bool{let mut x=a!=5u32&&a>=2u32 x=!x x}"
    "fn main()->u64{let x=h(3u32) if x{return 1} "
    "f(12,3)+cast(u64,g(3i64,9i64)+3i64)}",
    "fn many(a:u64,b:i8,c:u16,d:i32,e:bool,f:i64,h:u8,i:i16)->u64{"
    "if e{return wrapping_add(a,cast(u64,c))} cast(u64,h)}"
    "fn none(a:u8){let b=a/3u8 if b==9u8{return}}"
    "fn main()->u64{let mut t=0 let mut i=0 while i<3{let a=i+1 let b=i+2 "
    "let c=i+3 let d=i+4 let e=i+5 let f=i+6 let g=i+7 none(200u8) "
    "t=t+many(a,-1i8,cast(u16,c&15|1),3i32,b>2,-9i64,7u8,-8i16) "
    "t=(t^a^b)+(c&d)+(e|f)+g i=i+1} t}",
    "fn w(a:u32,b:u32)->u32{wrapping_mul(wrapping_sub(a,b),wrapping_add(a,b))}"
    "fn c(a:u64)->i8{cast(i8,a)}fn k(a:i64)->u16{cast(u16,a)}"
    "fn s(a:i32,b:u64)->i32{(a<<b)>>1}"
    "fn main()->u64{cast(u64,w(9u32,2u32))+cast(u64,c(5))+"
    "cast(u64,k(77i64))+cast(u64,s(3i32,4))}"};
enum { PROGRAMS = sizeof programs / sizeof *programs };
/* Programs that use arguments and files, next to loads of the bytes that these
   change and of others. Their effects differ. */
static const char *const reaching[] = {
    "import std::args fn go(k:u64)->u64{let mut a=[9u8,8u8,7u8,6u8] "
    "let old=a[1] let r=args::get(k%5,a[k%2..]) "
    "((r.count*10+cast(u64,cast(u8,r.status)))*1000+cast(u64,a[1]))*1000"
    "+cast(u64,old)+args::count()}fn main()->u64{go(1)}",
    "import std::fs fn go(k:u64)->u64{let mut a=[97u8,8u8,7u8,46u8] "
    "let c=[1u8,2u8,3u8] let old=a[1] let mut b=[5u8,6u8] let "
    "r=fs::read_file(a[3*(k%2)..],"
    "b) let w=fs::create_file(a[..1+k%3],c) "
    "wrapping_mul(r.count*10+cast(u64,cast(u8,r.status)),7919)^"
    "(w.count*10+cast(u64,cast(u8,w.status)))^cast(u64,old)<<40"
    "^cast(u64,b[k%2])<<48}fn main()->u64{go(1)}",
    "import std::net fn go(k:u64)->u64{let mut a=[9u8,8u8,7u8,6u8] "
    "let mut s=own(u8,1) let mut l=own(u8,k%3) let old=a[1] "
    "let c=net::listen(l,cast(u32,k),7u16) let o=net::accept(l,s) "
    "if k%3>0{l[0]=cast(u8,k%4)} let y=net::wait(l,k) "
    "let r=net::receive(s,a[k%2..]) let i=net::readable(s,k) "
    "let w=net::send(s,a[..k%4]) let x=net::close(l) "
    "wrapping_mul((c.count*10+cast(u64,cast(u8,o.status)))*100+r.count*10"
    "+cast(u64,cast(u8,r.status))+y.count*3+cast(u64,cast(u8,y.status))*5,7919)"
    "^(w.count*10+cast(u64,cast(u8,w.status))"
    ")"
    "^cast(u64,old)<<40^cast(u64,a[1])<<48^cast(u64,cast(u8,x.status))<<56"
    "^cast(u64,cast(u8,i.status))<<60}fn main()->u64{go(1)}"};
enum { REACHING = sizeof reaching / sizeof *reaching };
static unsigned draw(uint64_t *from, unsigned n) {
  *from = *from * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(*from >> 33) % n;
}
/* The changes, which are the same where native code cannot run. */
static uint64_t seed = 11;
static unsigned pick(unsigned n) { return draw(&seed, n); }
static unsigned long tried, accepted, ran;

typedef struct {
  const Program *program;
  Witness *witness;
  const Object *whole; /* the object that the damaged code is put into */
} Setting;
static const unsigned char *object_text(const Object *o) {
  return o->bytes + 64;
}
#if RUNS_NATIVE
static uint64_t given = 11;
static unsigned any(unsigned n) { return draw(&given, n); }
/* An argument in the canonical form of its type, at an edge or anywhere. */
static uint64_t argument(unsigned type) {
  if (type == BOOL)
    return any(2);
  uint64_t top = type_mask(type), r = any(4) ? any(1u << 31) : UINT64_MAX,
           v = (r << 33 ^ (uint64_t)any(1u << 31) << 3 ^ any(8)) >> any(64);
  v = any(3) ? v & top : (top >> any(2)) - any(3);
  uint64_t sign = type_sign(type);
  return sign && v & sign ? v | ~top : v;
}
/* Which functions are tried: the changed one, or go, which reaches it. */
static bool holds;
static Loaded sound, damaged;
/* The streams of both, which have to be used alike. */
static Script moved[2];
static Wire wired[2];
static unsigned char input[7] = "stream";
/* One of each kind: empty, short, just too long and too long for all. */
static const Argument words[] = {{(const unsigned char *)"", 0},
                                 {(const unsigned char *)"\xff\0", 2},
                                 {(const unsigned char *)"abcd", 4},
                                 {input, ARGUMENT_BYTES + 1}};
/* The changed function against the sound one: n bytes of its code. */
static void compare(const Setting *s, unsigned k, uint32_t at,
                    const unsigned char *bytes, uint32_t n) {
  Object copy = {malloc(s->whole->size), s->whole->size};
  REQUIRE(copy.bytes);
  memcpy(copy.bytes, s->whole->bytes, copy.size);
  REQUIRE(run_load(&sound, s->whole, NULL, 0));
  memcpy(copy.bytes + 64 + sound.entry[k] + at, bytes, n);
  REQUIRE(run_load(&damaged, &copy, NULL, 0));
  unsigned called = holds ? s->program->ir.nf - 2 : k;
  const Function *callee = &s->program->ir.f[called];
  run_guarded = holds;
  for (unsigned round = 0; round < (holds ? 60 : 400); round++) {
    uint64_t arguments[8];
    for (unsigned a = 0; a < 8; a++)
      arguments[a] = a < callee->arity
                         ? argument(s->program->ir.ins[callee->first + a].type)
                         : 0;
    if (holds)
      arguments[0] = round;
    Host streams[2];
    Files files[2];
    Net nets[2];
    Grants grants[2];
    for (unsigned m = 0; m < 2; m++) {
      moved[m] = (Script){
          .input = input, .bytes = round % 8, .seed = round % 3 ? round : 0};
      streams[m] = stream_host(&moved[m]);
      files[m] = access_files(&moved[m]);
      wired[m] = (Wire){.s = &moved[m]};
      nets[m] = wire_net(&wired[m]);
      grants[m] =
          (Grants){&streams[m], &files[m], words, round % 5, &nets[m], NULL};
    }
    run_host = &streams[0];
    run_grants = &grants[0];
    Outcome a = run_call(&sound, sound.entry[called], arguments);
    run_host = &streams[1];
    run_grants = &grants[1];
    Outcome b = run_call(&damaged, damaged.entry[called], arguments);
    run_grants = NULL;
    REQUIRE(stream_same(&moved[0], &moved[1]));
    REQUIRE(!wired[0].wrong && !wired[1].wrong &&
            wired[0].opened == wired[0].closed);
    REQUIRE(a.trapped == b.trapped && a.code == b.code && a.start == b.start &&
            a.end == b.end && !b.broken && a.maps == b.maps && !b.kept &&
            a.held == b.held &&
            (a.value == b.value || callee->returns == UNIT));
  }
  ran++;
  free(copy.bytes);
}
#endif
/* A copy of a claim whose parts may be changed. */
typedef struct {
  Claim claim;
  unsigned char *code;
  Link *links;
  uint32_t *block, *place, *global;
  uint64_t *live;
  LeftOut out;
  unsigned blocks, values;
} Damaged;
static void *duplicate(const void *from, size_t n) {
  void *to = malloc(n ? n : 1);
  REQUIRE(to);
  return n ? memcpy(to, from, n) : to;
}
static Damaged copy_claim(const Program *p, unsigned k, const Claim *c) {
  const Function *f = &p->ir.f[k];
  Damaged d = {.claim = *c,
               .blocks = f->block_end - f->block,
               .values = values_of(&p->ir, f)};
  d.claim.code = d.code = duplicate(c->code, c->size);
  d.claim.links = d.links = duplicate(c->links, c->nlinks * sizeof *c->links);
  d.claim.block = d.block =
      duplicate(c->block, (d.blocks + 1) * sizeof *c->block);
  d.claim.place = d.place = duplicate(c->place, d.values * sizeof *c->place);
  d.claim.global = d.global =
      duplicate(c->global, c->nglobal * sizeof *c->global);
  d.claim.live = d.live =
      duplicate(c->live, (size_t)d.blocks * c->words * sizeof *c->live);
  d.out = copy_left_out(&p->ir, k, c, &d.claim);
  return d;
}
static void free_copy(Damaged *d) {
  free(d->code);
  free(d->links);
  free(d->block);
  free(d->place);
  free(d->global);
  free(d->live);
  free_left_out(&d->out);
}
/* Why changes were refused, each reason once. */
static const char *reasons[128];
static unsigned nreasons;
static void noted(const char *why) {
  unsigned k = 0;
  while (k < nreasons && strcmp(reasons[k], why))
    k++;
  if (k == nreasons) {
    REQUIRE(k < sizeof reasons / sizeof *reasons);
    reasons[nreasons++] = why;
  }
}
static bool witnessed(const Setting *s, const Damaged *d) {
  tried++;
  bool ok = witness_function(s->witness, function, &d->claim);
  REQUIRE(ok == !*witness_reason(s->witness));
  if (!ok)
    noted(witness_reason(s->witness));
  accepted += ok;
  return ok;
}
/* A change of several bytes that is accepted. Each of them alone has to be as
   well, as in the report of a check that cannot fail, which nothing reaches. */
static void harmless(const Setting *s, Damaged *d, const unsigned char *was,
                     uint32_t from, uint32_t n) {
#if RUNS_NATIVE
  compare(s, function, from, d->code + from, n);
#endif
  unsigned char *now = duplicate(d->code + from, n);
  for (uint32_t k = 0; k < n; k++) {
    memcpy(d->code + from, was + from, n);
    d->code[from + k] = now[k];
    REQUIRE(witnessed(s, d));
  }
  free(now);
}
static void damage_code(const Setting *s, Damaged *d) {
  for (uint32_t at = 0; at < d->claim.size; at++) {
    unsigned char was = d->code[at];
    for (unsigned byte = 0; byte < 256; byte++) {
      d->code[at] = (unsigned char)byte;
      if (byte != was && witnessed(s, d)) {
#if RUNS_NATIVE
        compare(s, function, at, d->code + at, 1);
#endif
      }
    }
    d->code[at] = was;
  }
  /* What follows the call that does not return, though nothing reaches it. */
  if (d->claim.nlinks && d->links[d->claim.nlinks - 1].target == LINK_TRAP) {
    d->code[d->claim.size - 1] = 0x90;
    REQUIRE(!witnessed(s, d));
    d->code[d->claim.size - 1] = 0xcc;
  }
  /* Bytes that go missing, and random ones. */
  uint32_t size = d->claim.size;
  for (uint32_t n = 0; n < size; n++) {
    d->claim.size = n;
    REQUIRE(!witnessed(s, d));
  }
  d->claim.size = size;
  for (unsigned round = 0; round < 200; round++) {
    uint32_t from = pick(size), n = 1 + pick(size - from);
    unsigned char *kept = duplicate(d->code, size);
    for (uint32_t k = 0; k < n; k++)
      d->code[from + k] = (unsigned char)pick(256);
    if (memcmp(kept, d->code, size) && witnessed(s, d))
      harmless(s, d, kept, from, n);
    memcpy(d->code, kept, size);
    free(kept);
  }
  REQUIRE(witnessed(s, d));
}
/* What is said to be left out, and what is said of the blocks. Each of these
   may still be true. */
static void damage_left_out(const Setting *s, Damaged *d,
                            const uint32_t changes[6]) {
  LeftOut *o = &d->out;
  for (size_t b = 0; o->known && b < 64 * o->rows; b++) {
    o->known[b / 64] ^= UINT64_C(1) << b % 64;
    witnessed(s, d);
    o->known[b / 64] ^= UINT64_C(1) << b % 64;
  }
  for (size_t k = 0; o->omit && k < o->instructions; k++)
    for (unsigned bits = 1; bits < 256; bits = 2 * bits + (bits == 4)) {
      o->omit[k] ^= (unsigned char)bits;
      witnessed(s, d);
      o->omit[k] ^= (unsigned char)bits;
    }
  for (uint32_t b = 0; b < d->claim.blocks; b++) {
    for (unsigned n = 0; n < 6; n++) {
      o->turn[b] += changes[n];
      REQUIRE(!witnessed(s, d)); /* some block then has no place */
      o->turn[b] -= changes[n];
    }
    /* Two that change places. Only blocks without code can. */
    for (uint32_t k = 0; k < b; k++) {
      const uint32_t was = o->turn[b];
      o->turn[b] = o->turn[k];
      o->turn[k] = was;
      witnessed(s, d);
      if (d->block[b] != d->block[b + 1] && d->block[k] != d->block[k + 1])
        REQUIRE(!witnessed(s, d));
      o->turn[k] = o->turn[b];
      o->turn[b] = was;
    }
  }
  for (uint32_t k = 0; k < d->claim.nsteady; k++) {
    const Steady was = o->steady[k];
    for (unsigned n = 0; n < 6; n++) {
      o->steady[k].first += changes[n];
      witnessed(s, d);
      o->steady[k] = was;
      o->steady[k].last += changes[n];
      witnessed(s, d);
      o->steady[k] = was;
      o->steady[k].reg += changes[n];
      REQUIRE(!witnessed(s, d));
      o->steady[k] = was;
      o->steady[k].value += changes[n];
      REQUIRE(!witnessed(s, d));
      o->steady[k] = was;
    }
    o->steady[k].first = 0; /* and nothing leads into the first block */
    REQUIRE(!witnessed(s, d));
    o->steady[k] = was;
  }
  uint32_t facts = d->claim.nfacts;
  for (uint32_t k = 0; k < facts; k++) {
    const Fact was = o->facts[k];
    for (unsigned n = 0; n < 6 * 7; n++) {
      Fact *f = &o->facts[k];
      uint32_t by = changes[n % 6];
      switch (n / 6) {
      case 0:
        f->block += by;
        break;
      case 1:
        f->kind = (unsigned char)(f->kind + by);
        break;
      case 2:
        f->type = (unsigned char)(f->type + by);
        break;
      case 3:
        f->a += by;
        break;
      case 4:
        f->b += by;
        break;
      case 5:
        f->c += by;
        break;
      default:
        f->k = n % 6 < 3 ? f->k + (n % 6 ? -(int64_t)n : 1)
                         : (int64_t)((uint64_t)by << 32);
      }
      witnessed(s, d);
      *f = was;
    }
    d->claim.nfacts = k; /* the rest are missing */
    witnessed(s, d);
    d->claim.nfacts = facts;
  }
}
/* The code is right in all of these, so only what a claim says about calls must
   be refused. The rest must be read without harm. */
static void damage_claim(const Setting *s, Damaged *d) {
  static const uint32_t changes[] = {1, UINT32_MAX, 8, 32, 1000000, 1u << 31};
  for (unsigned n = 0; n < 6; n++) {
    for (unsigned b = 0; b <= d->blocks; b++) {
      d->block[b] += changes[n];
      witnessed(s, d);
      d->block[b] -= changes[n];
    }
    for (unsigned v = 0; v < d->values; v++) {
      d->place[v] += changes[n];
      witnessed(s, d);
      d->place[v] -= changes[n];
    }
    for (uint32_t g = 0; g < d->claim.nglobal; g++) {
      d->global[g] += changes[n];
      witnessed(s, d);
      d->global[g] -= changes[n];
    }
    for (uint32_t l = 0; l < d->claim.nlinks; l++) {
      d->links[l].at += changes[n];
      REQUIRE(!witnessed(s, d));
      d->links[l].at -= changes[n];
      d->links[l].target += changes[n];
      REQUIRE(!witnessed(s, d));
      d->links[l].target -= changes[n];
    }
  }
  for (size_t b = 0; b < (size_t)64 * d->blocks * d->claim.words; b++) {
    d->live[b / 64] ^= UINT64_C(1) << b % 64;
    witnessed(s, d);
    d->live[b / 64] ^= UINT64_C(1) << b % 64;
  }
  if (d->claim.nlinks) {
    d->claim.nlinks--;
    REQUIRE(!witnessed(s, d));
    d->claim.nlinks++;
  }
  damage_left_out(s, d, changes);
  /* Places that belong to the caller, or to nothing. */
  for (uint32_t g = 0; g < d->claim.nglobal; g++)
    for (uint32_t place = 0; place < 80; place++) {
      uint32_t was = d->place[d->global[g]];
      d->place[d->global[g]] = place;
      witnessed(s, d);
      d->place[d->global[g]] = was;
    }
  REQUIRE(witnessed(s, d));
}
static Damaged claims[32];
static void keep(void *context, unsigned k, Claim *c) {
  REQUIRE(k < 32);
  claims[k] = copy_claim(context, k, c);
}
static void every_function(Program *p) {
  Observer o = {.context = p, .claimed = keep};
  Object object;
  Error e;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
          !o.repeated);
  Layout layout;
  layout_all(&p->ir, &layout);
  Setting s = {p, witness_open(&p->ir, &layout), &object};
  REQUIRE(s.witness);
  for (function = 0; function < p->ir.nf; function++) {
    damage_code(&s, &claims[function]);
    damage_claim(&s, &claims[function]);
    /* The code of one function is not that of another. */
    unsigned own = function;
    for (function = 0; function < p->ir.nf; function++)
      if (function != own)
        REQUIRE(!witnessed(&s, &claims[own]));
    function = own;
  }
  for (unsigned k = 0; k < p->ir.nf; k++)
    free_copy(&claims[k]);
  witness_close(s.witness);
  free_object(&object);
}

/* Takes bytes out of the code, and moves what a claim says of those after. */
static void cut(Damaged *d, uint32_t at, uint32_t n) {
  d->claim.size -= n;
  memmove(d->code + at, d->code + at + n, d->claim.size - at);
  for (unsigned b = 0; b <= d->blocks; b++)
    d->block[b] -= d->block[b] > at ? n : 0;
  for (uint32_t k = 0; k < d->claim.nlinks; k++)
    d->links[k].at -= d->links[k].at > at ? n : 0;
}
/* Frames that are taken and released alike, yet are not as they must be. No
   change of one byte does that. */
static void frames(void) {
  static char text[40000];
  size_t n = (size_t)snprintf(
      text, sizeof text,
      "fn one(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,g:u64,h:u64)->u64{h}fn "
      "f(a:u64)->u64{");
  for (unsigned k = 0; k < 380; k++)
    n += (size_t)snprintf(text + n, sizeof text - n, "let v%u=~a ", k);
  for (unsigned k = 0; k < 28; k++)
    n += (size_t)snprintf(text + n, sizeof text - n,
                          "one(~a,~a,~a,~a,~a,~a,~a,");
  n += (size_t)snprintf(text + n, sizeof text - n, "a");
  for (unsigned k = 0; k < 28; k++)
    n += (size_t)snprintf(text + n, sizeof text - n, ")");
  for (unsigned k = 0; k < 380; k++)
    n += (size_t)snprintf(text + n, sizeof text - n, "^v%u", k);
  n += (size_t)snprintf(text + n, sizeof text - n, "}fn main()->u64{f(f(2))}");
  source = text;
  Error e;
  Program *p = compile((const unsigned char *)text, n, &e);
  REQUIRE(p);
  Observer o = {.context = p, .claimed = keep};
  Object object;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
          !o.repeated);
  Layout layout;
  layout_all(&p->ir, &layout);
  Setting s = {p, witness_open(&p->ir, &layout), &object};
  REQUIRE(s.witness);
  /* main: sub rsp, 8 and add rsp, 8 become 16, and calls are not aligned. */
  function = 2;
  Damaged *d = &claims[2];
  static const unsigned char take[] = {0x48, 0x83, 0xec, 8},
                             give[] = {0x48, 0x83, 0xc4, 8};
  uint32_t back = d->claim.size - 5;
  REQUIRE(!memcmp(d->code, take, 4) && !memcmp(d->code + back, give, 4));
  d->code[3] = d->code[back + 3] = 24;
  REQUIRE(witnessed(&s, d));
  d->code[3] = d->code[back + 3] = 16;
  REQUIRE(!witnessed(&s, d));
  /* f: a page is taken, touched, and the rest taken. The touch goes. */
  function = 1;
  d = &claims[1];
  static const unsigned char page[] = {0x48, 0x81, 0xec, 0,    0x10, 0,
                                       0,    0x48, 0x89, 0x04, 0x24};
  uint32_t at = 0;
  while (at < 40 && memcmp(d->code + at, page, sizeof page))
    at++;
  REQUIRE(at < 40 && witnessed(&s, d));
  /* 8 bytes move between the two steps. The frame stays the same, but a first
     step of more than a page could pass the guard of the stack untouched. */
  unsigned char *first = d->code + at + 3, *rest = d->code + at + 14;
  REQUIRE(!memcmp(rest - 3, page, 3) && *rest >= 8);
  *first = 8;
  *rest = (unsigned char)(*rest - 8);
  REQUIRE(!witnessed(&s, d));
  *first = 0;
  *rest = (unsigned char)(*rest + 8);
  REQUIRE(witnessed(&s, d));
  cut(d, at + 7, 4);
  REQUIRE(!witnessed(&s, d));
  for (unsigned k = 0; k < p->ir.nf; k++)
    free_copy(&claims[k]);
  witness_close(s.witness);
  free_object(&object);
  release(p);
}

/* A branch back to the first block. Validation refuses it, and so does the
   witness by itself: what the code assumes there holds only for a call. */
static void entered(void) {
  source = "fn main()->u64{let mut x=0 while x<3{x=x+1} x}";
  Error e;
  Program *p =
      compile((const unsigned char *)source, (unsigned)strlen(source), &e);
  REQUIRE(p);
  Object object;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &object, &e));
  free_object(&object);
  for (unsigned b = 1; b < p->ir.nb; b++)
    if (p->ir.blocks[b].term == JUMP && p->ir.blocks[b].to <= b)
      p->ir.blocks[b].to = 0;
  REQUIRE(!validate(&p->ir));
  REQUIRE(!emit_native(p, find_target("x86_64-linux"), &object, &e));
  REQUIRE(e.code == 505 && !object.bytes);
  release(p);
}
/* What the witness takes for a division by a constant is one, for the dividends
   at which a quotient changes, and every such division is recognized. */
static uint64_t high(uint64_t x, uint64_t y) {
  uint64_t r = 0;
  for (unsigned k = 64; k-- > 0;) { /* bit by bit, from the top of y */
    uint64_t carry = 0;
    if (y >> (63 - k) & 1) {
      r += x;
      carry = r < x;
    }
    r = r >> 1 | carry << 63;
  }
  return r;
}
static void magic(void) {
  static Node node[64];
  static uint32_t bucket[64], list[64];
  Terms t = {node, bucket, list, 0, 63, 63, false};
  unsigned long known = 0;
  for (unsigned round = 0; round < 40000; round++) {
    uint64_t d = 3 + (round < 2000 ? round
                                   : ((uint64_t)pick(1u << 31) << 32 |
                                      (uint64_t)pick(1u << 31) << 1) >>
                                         pick(62));
    if (!(d & (d - 1)))
      continue;
    unsigned s = 0;
    while (d >> (s + 1))
      s++;
    /* The top half of 2^(64+s) / d, one bit at a time, rounded up. */
    uint64_t rest = 0, m = 0;
    for (unsigned k = 65 + s; k-- > 0;) {
      bool over = rest >> 63;
      rest = rest << 1 | (k == 64 + s);
      m <<= 1;
      if (over || rest >= d) {
        rest -= d;
        m |= 1;
      }
    }
    m += round % 3 == 2 ? UINT64_MAX : 1 + round % 3; /* one off, too */
    unsigned count = round % 7 == 3 ? s + 1 : round % 7 == 5 ? s - 1 : s;
    terms_clear(&t);
    Term x = t_name(&t, NAME_VALUE, 0),
         q = t_make(&t, T_SHR, t_make(&t, T_HIGH, x, t_constant(&t, m)),
                    t_constant(&t, count));
    REQUIRE(q);
    if (t.node[q].kind != T_UDIV) {
      REQUIRE(t.node[q].kind == T_SHR);
      continue;
    }
    known++;
    uint64_t by = t.node[t.node[q].b].value, most = UINT64_MAX / by;
    for (unsigned k = 0; k < 24; k++) {
      uint64_t times = k < 6    ? most - k / 3
                       : k < 12 ? most >> (k - 5)
                                : k,
               a = times * by + k % 3 - 1;
      if (k == 23)
        a = UINT64_MAX;
      REQUIRE(high(a, m) >> count == a / by);
    }
  }
  REQUIRE(known > 5000);
}
/* What the reader of files relies on. */
static uint64_t get(const unsigned char *at, unsigned n) {
  uint64_t v = 0;
  while (n--)
    v = v << 8 | at[n];
  return v;
}
static void put(unsigned char *at, uint64_t v, unsigned n) {
  for (; n--; v >>= 8)
    *at++ = (unsigned char)v;
}
static Text whole; /* of the object under test */
static void object_file(const Program *p, Mode mode) {
  Object o;
  Error e;
  Observer once = {0};
  REQUIRE(
      emit_observed_mode(p, find_target("x86_64-linux"), mode, &o, &e, &once) &&
      !once.repeated);
  uint64_t table = get(o.bytes + 40, 8), links = get(o.bytes + table + 152, 8),
           nlinks = get(o.bytes + table + 160, 8) / 24,
           symbols = get(o.bytes + table + 216, 8),
           nsymbols = get(o.bytes + table + 224, 8) / 24,
           strings = get(o.bytes + table + 280, 8),
           names = get(o.bytes + table + 344, 8);
  uint32_t start[32], end[32];
  Link link[256];
  uint32_t nf = p->ir.nf, routines = (uint32_t)nsymbols - 2 - nf;
  /* The routines that the file names, by their place among its symbols. */
  const bool files = uses_effect(p, EFFECT_READ_FILE),
             network = uses_network(p),
             arguments = files || network || uses_effect(p, EFFECT_ARGUMENTS),
             streams = arguments || uses_streams(p) || mode == MODE_APPLICATION;
  uint32_t have[ROUTINES], held = 0;
  for (uint32_t k = ROUTINE_TRAP; k < ROUTINE_RETURN; k++)
    if (k == ROUTINE_TRAP || (k <= ROUTINE_DROP          ? routines > 4
                              : k <= ROUTINE_ERROR       ? streams
                              : k <= ROUTINE_ARGUMENT    ? arguments
                              : k <= ROUTINE_CREATE_FILE ? files
                                                         : network))
      have[held++] = k;
  REQUIRE(nf <= 32 && nlinks <= 256 && routines == held);
  for (uint32_t k = 0; k < nf; k++) {
    const unsigned char *at = o.bytes + symbols + 24 * (k + 1);
    start[k] = (uint32_t)get(at + 8, 8);
    end[k] = start[k] + (uint32_t)get(at + 16, 8);
  }
  for (uint32_t k = 0; k < nlinks; k++) {
    uint32_t to = (uint32_t)get(o.bytes + links + 24 * k + 12, 4);
    link[k] = (Link){(uint32_t)get(o.bytes + links + 24 * k, 8),
                     to > nf ? LINK_ROUTINE(have[to - nf - 1]) : to - 1};
  }
  unsigned char *text =
      duplicate(object_text(&o), get(o.bytes + table + 96, 8));
  whole = (Text){
      .text = text,
      .size = (uint32_t)get(o.bytes + table + 96, 8),
      .links = link,
      .nlinks = (uint32_t)nlinks,
      .start = start,
      .end = end,
      .nf = nf,
      .system = OS_LINUX,
      .main_id = p->ir.main_id,
      .mode = mode,
      .entry = (uint32_t)get(o.bytes + symbols + 24 * (nsymbols - 1) + 8, 8),
      .p = &p->ir};
  for (uint32_t k = 0; k < routines; k++)
    whole.routine[have[k]] =
        (uint32_t)get(o.bytes + symbols + 24 * (nf + 1 + k) + 8, 8);
  REQUIRE(witness_object(&whole, o.bytes, o.size));
  /* A process may not end in the way of the other mode. */
  whole.mode = mode == MODE_RESULT ? MODE_APPLICATION : MODE_RESULT;
  REQUIRE(!witness_object(&whole, o.bytes, o.size));
  whole.mode = mode;
  /* Nor may it be able to do more than the program says, or less. */
  for (unsigned k = 0; k <= REACHING; k++) {
    Program *said = k < REACHING ? compile((const unsigned char *)reaching[k],
                                           strlen(reaching[k]), &e)
                                 : NULL;
    static const IR quiet;
    whole.p = said ? &said->ir : &quiet;
    /* The programs of the list: arguments, files as well, sockets as well. */
    REQUIRE((k == REACHING || said) &&
            witness_object(&whole, o.bytes, o.size) ==
                (arguments == (k < REACHING) && files == (k == 1) &&
                 network == (k == 2)));
    release(said);
  }
  whole.p = &p->ir;
  /* A bit may be lost where nothing depends on it: in names, sizes of symbols,
     alignments and the gaps between the parts. */
  for (size_t at = 0; at < o.size; at++)
    for (unsigned bit = 0; bit < 8; bit++) {
      o.bytes[at] ^= (unsigned char)(1u << bit);
      tried++;
      if (witness_object(&whole, o.bytes, o.size)) {
        accepted++;
        bool code = at >= 64 && at < 64 + whole.size,
             relocations = at >= links && at < links + 24 * nlinks,
             header = at < 64, symbol = at >= symbols && at < strings,
             name = at >= strings && at < names;
        REQUIRE(!code && !relocations && !header);
        uint64_t within = symbol ? (at - symbols) % 24 : 0;
        /* The first symbol is not read. Of the rest: the name, visibility and
           size, and where a routine lies that no call names, but not the entry.
         */
        bool named = (at - symbols) / 24 == nsymbols - 1; /* the entry */
        for (uint32_t k = 0; symbol && k < nlinks; k++)
          named |= get(o.bytes + links + 24 * k + 12, 4) == (at - symbols) / 24;
        REQUIRE(!symbol || at < symbols + 24 || within < 4 || within == 5 ||
                within >= 16 || (within >= 8 && !named));
        (void)name;
        if (at >= table) {
          uint64_t field = (at - table) % 64, k = (at - table) / 64;
          bool numbers = field >= 40; /* links, alignment, entry size */
          bool places = k >= 4 && field >= 24 && field < 40;
          REQUIRE(field < 4 || numbers || places || !k);
        }
      }
      o.bytes[at] ^= (unsigned char)(1u << bit);
    }
  for (size_t n = 0; n < o.size; n++)
    REQUIRE(!witness_object(&whole, o.bytes, n));
  /* Code between two functions, where no function was checked. */
  for (uint32_t k = 0; k < nf; k++)
    if (end[k] % 16) {
      text[end[k]] = o.bytes[64 + end[k]] = 0x90;
      REQUIRE(!witness_object(&whole, o.bytes, o.size));
      text[end[k]] = o.bytes[64 + end[k]] = 0xcc;
    }
  REQUIRE(witness_object(&whole, o.bytes, o.size));
  /* The bytes of the runtime are known, all of them, though the file agrees. */
  for (uint32_t at = whole.entry; at < whole.size; at++) {
    text[at] = o.bytes[64 + at] ^= (unsigned char)(1u << at % 8);
    REQUIRE(!witness_object(&whole, o.bytes, o.size));
    text[at] = o.bytes[64 + at] ^= (unsigned char)(1u << at % 8);
  }
  /* The call of main is at its one place, though the object says the same of
     another. */
  uint64_t last = links + 24 * (nlinks - 1);
  link[nlinks - 1].at++;
  put(o.bytes + last, link[nlinks - 1].at, 8);
  REQUIRE(!witness_object(&whole, o.bytes, o.size));
  put(o.bytes + last, --link[nlinks - 1].at, 8);
  /* A routine that this runtime lacks is not its beginning either. */
  if (routines == 1 || streams) {
    uint64_t symbol = get(o.bytes + links + 12, 4);
    uint32_t target = link[0].target;
    link[0].target = LINK_ROUTINE(ROUTINE_NEW);
    put(o.bytes + links + 12, nsymbols - 1, 4);
    REQUIRE(nlinks > 1 && !witness_object(&whole, o.bytes, o.size));
    link[0].target = target;
    put(o.bytes + links + 12, symbol, 4);
  }
  REQUIRE(witness_object(&whole, o.bytes, o.size));
  /* The runtime starts nothing but main. */
  Text other = whole;
  other.main_id = p->ir.main_id ? 0 : 1;
  REQUIRE(!witness_object(&other, o.bytes, o.size));

  /* An executable as a linker would make it. */
  enum { AT = 4096, BASE = 0x400000 };
  size_t size = AT + whole.size;
  unsigned char *image = calloc(1, size + 4096);
  REQUIRE(image);
  static const unsigned char ident[] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
  memcpy(image, ident, sizeof ident);
  put(image + 16, 2, 2);
  put(image + 18, 62, 2);
  put(image + 20, 1, 4);
  put(image + 24, BASE + AT + whole.entry, 8);
  put(image + 32, 64, 8);
  put(image + 52, 64, 2);
  put(image + 54, 56, 2);
  put(image + 56, 3, 2);
  static const uint64_t segments[3][6] = {{1, 4, 0, BASE, 232, 232},
                                          {1, 5, AT, BASE + AT, 0, 0},
                                          {0x6474e551, 6, 0, 0, 0, 0}};
  for (unsigned k = 0; k < 3; k++) {
    unsigned char *h = image + 64 + 56 * k;
    put(h, segments[k][0], 4);
    put(h + 4, segments[k][1], 4);
    put(h + 8, segments[k][2], 8);
    put(h + 16, segments[k][3], 8);
    put(h + 24, segments[k][3], 8);
    put(h + 32, k == 1 ? whole.size : segments[k][4], 8);
    put(h + 40, k == 1 ? whole.size : segments[k][5], 8);
    put(h + 48, k == 2 ? 16 : 4096, 8);
  }
  memcpy(image + AT, text, whole.size);
  for (uint32_t k = 0; k < nlinks; k++)
    put(image + AT + link[k].at,
        (link[k].target < nf ? start[link[k].target]
                             : whole.routine[LINK_TRAP - link[k].target]) -
            (uint64_t)link[k].at - 4,
        4);
  REQUIRE(matches_object(&o, image, size));
  for (size_t at = 0; at < size; at++) {
    if (at == 232)
      at = AT; /* nothing lies between */
    for (unsigned bit = 0; bit < 8; bit++) {
      image[at] ^= (unsigned char)(1u << bit);
      tried++;
      if (matches_object(&o, image, size)) {
        accepted++;
        REQUIRE(at < AT && !(at < 28)); /* no code, type or entry */
        uint64_t k = at < 64 ? 3 : (at - 64) / 56,
                 field = at < 64 ? 0 : (at - 64) % 56;
        /* The sections, which a running program does not have. Of a segment
           the second address and the alignment, and of data where it lies. */
        REQUIRE(k == 3 ? at >= 40 && (at < 48 || at >= 58)
                       : field >= 48 || (field >= 24 && field < 32) ||
                             (k == 0 && field >= 8) || k == 2);
        /* The stack must not run, whatever else is said of it. */
        REQUIRE(k != 2 || field > 4 || (field == 4 && bit));
      }
      image[at] ^= (unsigned char)(1u << bit);
    }
  }
  /* Data that a loader would put over the code, or the code over data. */
  static const uint64_t over[] = {BASE + AT, BASE + AT - 231, BASE + AT + 1};
  for (unsigned k = 0; k < 3; k++) {
    put(image + 64 + 16, over[k], 8);
    REQUIRE(!matches_object(&o, image, size));
  }
  /* Files that hold the right code and that no system could start: a segment
     elsewhere in its page than in the file, at address 0, on the lowest pages,
     before one that comes earlier in memory, where the stack is, across that
     limit, or on the last page of the code. */
  static const uint64_t lost[] = {BASE + 8, 0, 0x1000, UINT64_C(1) << 31};
  for (unsigned k = 0; k < 4; k++) {
    put(image + 64 + 16, lost[k], 8);
    REQUIRE(!matches_object(&o, image, size));
  }
  put(image + 64 + 16, BASE, 8);
  {
    unsigned char first[56], *a = image + 64, *b = a + 56;
    memcpy(first, a, 56);
    memcpy(a, b, 56);
    memcpy(b, first, 56);
    REQUIRE(!matches_object(&o, image, size)); /* not in order */
    uint64_t past = (whole.size + 15) & ~UINT64_C(15);
    put(b + 8, past, 8);
    put(b + 16, BASE + AT + past, 8);
    put(b + 32, 16, 8);
    put(b + 40, 16, 8);
    REQUIRE(past % 4096 < 4000 && !matches_object(&o, image, size));
    put(b + 16, BASE + 2 * AT + past, 8);
    REQUIRE(matches_object(&o, image, size));
    static const uint64_t top = UINT64_C(1) << 32;
    put(b + 8, 0, 8);
    put(b + 16, top - 4096, 8);
    REQUIRE(matches_object(&o, image, size));
    put(b + 16, top, 8);
    REQUIRE(!matches_object(&o, image, size));
    put(b + 16, UINT64_C(1) << 46, 8);
    REQUIRE(!matches_object(&o, image, size));
    put(b + 8, 4096 - 8, 8);
    put(b + 16, top - 8, 8);
    REQUIRE(!matches_object(&o, image, size));
    memcpy(b, a, 56);
    memcpy(a, first, 56);
  }
  put(image + 64 + 16, BASE, 8);
  REQUIRE(matches_object(&o, image, size));
  /* int3 to the end of the page, and nothing else. */
  memset(image + size, 0xcc, 64);
  put(image + 64 + 56 + 32, whole.size + 64, 8);
  put(image + 64 + 56 + 40, whole.size + 64, 8);
  REQUIRE(matches_object(&o, image, size + 64));
  REQUIRE(!matches_object(&o, image, size + 63));
  image[size + 40] = 0x90;
  REQUIRE(!matches_object(&o, image, size + 64));
  for (unsigned round = 0; round < 2000; round++) {
    size_t from = pick(300), n = 1 + pick(20);
    unsigned char kept[20];
    memcpy(kept, image + from, n);
    for (size_t k = 0; k < n; k++)
      image[from + k] = (unsigned char)pick(256);
    matches_object(&o, image, pick(2) ? size : pick(4500));
    memcpy(image + from, kept, n);
  }
  free(image);
  free(text);
  free_object(&o);
}
/* Forms that say in more bytes, or with bits that count for nothing, what a
   shorter one says, and operands that generated code never has. */
static void longer(void) {
  static const struct {
    unsigned n;
    unsigned char code[10];
  } refused[] = {
      {5, {0x48, 0x8b, 0x44, 0x24, 0}},           /* mov rax, [rsp + 0] */
      {8, {0x48, 0x8b, 0x84, 0x24, 8, 0, 0, 0}},  /* a short distance */
      {8, {0x48, 0x8b, 0x84, 0x24, 0, 0, 0, 0}},  /* and none */
      {4, {0x48, 0xc1, 0xe0, 64}},                /* shl rax, 64 */
      {4, {0x48, 0x8b, 0x04, 0x25}},              /* an absolute address */
      {4, {0x48, 0x8b, 0x47, 0}},                 /* mov rax, [rdi + 0] */
      {5, {0x4a, 0x8b, 0x44, 0x24, 0}},           /* [rsp + r12 + 0] */
      {4, {0x48, 0x8b, 0x04, 0x27}},              /* [rdi] with an index */
      {4, {0x48, 0x8b, 0x04, 0x64}},              /* [rsp] with a scale */
      {5, {0x49, 0x8b, 0x44, 0x24, 0}},           /* [r12 + 0] */
      {7, {0x48, 0x8b, 0x05, 0, 0, 0, 0}},        /* from the next one */
      {4, {0x40, 0x88, 0x04, 0x24}},              /* a prefix for al */
      {3, {0x88, 0x3c, 0x24}},                    /* bh, not dil */
      {2, {0x89, 0x07 | 0xc0}},                   /* a store into a register */
      {4, {0x66, 0x40, 0x89, 0x07}},              /* a prefix that says none */
      {3, {0x66, 0x8b, 0x07}},                    /* a load of 16 bits */
      {3, {0x48, 0x8d, 0xc7}},                    /* lea of a register */
      {2, {0xf3, 0xab}},                          /* rep stosd */
      {3, {0xf2, 0x48, 0xab}},                    /* repne stosq */
      {3, {0xf3, 0x48, 0xa7}},                    /* rep cmpsq */
      {3, {0x48, 0x03, 0x07}},                    /* add rax, [rdi] */
      {3, {0x48, 0x3b, 0x07}},                    /* cmp rax, [rdi] */
      {7, {0x48, 0x81, 0xc0, 1, 0, 0, 0}},        /* add rax, 1 in 7 */
      {5, {0x48, 0x83, 0x44, 0x24, 8}},           /* add into memory */
      {6, {0x48, 0x83, 0x44, 0x24, 8, 1}},        /* and with its 1 */
      {7, {0x48, 0xc7, 0xc0, 1, 0, 0, 0}},        /* mov rax, 1 in 7 */
      {5, {0xb8, 0, 0, 0, 0}},                    /* mov eax, 0 */
      {10, {0x48, 0xb8, 1, 0, 0, 0, 0, 0, 0, 0}}, /* mov rax, 1 in 10 */
      {2, {0x89, 0xf8}},                          /* mov eax, edi */
      {2, {0x33, 0xc7}},                          /* xor eax, edi */
      {3, {0x48, 0x33, 0xc0}},                    /* xor rax, rax */
      {3, {0x48, 0x85, 0xc7}},                    /* test rdi, rax */
      {2, {0xff, 0xe0}},                          /* jmp rax */
      {2, {0xff, 0xd0}},                          /* call rax */
      {2, {0x0f, 0x05}},                          /* syscall */
      {3, {0xc2, 8, 0}},                          /* ret 8 */
      {2, {0xf3, 0xc3}}};                         /* rep ret */
  Decoded d;
  for (unsigned k = 0; k < sizeof refused / sizeof *refused; k++) {
    if (decode(refused[k].code, refused[k].n, &d))
      fprintf(stderr, "form %u\n", k);
    REQUIRE(!decode(refused[k].code, refused[k].n, &d));
  }
}
/* No instruction runs past the bytes there are, and none is known by a longer
   form than it needs: what decodes does so with exactly its own length. */
static void decoder(void) {
  unsigned long known = 0;
  for (unsigned long round = 0; round < 3000000; round++) {
    unsigned char code[16];
    for (unsigned k = 0; k < sizeof code; k += 4)
      put(code + k, seed = seed * UINT64_C(6364136223846793005) + 1, 4),
          put(code + k, seed >> 32, 4);
    if (round % 2)
      code[0] = (unsigned char)(0x40 | (code[0] & 15));
    Decoded d, again;
    unsigned n = decode(code, sizeof code, &d);
    REQUIRE(n <= 15);
    if (!n)
      continue;
    known++;
    for (unsigned k = 0; k < n; k++)
      REQUIRE(!decode(code, k, &again));
    REQUIRE(decode(code, n, &again) == n && again.op == d.op);
  }
  REQUIRE(known > 100000);
}
/* Everything there is to change of one program. */
static void whole_program(const char *text, unsigned into,
                          const unsigned char *op, unsigned count) {
  source = text;
  function = 0;
  Error e = {0};
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  if (!p)
    fprintf(stderr, "E%u %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(p && stream_place(p, into, op, count));
  every_function(p);
  object_file(p, MODE_RESULT);
  if (count || text == programs[0] || text == holding[1] ||
      text == reaching[0] || text == reaching[1] || text == reaching[2])
    object_file(p, MODE_APPLICATION);
  release(p);
}
/* Which of how many parts of the programs to take: all without arguments. */
static unsigned part, parts = 1, counted;
static bool mine(void) {
  /* Every program has random numbers of its own, whatever the parts are. */
  seed = 11 + UINT64_C(1000003) * counted;
  return counted++ % parts == part;
}
int main(int argc, char **argv) {
  if (argc == 3) {
    part = (unsigned)strtoul(argv[1], NULL, 10);
    parts = (unsigned)strtoul(argv[2], NULL, 10);
  }
  if (!parts || part >= parts)
    return 2;
  if (!part) {
    decoder();
    longer();
    magic();
    frames();
    entered();
  }
  for (unsigned k = 0; k < PROGRAMS; k++)
    if (mine())
      whole_program(programs[k], 0, NULL, 0);
#if RUNS_NATIVE
  holds = true;
#endif
  for (unsigned k = 0; k < HOLDING; k++)
    if (mine())
      whole_program(holding[k], 0, NULL, 0);
  for (unsigned k = 0; k < MOVING; k++)
    if (mine())
      whole_program(moving[k].source, moving[k].into, moving[k].op,
                    moving[k].count);
  for (unsigned k = 0; k < REACHING; k++)
    if (mine())
      whole_program(reaching[k], 0, NULL, 0);
  if (getenv("REASONS"))
    for (unsigned k = 0; k < nreasons; k++)
      puts(reasons[k]);
  printf("changes tried: %lu, harmless and accepted: %lu, of them run: %lu\n",
         tried, accepted, ran);
  return 0;
}
