/* Sockets of the language: what std::net makes of every answer that a host can
   give, what a host is asked in which order, when a socket ends, who may use
   one, and the rules of the validator for the nine operations, broken one at a
   time. The host is given by the test and writes down every request, so each
   expectation is written out here. */
#include "../ir_tables.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
static const char *source;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%.1500s\n", __LINE__, #x, source);  \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *text) {
  Error e = {0};
  source = text;
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
/* A network that writes each request as a letter and a place, and gives the
   answers of a list, then success. */
typedef struct {
  NetAnswer say[16];
  unsigned listed, calls;
  size_t used;
  char log[4096];
  bool open[SOCKETS];
  unsigned opened, closed;
  uint64_t time, last; /* the endpoint or deadline of the last request */
  size_t n;            /* and how much it was for */
  unsigned char sent[64];
  unsigned char ready[8]; /* what a wait finds and 1 more, or 0 for all of it */
} Desk;
static NetAnswer next(Desk *d, char what, unsigned place, uint64_t count) {
  REQUIRE(place < SOCKETS && d->used + 8 < sizeof d->log);
  d->used += (size_t)snprintf(d->log + d->used, sizeof d->log - d->used,
                              "%c%u ", what, place);
  const unsigned call = d->calls++;
  return call < d->listed ? d->say[call] : (NetAnswer){NET_OK, count};
}
static void taken(Desk *d, unsigned place) {
  REQUIRE(!d->open[place]);
  d->open[place] = true;
  d->opened++;
}
static uint64_t desk_now(void *context) {
  Desk *d = context;
  return d->time += 1000;
}
static NetAnswer desk_listen(void *context, unsigned place, uint64_t endpoint) {
  Desk *d = context;
  d->last = endpoint;
  const NetAnswer said = next(d, 'l', place, 4000);
  if (said.outcome == NET_OK)
    taken(d, place);
  return said;
}
static NetAnswer desk_connect(void *context, unsigned place, uint64_t endpoint,
                              bool begun) {
  Desk *d = context;
  d->last = endpoint;
  const NetAnswer said = next(d, begun ? 'C' : 'c', place, 0);
  REQUIRE(d->open[place] == begun);
  const bool there = said.outcome == NET_OK || said.outcome == NET_AGAIN;
  if (there && !begun)
    taken(d, place);
  if (!there && begun) {
    d->open[place] = false;
    d->closed++;
  }
  return said;
}
static NetAnswer desk_accept(void *context, unsigned listener, unsigned place) {
  Desk *d = context;
  REQUIRE(listener < SOCKETS && d->open[listener]);
  const NetAnswer said = next(d, 'a', place, 0);
  if (said.outcome == NET_OK)
    taken(d, place);
  return said;
}
static NetAnswer desk_receive(void *context, unsigned place, unsigned char *to,
                              size_t n) {
  Desk *d = context;
  REQUIRE(place < SOCKETS && d->open[place] && n);
  d->n = n;
  const NetAnswer said = next(d, 'r', place, n);
  for (uint64_t k = 0; said.outcome == NET_OK && k < said.count && k < n; k++)
    to[k] = (unsigned char)('a' + k);
  return said;
}
static NetAnswer desk_send(void *context, unsigned place,
                           const unsigned char *from, size_t n) {
  Desk *d = context;
  REQUIRE(place < SOCKETS && d->open[place] && n);
  d->n = n;
  memcpy(d->sent, from, n < sizeof d->sent ? n : sizeof d->sent);
  return next(d, 's', place, n);
}
/* What is ready is what the desk says, or all that is wanted of the first so
   many. The log has the first place. */
static NetAnswer desk_wait(void *context, NetAsk *asked, unsigned n,
                           uint64_t deadline) {
  Desk *d = context;
  REQUIRE(n && n <= SOCKETS);
  for (unsigned k = 0; k < n; k++)
    REQUIRE(asked[k].place < SOCKETS && d->open[asked[k].place] &&
            asked[k].wants && asked[k].wants < 4 && !asked[k].ready);
  d->last = deadline;
  d->n = n;
  const NetAnswer said = next(d, asked->wants == NET_TO_SEND ? 'o' : 'i',
                              asked->place, d->listed ? 1 : n);
  for (unsigned k = 0; k < n; k++)
    asked[k].ready = d->ready[k]              ? d->ready[k] - 1
                     : said.outcome == NET_OK ? asked[k].wants
                                              : 0;
  return said;
}
static NetAnswer desk_close(void *context, unsigned place) {
  Desk *d = context;
  REQUIRE(place < SOCKETS && d->open[place]);
  d->open[place] = false;
  d->closed++;
  return next(d, 'x', place, 0);
}
static Net desk_net(Desk *d) {
  return (Net){d,           desk_now,     desk_listen, desk_connect,
               desk_accept, desk_receive, desk_send,   desk_wait,
               desk_close};
}
typedef struct {
  bool ok;
  uint64_t value;
  Error error;
} Ran;
/* Whatever a program does, nothing that it opened is open after it. */
static Ran run(const char *text, Desk *d) {
  Program *p = build(text);
  const Net net = desk_net(d);
  const Grants grants = {NULL, NULL, NULL, 0, &net, NULL};
  Ran r = {0};
  r.ok = evaluate_granted(p, &grants, &r.value, &r.error);
  release(p);
  REQUIRE(d->opened == d->closed);
  return r;
}
#define NUMBER "fn n(r:net::Result){cast(u64,cast(u8,r.status))*100000+r.count}"
/* Any answer to a request, and what becomes of it. Before the one of interest
   there is a listener or a connection, whose answer is the first of the list.
 */
static void answers(void) {
  enum { OK, TROUBLE, WAITS, BAD = NET_FAILED * 100000 };
  static const struct {
    const char *text;
    bool before;          /* a socket is opened first */
    uint64_t least, most; /* the counts that go with success */
    bool leaves;          /* and success leaves another */
  } ways[] = {{"net::listen(s,1u32,80u16)", false, 1, 65535, true},
              {"net::connect(s,1u32,80u16)", false, 0, 0, true},
              {"net::accept(t,s)", true, 0, 0, true},
              {"net::receive(t,b)", true, 0, 4, false},
              {"net::send(t,b)", true, 0, 4, false},
              {"net::readable(t,5)", true, 1, 1, false},
              {"net::writable(t,5)", true, 1, 1, false},
              {"net::close(t)", true, 0, 0, false}};
  static const uint64_t counts[] = {0,
                                    1,
                                    4,
                                    5,
                                    65535,
                                    65536,
                                    UINT32_MAX,
                                    UINT64_C(1) << 32,
                                    (UINT64_C(1) << 32) + 1,
                                    UINT64_MAX};
  for (unsigned w = 0; w < sizeof ways / sizeof *ways; w++) {
    char text[600];
    snprintf(text, sizeof text,
             "import std::net " NUMBER "fn main(){let mut b=array(u8,4) "
             "let mut s=net::socket() let mut t=net::socket() "
             "%s let r=%s n(r)}",
             ways[w].before ? "let q=net::connect(t,1u32,2u16)" : "",
             ways[w].text);
    for (unsigned what = 0; what < 14; what++)
      for (unsigned c = 0; c < sizeof counts / sizeof *counts; c++) {
        /* Beyond the known outcomes, those that only the lower byte makes one.
         */
        const unsigned outcome = what == 11   ? 255
                                 : what == 12 ? 256
                                 : what == 13 ? 257
                                              : what;
        Desk d = {.listed = ways[w].before + 1u};
        d.say[ways[w].before] = (NetAnswer){(NetOutcome)outcome, counts[c]};
        /* A host that says NET_OK opens, however wrong the count is. */
        const Ran r = run(text, &d);
        uint64_t expected = BAD;
        if (outcome == NET_OK) {
          if (counts[c] >= ways[w].least && counts[c] <= ways[w].most)
            expected = w == 5 || w == 6 ? 0 : counts[c];
          if (w == 3 && !counts[c]) /* the library names the end */
            expected = 11 * 100000;
        } else if (outcome <= NET_FAILED && !counts[c] && w != 7) {
          expected = outcome * UINT64_C(100000);
        }
        if (r.value != expected)
          fprintf(stderr, "%u says %u, %" PRIu64 ": %" PRIu64 "\n", w, outcome,
                  counts[c], r.value);
        REQUIRE(r.ok && r.value == expected);
      }
  }
}
/* Programs with the requests that they make, in order. */
static void lifetimes(void) {
#define HEAD "import std::net struct P{a:u64,s:own u8[]}"
#define UP(s) "let l_" #s "=net::listen(" #s ",0,1u16) "
#define NEW(s) "let mut " #s "=net::socket() " UP(s)
  static const struct {
    const char *text, *log;
    unsigned trap;
  } cases[] = {
      {HEAD "fn main(){" NEW(a) "0}", "l0 x0 ", 0},
      /* The last declared buffer goes first. */
      {HEAD "fn main(){" NEW(a) NEW(b) NEW(c) "0}", "l0 l1 l2 x2 x1 x0 ", 0},
      /* What is closed is closed once, and its place is used again. */
      {HEAD "fn main(){" NEW(a) "let x=net::close(a) let y=net::close(a) "
                                "cast(u64,cast(u8,y.status))}",
       "l0 x0 ", 0},
      {HEAD "fn main(){" NEW(a) "let x=net::close(a) " NEW(
           b) "let y=net::listen(a,0,2u16) 0}",
       "l0 x0 l0 l1 x0 x1 ", 0},
      /* A cell that has one keeps it. */
      {HEAD "fn main(){" NEW(a) "let x=net::listen(a,0,2u16) "
                                "let y=net::connect(a,0,2u16) 0}",
       "l0 x0 ", 0},
      /* The end of a block and of a function. */
      {HEAD "fn main(){if true{" NEW(a) "} " NEW(b) "0}", "l0 x0 l0 x0 ", 0},
      {HEAD "fn f(){" NEW(a) "0} fn main(){f()+f()}", "l0 x0 l0 x0 ", 0},
      {HEAD "fn g(){" NEW(b) "0} fn f(){" NEW(a) "g()} "
                                                 "fn main(){f()}",
       "l0 l1 x1 x0 ", 0},
      {HEAD "fn main(){let mut i=0 while i<3{" NEW(a) "i=i+1} 0}",
       "l0 x0 l0 x0 l0 x0 ", 0},
      /* A socket goes with its buffer. */
      {HEAD "fn f(){" NEW(a) "move(a)} fn main(){let s=f() " NEW(b) "len(s)}",
       "l0 l1 x1 x0 ", 0},
      {HEAD
       "fn f(s:own u8[]){0} fn main(){" NEW(a) "let x=f(move(a)) " NEW(b) "0}",
       "l0 x0 l0 x0 ", 0},
      {HEAD "fn main(){" NEW(a) "let p=P{a:1,s:move(a)} " NEW(b) "p.a}",
       "l0 l1 x1 x0 ", 0},
      {HEAD "fn main(){let mut p=P{a:1,s:net::socket()} "
            "let x=net::listen(p.s,0,1u16) p.s=net::socket() "
            "let y=net::listen(p.s,0,1u16) 0}",
       "l0 x0 l0 x0 ", 0},
      /* A new value of a variable ends the old one after it is there. */
      {HEAD "fn f(){" NEW(a) "move(a)} fn main(){let mut s=f() s=f() 0}",
       "l0 l1 x0 x1 ", 0},
      {HEAD "fn main(){" NEW(a) "a=own(u8,1) let x=net::close(a) "
                                "cast(u64,cast(u8,x.status))}",
       "l0 x0 ", 0},
      /* A buffer of a region ends with it, newest first. */
      {HEAD "fn main(){region{let mut a=alloc(u8,1) " UP(
           a) "let mut b=alloc(u8,1) " UP(b) "} " NEW(c) "0}",
       "l0 l1 x1 x0 l0 x0 ", 0},
      {HEAD "fn main(){region{let mut a=alloc(u8,1) " UP(
           a) "region{let mut b=alloc(u8,1) " UP(b) "return 0}}}",
       "l0 l1 x1 x0 ", 0},
      /* A trap closes everything. */
      {HEAD "fn main(){" NEW(a) NEW(b) "let z=len(a)-1 1/z}", "l0 l1 x1 x0 ",
       402},
      {HEAD "fn f(z:u64){" NEW(b) "1/z} fn main(){" NEW(
           a) "region{"
              "let mut c=alloc(u8,2) " UP(c) "return f(len(a)-1)}}",
       "l0 l1 l2 x2 x1 x0 ", 402},
      /* Every socket of a buffer goes with it, in the order of the places. */
      {HEAD "fn main(){let mut p=own(u8,4) let a=net::listen(p[2..],0,1u16) "
            "let b=net::listen(p[..1],0,1u16) let c=net::listen(p[3..],0,1u16) "
            "let d=net::close(p[..1]) " NEW(s) "0}",
       "l0 l1 l2 x1 l1 x1 x0 x2 ", 0},
      {HEAD "fn main(){region{let mut p=alloc(u8,2) let mut q=alloc(u8,2) "
            "let a=net::listen(p[1..],0,1u16) let b=net::listen(q,0,1u16) "
            "let c=net::listen(q[1..],0,1u16) let d=net::listen(p,0,1u16)} 0}",
       "l0 l1 l2 l3 x1 x2 x0 x3 ", 0},
      /* A connection that is under way is a socket too. */
      {HEAD
       "fn main(){" NEW(a) "let mut c=net::socket() "
                           "let x=net::accept(a,c) let y=net::accept(a,c) 0}",
       "l0 a1 x1 x0 ", 0}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    Desk d = {0};
    const Ran r = run(cases[k].text, &d);
    /* Which of the buffers that a trap leaves goes first is not said. */
    if (!cases[k].trap && strcmp(d.log, cases[k].log))
      fprintf(stderr, "case %u: %s\n", k, d.log);
    REQUIRE(r.ok == !cases[k].trap && (r.ok || r.error.code == cases[k].trap));
    REQUIRE(strlen(d.log) == strlen(cases[k].log));
    REQUIRE(cases[k].trap || !strcmp(d.log, cases[k].log));
  }
}
/* Which buffers can hold one, and how many sockets there are. */
static void limits(void) {
  static const struct {
    const char *cell;
    unsigned status;
  } cells[] = {
      {"let mut b=own(u8,1) let c=net::listen(b,0,1u16)", 0},
      {"let mut b=own(u8,1024) let c=net::listen(b,0,1u16)", 0},
      {"let mut b=own(u8,1025) let c=net::listen(b,0,1u16)", 10},
      {"let mut b=own(u8,0) let c=net::listen(b,0,1u16)", 10},
      {"let mut b=own(u8,9) let c=net::listen(b[..1],0,1u16)", 0},
      {"let mut b=own(u8,9) let c=net::listen(b[..0],0,1u16)", 10},
      {"let mut b=own(u8,9) let c=net::listen(b[1..],0,1u16)", 0},
      {"let mut b=own(u8,1024) let c=net::listen(b[1023..],0,1u16)", 0},
      {"let mut b=own(u8,1025) let c=net::listen(b[1024..],0,1u16)", 10},
      {"let mut b=own(u8,9) let l=net::listen(b[1..],0,1u16) "
       "let c=net::listen(b[1..2],0,1u16)",
       9},
      {"let mut b=own(u8,9) let l=net::listen(b[1..],0,1u16) "
       "let c=net::close(b)",
       8},
      {"let mut b=own(u8,9) let l=net::listen(b[1..],0,1u16) "
       "let c=net::accept(b[1..2],b[2..])",
       0},
      {"let mut b=own(u8,9) let c=net::wait(b,0)", 8},
      {"let mut b=own(u8,9) b[1]=4 let l=net::listen(b[1..],0,1u16) "
       "let c=net::wait(b,0)",
       8},
      {"let mut b=own(u8,9) b[1]=1 let l=net::listen(b[1..],0,1u16) "
       "let c=net::wait(b[2..],0)",
       8},
      {"let mut b=own(u8,9) b[1]=1 let l=net::listen(b[1..],0,1u16) "
       "let c=net::wait(b[..1],0)",
       8},
      {"let mut b=own(u8,9) b[1]=1 let l=net::listen(b[1..],0,1u16) "
       "let c=net::wait(b[..2],0)",
       0},
      {"let mut b=own(u8,9) b[1]=1 let l=net::listen(b[1..],0,1u16) "
       "let c=net::wait(b[1..1],0)",
       10},
      {"let mut b=own(u8,1025) let c=net::wait(b,0)", 10},
      {"let mut b=array(u8,9) let c=net::wait(b,0)", 10},
      {"let mut b=own(u8,9) let c=net::listen(b[9..],0,1u16)", 10},
      {"let mut b=array(u8,9) let c=net::listen(b,0,1u16)", 10},
      {"let mut b=own(u8,9) let c=net::connect(b[1..],0,1u16)", 0},
      {"let mut b=own(u8,9) let c=net::close(b[1..])", 8},
      {"let mut b=own(u8,9) let c=net::close(b)", 8},
      {"let mut b=own(u8,9) let c=net::readable(b,0)", 8},
      {"let mut b=own(u8,9) let c=net::writable(b[1..],0)", 8},
      {"let mut b=own(u8,9) let c=net::send(b,b)", 8},
      {"let mut b=own(u8,9) let c=net::send(b,b[..0])", 8},
      {"let mut b=own(u8,9) let c=net::send(b[..0],b)", 10},
      {"let mut a=own(u8,1) let mut b=own(u8,9) "
       "let c=net::receive(a,b)",
       8},
      /* The listener is looked at first, then the new cell. */
      {"let mut a=own(u8,1) let mut b=own(u8,0) "
       "let c=net::accept(a,b)",
       8},
      {"let mut a=own(u8,1) let mut b=own(u8,0) "
       "let l=net::listen(a,0,1u16) let c=net::accept(a,b)",
       10},
      {"let mut a=own(u8,1) let mut b=own(u8,1) "
       "let l=net::listen(a,0,1u16) let m=net::listen(b,0,1u16) "
       "let c=net::accept(a,b)",
       9}};
  char text[1200];
  for (unsigned k = 0; k < sizeof cells / sizeof *cells; k++) {
    Desk d = {0};
    snprintf(text, sizeof text,
             "import std::net fn main(){%s cast(u64,cast(u8,c.status))}",
             cells[k].cell);
    const Ran r = run(text, &d);
    if (r.value != cells[k].status)
      fprintf(stderr, "cell %u: %" PRIu64 "\n", k, r.value);
    REQUIRE(r.ok && r.value == cells[k].status);
  }
  /* The buffers of a region, each with a socket. The last request of all may
     find no place, and after the region every place is free again. */
  for (unsigned n = SOCKETS - 1; n <= SOCKETS + 1; n++)
    for (unsigned way = 0; way < 3; way++) {
      static const char *const last[] = {"net::listen(s,0,1u16)",
                                         "net::connect(s,0,1u16)",
                                         "net::accept(l,s)"};
      snprintf(text, sizeof text,
               "import std::net fn f(l:u8[],n:u64)->u64{region{let mut i=0 "
               "while i<n{let mut b=alloc(u8,1) let r=net::listen(b,0,1u16) "
               "if r.status!=net::Status::Ok{return 98} i=i+1} "
               "let mut s=alloc(u8,3) let r=%s "
               "return cast(u64,cast(u8,r.status))}} "
               "fn main(){let mut a=net::socket() let l=net::listen(a,0,1u16) "
               "let x=f(a,%u) let y=f(a,%u) if y!=0{return 99} x}",
               last[way], n - 2, SOCKETS - 2);
      Desk d = {0};
      const Ran r = run(text, &d);
      REQUIRE(r.ok && r.value == (n > SOCKETS ? 6 : 0));
    }
}
/* What the host is given: the endpoint, the deadline and the bytes. */
static void requests(void) {
  Desk d = {0};
  Ran r = run("import std::net fn main(){let mut s=net::socket() "
              "net::listen(s,net::address(127,1,2,3),65535u16).count}",
              &d);
  REQUIRE(r.ok && r.value == 4000 && d.last == UINT64_C(0x7f010203ffff));
  d = (Desk){0};
  r = run("import std::net fn main(){let mut s=net::socket() "
          "let c=net::connect(s,0xffffffff,0u16) c.count}",
          &d);
  REQUIRE(r.ok && !r.value && d.last == UINT64_C(0xffffffff0000));
  d = (Desk){0};
  r = run("import std::net fn main(){let mut s=net::socket() "
          "let c=net::connect(s,1,1u16) let b=b\"hello\" "
          "net::send(s,b[1..]).count}",
          &d);
  REQUIRE(r.ok && r.value == 4 && d.n == 4 && !memcmp(d.sent, "ello", 4));
  d = (Desk){0};
  r = run("import std::net fn main(){let mut s=net::socket() "
          "let c=net::connect(s,1,1u16) let mut b=[9u8,9u8,9u8] "
          "let g=net::receive(s,b[1..]) "
          "(cast(u64,b[0])*1000+cast(u64,b[1]))*1000+cast(u64,b[2])}",
          &d);
  REQUIRE(r.ok && r.value == 9097098 && d.n == 2);
  /* Nothing is asked for nothing, but the socket has to be there. */
  d = (Desk){0};
  r = run("import std::net fn main(){let mut s=net::socket() "
          "let c=net::connect(s,1,1u16) let mut b=array(u8,1) "
          "let x=net::receive(s,b[..0]) let y=net::send(s,b[..0]) "
          "cast(u64,cast(u8,x.status))*100+cast(u64,cast(u8,y.status))}",
          &d);
  REQUIRE(r.ok && !r.value && !strcmp(d.log, "c0 x0 "));
  /* A deadline does not wrap. */
  static const struct {
    const char *milliseconds;
    uint64_t at; /* after a clock of 1000 */
  } dead[] = {{"0", 1000},
              {"1", 1001000},
              {"18446744073708", UINT64_C(18446744073708001000)},
              {"18446744073709", UINT64_C(18446744073709001000)},
              {"18446744073710", UINT64_MAX},
              {"18446744073709551615", UINT64_MAX}};
  for (unsigned k = 0; k < sizeof dead / sizeof *dead; k++) {
    char text[120];
    snprintf(text, sizeof text, "import std::net fn main(){net::deadline(%s)}",
             dead[k].milliseconds);
    d = (Desk){0};
    r = run(text, &d);
    REQUIRE(r.ok && r.value == dead[k].at);
  }
}
/* The functions that wait, under answers that are listed. */
static void waiting(void) {
#define OPEN "let mut s=net::socket() let o=net::connect(s,1u32,1u16) "
#define A                                                                      \
  { NET_AGAIN, 0 }
#define Y                                                                      \
  { NET_OK, 0 }
#define W                                                                      \
  { NET_OK, 1 }
#define E                                                                      \
  { NET_EXPIRED, 0 }
  static const struct {
    const char *text;
    NetAnswer say[8];
    unsigned listed;
    uint64_t value;
    const char *log;
  } cases[] = {{"let mut s=net::socket() net::connect_until(s,1u32,1u16,7)",
                {Y},
                1,
                0,
                "c0 x0 "},
               {"let mut s=net::socket() net::connect_until(s,1u32,1u16,7)",
                {A, W, A, W, Y},
                5,
                0,
                "c0 o0 C0 o0 C0 x0 "},
               {"let mut s=net::socket() net::connect_until(s,1u32,1u16,7)",
                {A, W, {NET_REFUSED, 0}},
                3,
                400000,
                "c0 o0 C0 "},
               /* A connection that is given up leaves nothing. */
               {"let mut s=net::socket() net::connect_until(s,1u32,1u16,7)",
                {A, E},
                2,
                300000,
                "c0 o0 x0 "},
               {OPEN "let mut t=net::socket() net::accept_until(s,t,7)",
                {Y, A, W, Y},
                4,
                0,
                "c0 a1 i0 a1 x1 x0 "},
               {OPEN "let mut t=net::socket() net::accept_until(s,t,7)",
                {Y, A, E},
                3,
                300000,
                "c0 a1 i0 x0 "},
               {OPEN "let mut b=array(u8,4) net::receive_until(s,b,7)",
                {Y, A, W, {NET_OK, 3}},
                4,
                3,
                "c0 r0 i0 r0 x0 "},
               {OPEN "let mut b=array(u8,4) net::receive_until(s,b,7)",
                {Y, A, W, Y},
                4,
                1100000,
                "c0 r0 i0 r0 x0 "},
               {OPEN "let mut b=array(u8,4) net::receive_until(s,b,7)",
                {Y, A, E},
                3,
                300000,
                "c0 r0 i0 x0 "},
               {OPEN "let mut b=array(u8,4) net::receive_until(s,b,7)",
                {Y, {NET_CLOSED, 0}},
                2,
                200000,
                "c0 r0 x0 "},
               {OPEN "net::send_until(s,b\"abcdef\",7)",
                {Y, {NET_OK, 2}, A, W, {NET_OK, 4}},
                5,
                6,
                "c0 s0 s0 o0 s0 x0 "},
               {OPEN "net::send_until(s,b\"abcdef\",7)",
                {Y, {NET_OK, 2}, A, E},
                4,
                300002,
                "c0 s0 s0 o0 x0 "},
               {OPEN "net::send_until(s,b\"abcdef\",7)",
                {Y, {NET_OK, 2}, {NET_CLOSED, 0}},
                3,
                200002,
                "c0 s0 s0 x0 "},
               /* A host that takes nothing and says so forever ends it. */
               {OPEN "net::send_until(s,b\"abcdef\",7)",
                {Y, {NET_OK, 2}, Y},
                3,
                700002,
                "c0 s0 s0 x0 "},
               {OPEN "net::send_until(s,b\"\",7)", {Y}, 1, 0, "c0 x0 "}};
#undef A
#undef Y
#undef W
#undef E
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    char text[600];
    const char *call = strstr(cases[k].text, "net::accept_until");
    const char *const names[] = {"net::connect_until", "net::receive_until",
                                 "net::send_until"};
    for (unsigned j = 0; j < 3 && !call; j++)
      call = strstr(cases[k].text, names[j]);
    snprintf(text, sizeof text,
             "import std::net " NUMBER "fn main(){%.*sn(%s)}",
             (int)(call - cases[k].text), cases[k].text, call);
    Desk d = {.listed = cases[k].listed};
    memcpy(d.say, cases[k].say, sizeof cases[k].say);
    const Ran r = run(text, &d);
    if (r.value != cases[k].value || strcmp(d.log, cases[k].log))
      fprintf(stderr, "case %u: %" PRIu64 " %s\n", k, r.value, d.log);
    REQUIRE(r.ok && r.value == cases[k].value && !strcmp(d.log, cases[k].log));
    REQUIRE(!strpbrk(d.log, "io") || d.last == 7 || strchr(d.log, 'C'));
  }
}
/* A wait for several, and hosts that say what cannot be. */
static void pools(void) {
  static const struct {
    unsigned asks[3];
    unsigned char ready[3]; /* as the desk has it */
    NetAnswer say;
    uint64_t value;
    const char *log;
  } cases[] = {
      {{1, 2, 3}, {0}, {NET_OK, 3}, 3123, "i0 "},
      {{1, 2, 3}, {1, 0, 2}, {NET_OK, 2}, 2021, "i0 "},
      {{0, 2, 0}, {0}, {NET_OK, 1}, 1020, "o1 "},
      {{4, 7, 9}, {0}, {NET_OK, 2}, 2431, "i1 "},
      {{1, 2, 3}, {1, 1, 1}, {NET_EXPIRED, 0}, 300000, "i0 "},
      {{4, 4, 3}, {1}, {NET_EXPIRED, 0}, 300440, "i2 "},
      /* After a failure the cells are as they were. */
      {{1, 2, 3}, {1, 1, 1}, {NET_FAILED, 0}, 700123, "i0 "},
      {{1, 2, 3}, {0}, {NET_AGAIN, 0}, 100123, "i0 "},
      /* What was not wanted, another number, nothing at all, and too much. */
      {{1, 2, 3}, {3, 1, 1}, {NET_OK, 1}, 700123, "i0 "},
      {{1, 2, 3}, {2, 1, 1}, {NET_OK, 2}, 700123, "i0 "},
      {{1, 2, 3}, {1, 1, 1}, {NET_OK, 0}, 700123, "i0 "},
      {{1, 2, 3}, {5, 1, 1}, {NET_OK, 1}, 700123, "i0 "},
      {{1, 2, 3}, {2, 1, 1}, {NET_EXPIRED, 0}, 700123, "i0 "},
      {{1, 2, 3}, {1, 1, 1}, {NET_EXPIRED, 1}, 700123, "i0 "},
      {{1, 2, 3}, {1, 1, 1}, {(NetOutcome)11, 0}, 700123, "i0 "}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    char text[600], log[60];
    snprintf(text, sizeof text,
             "import std::net " NUMBER "fn main(){let mut p=own(u8,4) "
             "p[0]=%uu8 p[1]=%uu8 p[2]=%uu8 p[3]=3 "
             "let a=net::connect(p,1,1u16) let b=net::connect(p[1..],1,1u16) "
             "let c=net::connect(p[2..],1,1u16) let r=n(net::wait(p,7)) "
             "if p[3]!=3{return 1} r%s+cast(u64,p[0])*100+"
             "cast(u64,p[1])*10+cast(u64,p[2])}",
             cases[k].asks[0], cases[k].asks[1], cases[k].asks[2],
             cases[k].say.outcome == NET_OK && cases[k].value < 100000 ? "*1000"
                                                                       : "");
    Desk d = {.listed = 4, .say = {{NET_OK, 0}, {NET_OK, 0}, {NET_OK, 0}}};
    d.say[3] = cases[k].say;
    memcpy(d.ready, cases[k].ready, sizeof cases[k].ready);
    snprintf(log, sizeof log, "c0 c1 c2 %sx0 x1 x2 ", cases[k].log);
    const Ran r = run(text, &d);
    if (r.value != cases[k].value)
      fprintf(stderr, "case %u: %" PRIu64 " %s\n", k, r.value, d.log);
    REQUIRE(r.ok && r.value == cases[k].value && !strcmp(d.log, log));
    REQUIRE(d.last == 7);
  }
}
/* Only a program that has sockets or the clock needs permission, for all of
   them at once, and what it can reach is told apart. */
static void permission(void) {
  static const struct {
    const char *text;
    bool net, clock, listens, connects;
  } cases[] = {{"fn main(){7}", false, false, false, false},
               {"import std::http fn main(){7}", false, false, false, false},
               {"import std::net fn main(){7}", true, false, false, false},
               {"import std::net fn main(){let t=net::now() 7}", true, true,
                false, false},
               {"import std::net fn main(){let mut s=net::socket() "
                "let r=net::listen(s,0,0u16) 7}",
                true, false, true, false},
               {"import std::net fn main(){let mut s=net::socket() "
                "let r=net::connect_until(s,0,0u16,0) 7}",
                true, false, false, true}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    Program *p = build(cases[k].text);
    REQUIRE(uses_network(p) == cases[k].net);
    for (unsigned e = EFFECT_CLOCK; e <= EFFECT_CONNECT; e++)
      REQUIRE(uses_effect(p, (Effect)e) == cases[k].net);
    for (unsigned e = EFFECT_ARGUMENTS; e <= EFFECT_CREATE_FILE; e++)
      REQUIRE(!uses_effect(p, (Effect)e));
    REQUIRE(!uses_streams(p));
    REQUIRE(reaches_effect(p, EFFECT_CLOCK) == cases[k].clock);
    REQUIRE(reaches_effect(p, EFFECT_LISTEN) == cases[k].listens);
    REQUIRE(reaches_effect(p, EFFECT_CONNECT) == cases[k].connects);
    Desk d = {0};
    const Net net = desk_net(&d);
    const Files files = {NULL, NULL, NULL}; /* never asked */
    const Host streams = {NULL, NULL, NULL};
    uint64_t v = 0;
    Error e;
    REQUIRE(evaluate(p, &v, &e) == !cases[k].net);
    REQUIRE(!cases[k].net || e.code == 17);
    REQUIRE(evaluate_with(p, &streams, &v, &e) == !cases[k].net);
    REQUIRE(!cases[k].net || e.code == 17);
    const Grants less = {&streams, &files, NULL, 0, NULL, NULL},
                 more = {NULL, NULL, NULL, 0, &net, NULL};
    REQUIRE(evaluate_granted(p, &less, &v, &e) == !cases[k].net);
    REQUIRE(!cases[k].net || e.code == 17);
    REQUIRE(!d.calls && !d.time);
    REQUIRE(evaluate_granted(p, &more, &v, &e) && v == 7);
    release(p);
  }
  /* A program of files and sockets needs both. */
  Program *p = build("import std::net import std::fs fn main(){7}");
  Desk d = {0};
  const Net net = desk_net(&d);
  const Files files = {NULL, NULL, NULL};
  uint64_t v = 0;
  Error e;
  for (unsigned set = 0; set < 4; set++) {
    const Grants grants = {NULL, set & 1 ? &files : NULL, NULL, 0,
                           set & 2 ? &net : NULL, NULL};
    REQUIRE(evaluate_granted(p, &grants, &v, &e) == (set == 3));
    REQUIRE(set == 3 || e.code == (set & 1 ? 17 : 16));
  }
  release(p);
}
/* The cost is of what is offered, paid before the host is asked. */
static uint64_t least_fuel(const char *text) {
  Program *p = build(text);
  uint64_t least = 0;
  for (;; least++) {
    Desk d = {.listed = 2, .say = {{NET_OK, 0}, {NET_CLOSED, 0}}};
    const Net net = desk_net(&d);
    const Grants grants = {NULL, NULL, NULL, 0, &net, NULL};
    Run limited = {.fuel = least, .grants = &grants};
    uint64_t v;
    Error e;
    const bool ends = evaluate_run(p, &limited, &v, &e);
    REQUIRE(d.opened == d.closed);
    if (ends)
      break;
    REQUIRE(e.code == 3 && least < 1000);
    REQUIRE(!strpbrk(d.log, "rs") || limited.fuel >= 13);
  }
  release(p);
  return least;
}
static void fuel(void) {
  static const char *const ways[] = {"receive(s,", "send(s,", "wait("};
  static const unsigned size[] = {0, 1, 8, 9, 16, 17, 100},
                        units[] = {0, 1, 1, 2, 2, 3, 13};
  for (unsigned w = 0; w < 3; w++) {
    uint64_t rest = 0;
    for (unsigned k = 0; k < 7; k++) {
      char text[300];
      snprintf(text, sizeof text,
               "import std::net fn main(){let mut b=array(u8,100) " OPEN
               "net::%sb[..%u]%s).count}",
               ways[w], size[k], w == 2 ? ",0" : "");
      const uint64_t all = least_fuel(text);
      if (!k) /* which takes another way through the library */
        continue;
      if (k == 1)
        rest = all - 1;
      REQUIRE(all == rest + units[k]);
    }
  }
}
static void naming(void) {
  static const struct {
    const char *text;
    unsigned code;
  } bad[] = {
      {"import std::nets fn main(){0}", 234},
      {"import std::net import std::net fn main(){0}", 236},
      {"import std::net fn main(){net::missing()}", 205},
      {"import std::net fn main(){net::endpoint(1u32,1u16)}", 231},
      {"fn main(){host_clock()}", 205},
      {"import std::net fn main(){host_clock()}", 205},
      {"import std::net fn main(){let mut b=own(u8,1) host_close(b)}", 205},
      {"import std::net fn main(){let mut b=own(u8,1) host_listen(1,b)}", 205},
      {"import std::http fn main(){http::is_token(65u8)}", 231},
      /* A cell that may not be changed, one of another type, and one that is
         under what is received or accepted into. */
      {"import std::net fn main(){let b=own(u8,1) "
       "net::listen(b,0,0u16).count}",
       225},
      {"import std::net fn main(){let b=own(u8,1) net::close(b).count}", 225},
      {"import std::net fn main(){let mut b=own(i8,1) net::close(b).count}",
       208},
      {"import std::net fn main(){let mut b=own(u8,2) "
       "net::receive(b,b).count}",
       223},
      {"import std::net fn main(){let mut b=own(u8,2) "
       "net::receive(b[..1],b[..]).count}",
       223},
      {"import std::net fn main(){let mut b=own(u8,2) net::accept(b,b).count}",
       223},
      /* A socket that was moved is no more. */
      {"import std::net fn main(){let mut b=net::socket() let c=move(b) "
       "net::close(b).count}",
       226}};
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
    Error e = {0};
    source = bad[k].text;
    Program *p = compile((const unsigned char *)source, strlen(source), &e);
    if (p || e.code != bad[k].code)
      fprintf(stderr, "E%u %u %u, not E%u\n", e.code, e.at.start, e.at.end,
              bad[k].code);
    REQUIRE(!p && e.code == bad[k].code);
  }
  Desk d = {0};
  const Ran r = run("fn host_clock(){3} fn main(){host_clock()}", &d);
  REQUIRE(r.ok && r.value == 3);
}
/* One field of an instruction that was right. */
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, &p->ir);                                                      \
    bad->field = (val);                                                        \
    if (check_ir(bad) != IR_INVALID) {                                         \
      fprintf(stderr, "accepted mutation at line %d, op %u\n", __LINE__,       \
              p->ir.ins[j].op);                                                \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void rules(void) {
  /* Nine lengths, which become the operations. */
  static const char text[] =
      "fn f(v:u8[],m:mut u8[],w:mut u16[],o:own u8[],n:u64,s:mut i8[],"
      "k:u32,q:mut u8[])->u64{"
      "let x=array(u8,4) let t=v[0..1] let a=len(m) let b=len(m) let c=len(m) "
      "let d=len(v) let e=len(v) let g=len(m) let h=len(m) let i=len(v) "
      "let j=len(m) let y=len(m) a+b+c+d+e+g+h+i+j+y+n}"
      "fn main()->u64{let mut m=array(u8,2) let mut w=array(u16,2) "
      "let mut s=array(i8,2) let mut q=array(u8,2) "
      "f(b\"abc\",m,w,own(u8,3),5,s,1u32,q)}";
  Program *p = build(text), *spare = calloc(1, sizeof *spare);
  REQUIRE(spare);
  IR *bad = &spare->ir;
  enum { V, M, W, O, N, S, K, Q, NONE = 0 };
  static const struct {
    unsigned char op, n, from, to;
    bool number, lent; /* the first operand is a number, the last a loan */
  } form[] = {{CLOCK, 0, NONE, NONE, false, false},
              {NET_LISTEN, 2, N, M, true, true},
              {NET_CONNECT, 2, N, M, true, true},
              {NET_WAIT, 2, N, M, true, true},
              {NET_READABLE, 2, N, V, true, false},
              {NET_WRITABLE, 2, N, V, true, false},
              {NET_ACCEPT, 2, V, M, false, true},
              {NET_RECEIVE, 2, V, M, false, true},
              {NET_SEND, 2, V, Q, false, false},
              {NET_CLOSE, 1, M, NONE, false, true}};
  enum { FORMS = sizeof form / sizeof *form };
  unsigned at[FORMS] = {0}, found = 0, array = 0, window = 0;
  for (unsigned r = 0; r < p->ir.f[0].end; r++) {
    Inst *i = &p->ir.ins[r];
    if (i->op == ARRAY)
      array = r;
    if (i->op == SLICE)
      window = r;
    if (i->op == LEN && i->arg[0] <= Q && window) {
      REQUIRE(found < FORMS);
      i->op = form[found].op;
      i->n = form[found].n;
      i->arg[0] = form[found].from;
      i->arg[1] = form[found].to;
      at[found++] = r;
    }
  }
  REQUIRE(found == FORMS && array && check_ir(&p->ir) == IR_VALID);
  for (unsigned k = 0; k < FORMS; k++) {
    const unsigned j = at[k];
    for (unsigned n = 0; n <= 4; n++)
      if (n != form[k].n)
        BAD(ins[j].n, (unsigned char)n);
    static const unsigned char types[] = {0, U32, I64, BOOL, UNIT, U8};
    for (unsigned t = 0; t < sizeof types; t++)
      BAD(ins[j].type, types[t]);
    BAD(ins[j].elem, U8);
    BAD(ins[j].target, 1);
    BAD(ins[j].target, UINT16_MAX);
    const uint16_t strange[] = {W,
                                O,
                                S,
                                K,
                                (uint16_t)array,
                                (uint16_t)window,
                                (uint16_t)j,
                                (uint16_t)(j + 1),
                                UINT16_MAX,
                                (uint16_t)p->ir.f[1].first};
    for (unsigned a = 0; a < form[k].n; a++)
      for (unsigned s = 0; s < sizeof strange / sizeof *strange; s++)
        BAD(ins[j].arg[a], strange[s]);
    if (form[k].n == 2)
      BAD(ins[j].arg[1], N);
    if (form[k].number) { /* a number is no slice */
      BAD(ins[j].arg[0], V);
      BAD(ins[j].arg[0], M);
    } else if (form[k].n) {
      BAD(ins[j].arg[0], N);
    }
    if (form[k].lent) /* a cell of which others can know cannot be changed, */
      BAD(ins[j].arg[form[k].n - 1], V);
    if (form[k].lent && form[k].n == 2 && !form[k].number)
      BAD(ins[j].arg[0], form[k].to); /* nor be under something else */
  }
  /* What is as good, one operand at a time. */
  static const struct {
    unsigned char k, a, to;
  } fine[] = {{1, 1, Q}, {2, 1, Q}, {3, 1, Q}, {4, 1, M}, {5, 1, Q}, {6, 0, Q},
              {6, 1, Q}, {7, 0, Q}, {8, 1, V}, {8, 0, Q}, {9, 0, Q}};
  for (unsigned k = 0; k < sizeof fine / sizeof *fine; k++) {
    ir_copy(bad, &p->ir);
    bad->ins[at[fine[k].k]].arg[fine[k].a] = fine[k].to;
    REQUIRE(check_ir(bad) == IR_VALID);
  }
  ir_discard(bad);
  free(spare);
  release(p);
}
/* A window of a cell that is made before an operation that takes the cell as a
   loan cannot be used after it, however little of the buffer that changes. */
static void windows(void) {
  static const char *const text[] = {
      "fn f(v:u8[],m:mut u8[],q:mut u8[],n:u64)->u64{let t=m[1..2] "
      "let a=len(v) a+cast(u64,t[0])}",
      "fn f(v:u8[],m:mut u8[],q:mut u8[],n:u64)->u64{let a=len(v) "
      "let t=m[1..2] a+cast(u64,t[0])}"};
  static const char end[] =
      "fn main()->u64{let mut m=array(u8,2) let mut q=array(u8,2) "
      "f(b\"a\",m,q,3)}";
  enum { V, M, Q, N };
  for (unsigned k = 0; k < 2; k++)
    for (unsigned op = NET_LISTEN; op <= NET_CLOSE; op++)
      for (unsigned to = M; to <= Q; to++) {
        char whole[400];
        snprintf(whole, sizeof whole, "%s%s", text[k], end);
        Program *p = build(whole);
        const bool number = op <= NET_WRITABLE;
        for (unsigned r = 0; r < p->ir.f[0].end; r++) {
          Inst *i = &p->ir.ins[r];
          if (i->op != LEN || i->arg[0] != V)
            continue;
          i->op = (unsigned char)op;
          i->n = op == NET_CLOSE ? 1 : 2;
          i->arg[0] = (uint16_t)(op == NET_CLOSE ? to : number ? N : V);
          i->arg[1] = (uint16_t)(op == NET_CLOSE ? 0 : to);
        }
        const bool changes =
            op != NET_READABLE && op != NET_WRITABLE && op != NET_SEND;
        REQUIRE((check_ir(&p->ir) == IR_VALID) == !(!k && changes && to == M));
        release(p);
      }
}
int main(void) {
  answers();
  lifetimes();
  limits();
  requests();
  waiting();
  pools();
  permission();
  fuel();
  naming();
  rules();
  windows();
  return 0;
}
