/* Random programs with sockets, among loads, stores, loops, branches and blocks
   that make and release buffers. For each one a model of its own computes which
   buffer has a socket at every moment, every request to the network in order,
   the bytes that each got and gave, when each socket ends, and the result, or
   the trap and all that came before it. The interpreter and native code have to
   agree with that. Half of the operations are those of the library. The others
   are the bare ones, which only the library may name: the test puts them in, so
   that the validator and the witness see them next to everything else. */
#include "../network.h"
#include "../conformance/once.h"
#include "run.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
enum {
  TEXT = 1 << 14,
  NODES = 48,
  DEEP = 3,
  BUFFERS = 5, /* parameters: three owned, an array and the bytes */
  OWNED = 3,   /* so many of them can hold a socket */
  LARGEST = 1025,
  SHOWN = 6 /* bytes of each that count at the end */
};
static char text[TEXT];
static size_t written;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, text);         \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static uint64_t state = 1;
static unsigned pick(unsigned n) {
  return (unsigned)(stream_mixed(state++) % n);
}
typedef enum { /* the first ten in the order of the operations */
               NOW,
               LISTEN,
               JOIN,
               AWAIT,
               READABLE,
               WRITABLE,
               ACCEPT,
               RECEIVE,
               SEND,
               SHUT,
               PUT,
               TAKE,
               LOOP,
               WHEN,
               SCOPE,
               KINDS
} Kind;
typedef struct {
  unsigned buffer;
  uint64_t from, to;
} Part;
typedef struct {
  Kind kind;
  bool bare;
  Part cell, other;
  uint64_t with; /* an address, a deadline, an index or how many times */
  unsigned port, way;
  uint32_t start, stop; /* the token that a trap reports */
  unsigned first, count;
} Node;
static Node node[NODES];
static unsigned nodes, bares;
static const Node *bare[NODES];
static uint64_t size[BUFFERS];
static void say(const char *s) {
  size_t n = strlen(s);
  REQUIRE(written + n < TEXT);
  memcpy(text + written, s, n + 1);
  written += n;
}
static void number(const char *before, uint64_t v, const char *after) {
  char s[24];
  snprintf(s, sizeof s, "%" PRIu64, v);
  say(before);
  say(s);
  say(after);
}
static void shown(Part p) {
  number("b", p.buffer, "");
  if (p.from || p.to != size[p.buffer]) {
    number("[", p.from, "..");
    number("", p.to, "]");
  }
}
/* Mostly all of it. */
static Part part_of(unsigned b, unsigned odds) {
  Part p = {b, 0, size[b]};
  if (!pick(odds)) {
    const unsigned most = size[b] < 9 ? (unsigned)size[b] : 9;
    p.to = pick(most + 1);
    p.from = pick(2) ? 0 : pick((unsigned)p.to + 1);
  }
  return p;
}
static void statement(unsigned id, unsigned deep);
static void inside(Node *n, unsigned most, unsigned deep) {
  const unsigned count = 1 + pick(most);
  if (nodes + count > NODES)
    return;
  n->first = nodes;
  n->count = count;
  nodes += count;
  for (unsigned k = 0; k < count; k++)
    statement(n->first + k, deep + 1);
}
static void mix(unsigned id) {
  number("h=wrapping_add(wrapping_mul(h,31),r", id, ") ");
}
static void operation(Node *n, unsigned id) {
  static const char *const call[] = {
      "now",      "listen", "connect", "wait", "readable",
      "writable", "accept", "receive", "send", "close"};
  const bool number_first = n->kind >= LISTEN && n->kind <= WRITABLE,
             two = n->kind >= ACCEPT && n->kind <= SEND;
  n->bare = pick(2);
  n->cell =
      part_of(pick(8) ? pick(OWNED) : pick(BUFFERS), n->bare            ? 1000
                                                     : n->kind == AWAIT ? 8
                                                                        : 2);
  do
    n->other = part_of(n->kind == ACCEPT ? pick(BUFFERS)
                       : pick(4)         ? BUFFERS - 1
                                         : pick(BUFFERS),
                       n->bare ? 1000 : 3);
  while (n->other.buffer == n->cell.buffer);
  if (n->bare) { /* what stands for the operation is all of both */
    n->cell = (Part){n->cell.buffer, 0, size[n->cell.buffer]};
    n->other = (Part){n->other.buffer, 0, size[n->other.buffer]};
  }
  /* A byte that asks, more often than chance has it. */
  if (n->kind == AWAIT && n->cell.from < n->cell.to) {
    number("b", n->cell.buffer, "");
    number("[", n->cell.from, "]=");
    number("", n->way = pick(4), " ");
  }
  n->with = pick(4) ? pick(1000) : UINT32_MAX - pick(3);
  n->port = pick(3) ? pick(65536) : 0;
  if (n->bare) {
    bare[bares++] = n;
    if (number_first) {
      /* An endpoint may be none there. */
      n->with = n->kind > JOIN ? n->with
                : pick(9)      ? n->with << 16 | n->port
                               : UINT64_C(1) << (48 + pick(16));
      number("let k", id, "=");
      number("", n->with, " ");
    }
    number("let r", id, "=len(b0) ");
    mix(id);
    return;
  }
  number("let r", id, "=net::");
  say(call[n->kind]);
  say("(");
  if (n->kind != NOW)
    shown(n->cell);
  if (two) {
    say(",");
    shown(n->other);
  } else if (number_first) {
    number(",", n->with, "");
    if (n->kind <= JOIN)
      number(",", n->port, "u16");
  }
  say(") ");
  if (n->kind == NOW) {
    mix(id);
    return;
  }
  number("h=wrapping_add(wrapping_mul(h,31),r", id, ".count+");
  number("cast(u64,cast(u8,r", id, ".status))*4294967296) ");
}
static void statement(unsigned id, unsigned deep) {
  Node *n = &node[id];
  *n = (Node){.kind = (Kind)pick(deep < DEEP ? KINDS : LOOP)};
  switch (n->kind) {
  case PUT:
  case TAKE:
    n->cell.buffer = pick(BUFFERS);
    n->with = size[n->cell.buffer] && pick(80)
                  ? pick((unsigned)size[n->cell.buffer])
                  : size[n->cell.buffer];
    if (n->kind == TAKE)
      say("h=wrapping_add(wrapping_mul(h,31),cast(u64,");
    number("b", n->cell.buffer, "");
    n->start = (uint32_t)written;
    n->stop = n->start + 1;
    number("[", n->with, "]");
    say(n->kind == TAKE ? ")) " : "=cast(u8,h&255) ");
    break;
  case LOOP:
    n->with = pick(4);
    number("let mut i", id, "=0 ");
    number("while i", id, "<");
    number("", n->with, "{");
    inside(n, 3, deep);
    number("i", id, "=i");
    number("", id, "+1} ");
    break;
  case WHEN:
    say("if h&1==0{");
    inside(n, 3, deep);
    say("} ");
    break;
  case SCOPE:
    /* A buffer that ends with a block, that is replaced as well, or that ends
       with a region. */
    n->way = pick(3);
    say(n->way == 2 ? "region{" : "if true{");
    for (unsigned turn = 0; turn < (n->way == 1 ? 2u : 1u); turn++) {
      number(turn ? "s" : "let mut s", id, n->way == 2 ? "=alloc(" : "=own(");
      say("u8,2) ");
      number(turn ? "let v" : "let r", id, "=net::connect(s");
      number("", id, ",1,1u16) ");
      number("h=wrapping_add(wrapping_mul(h,31),", 0, "+cast(u64,cast(u8,");
      number(turn ? "v" : "r", id, ".status))) ");
    }
    if (!n->way) { /* another connection in the same buffer, and a wait */
      n->with = pick(16);
      number("let x", id, "=net::connect(s");
      number("", id, "[1..],1,1u16) s");
      number("", id, "[0]=");
      number("", n->with % 4, " s");
      number("", id, "[1]=");
      number("", n->with / 4, " let w");
      number("", id, "=net::wait(s");
      number("", id, ",9) h=wrapping_add(wrapping_mul(h,31),((w");
      number("", id, ".count*16+cast(u64,cast(u8,w");
      number("", id, ".status)))*8+cast(u64,s");
      number("", id, "[0]))*8+cast(u64,s");
      number("", id, "[1])) ");
    }
    inside(n, 3, deep);
    say("} ");
    break;
  default:
    operation(n, id);
  }
}
/* The model. Buffers have numbers: those of go, then one for each statement. */
#define NOBODY UINT32_MAX
/* An owner has the number of its buffer and, below that, of its byte there. */
enum { IN = 4096 };
typedef struct {
  unsigned char bytes[BUFFERS][LARGEST];
  uint64_t h;
  const Node *trap;
  Wire *w;
  unsigned owner[SOCKETS];
} Model;
static unsigned long outcomes[11], trapped, runs, waited;
static unsigned place(const Model *m, unsigned owner) {
  unsigned k = 0;
  while (k < SOCKETS && m->owner[k] != owner)
    k++;
  return k;
}
static uint64_t said(unsigned outcome, uint64_t count) {
  outcomes[outcome]++;
  return (uint64_t)outcome << 32 | count;
}
static void ended(Model *m, unsigned buffer) {
  for (unsigned k = 0; k < SOCKETS; k++)
    if (m->owner[k] != NOBODY && m->owner[k] / IN == buffer) {
      m->owner[k] = NOBODY;
      wire_close(m->w, k);
    }
}
static bool holds(Part p) {
  return p.buffer < OWNED && p.from < p.to && size[p.buffer] <= 1024;
}
/* A wait for what the bytes of a part ask. */
static uint64_t waits(Model *m, Part p, unsigned char *bytes, uint64_t until) {
  NetAsk asked[SOCKETS];
  unsigned count = 0;
  for (unsigned k = 0; k < SOCKETS; k++) {
    const unsigned at = m->owner[k] % IN;
    if (m->owner[k] == NOBODY || m->owner[k] / IN != p.buffer || at < p.from ||
        at >= p.to || !(bytes[at] & 3))
      continue;
    asked[count++] = (NetAsk){k, bytes[at] & 3, 0};
  }
  if (!count)
    return said(8, 0);
  const NetAnswer a = wire_wait(m->w, asked, count, until);
  waited += count > 1;
  for (unsigned k = 0; k < count && a.outcome != NET_FAILED; k++)
    bytes[m->owner[asked[k].place] % IN] = asked[k].ready;
  return said(a.outcome, a.count);
}
static uint64_t awaits(Model *m, const Node *n) {
  unsigned char *bytes = m->bytes[n->cell.buffer];
  if (n->cell.from < n->cell.to)
    bytes[n->cell.from] = (unsigned char)n->way;
  return holds(n->cell) ? waits(m, n->cell, bytes, n->with) : said(10, 0);
}
/* A connection from nothing or that was begun. */
static uint64_t joins(Model *m, unsigned owner, uint64_t endpoint) {
  unsigned k = place(m, owner);
  const bool begun = k < SOCKETS;
  if (begun && !m->w->begun[k])
    return said(9, 0);
  if (!begun && (k = place(m, NOBODY)) == SOCKETS)
    return said(6, 0);
  const NetAnswer a = wire_connect(m->w, k, endpoint, begun);
  m->owner[k] = a.outcome <= NET_AGAIN ? owner : NOBODY;
  return said(a.outcome, 0);
}
static uint64_t acts(Model *m, const Node *n) {
  if (n->kind == NOW)
    return wire_now(m->w);
  if (n->kind == AWAIT)
    return awaits(m, n);
  const uint64_t endpoint =
      n->kind > JOIN || n->bare ? n->with : n->with << 16 | n->port;
  if (!holds(n->cell) || (n->kind <= JOIN && endpoint >> 48))
    return said(10, 0);
  const unsigned owner = n->cell.buffer * IN + (unsigned)n->cell.from,
                 to_owner = n->other.buffer * IN + (unsigned)n->other.from,
                 k = place(m, owner);
  NetAnswer a = {NET_OK, 0};
  if (n->kind == JOIN)
    return joins(m, owner, endpoint);
  if (n->kind == LISTEN) {
    if (k < SOCKETS)
      return said(9, 0);
    const unsigned to = place(m, NOBODY);
    if (to == SOCKETS)
      return said(6, 0);
    a = wire_listen(m->w, to, endpoint);
    if (a.outcome == NET_OK)
      m->owner[to] = owner;
    return said(a.outcome, a.count);
  }
  if (k == SOCKETS)
    return said(8, 0);
  const uint64_t bytes = n->other.to - n->other.from;
  unsigned char *at = m->bytes[n->other.buffer] + n->other.from;
  switch (n->kind) {
  case READABLE:
  case WRITABLE: {
    NetAsk one = {k, n->kind == WRITABLE ? NET_TO_SEND : NET_TO_RECEIVE, 0};
    a.outcome = wire_wait(m->w, &one, 1, n->with).outcome;
    break;
  }
  case ACCEPT: {
    if (!holds(n->other))
      return said(10, 0);
    if (place(m, to_owner) < SOCKETS)
      return said(9, 0);
    const unsigned to = place(m, NOBODY);
    if (to == SOCKETS)
      return said(6, 0);
    a = wire_accept(m->w, k, to);
    if (a.outcome == NET_OK)
      m->owner[to] = to_owner;
    break;
  }
  case RECEIVE:
    if (bytes)
      a = wire_receive(m->w, k, at, (size_t)bytes);
    outcomes[0] += !bytes;
    /* The library names the end of what comes. */
    if (bytes && !n->bare && a.outcome == NET_OK && !a.count)
      return UINT64_C(11) << 32;
    break;
  case SEND:
    if (bytes)
      a = wire_send(m->w, k, at, (size_t)bytes);
    break;
  default:
    m->owner[k] = NOBODY;
    a = wire_close(m->w, k);
  }
  return said(a.outcome, a.count);
}
static bool act(Model *m, unsigned first, unsigned count) {
  for (unsigned k = first; k < first + count; k++) {
    const Node *n = &node[k];
    switch (n->kind) {
    case PUT:
    case TAKE:
      if (n->with >= size[n->cell.buffer]) {
        m->trap = n;
        return false;
      }
      if (n->kind == PUT)
        m->bytes[n->cell.buffer][n->with] = (unsigned char)m->h;
      else
        m->h = m->h * 31 + m->bytes[n->cell.buffer][n->with];
      break;
    case LOOP:
      for (uint64_t turn = 0; turn < n->with; turn++)
        if (!act(m, n->first, n->count))
          return false;
      break;
    case WHEN:
      if (m->h % 2 == 0 && !act(m, n->first, n->count))
        return false;
      break;
    case SCOPE:
      for (unsigned turn = 0; turn < (n->way == 1 ? 2u : 1u); turn++) {
        if (turn)
          ended(m, BUFFERS + k);
        m->h = m->h * 31 + (joins(m, (BUFFERS + k) * IN, 1 << 16 | 1) >> 32);
      }
      if (!n->way) {
        unsigned char cell[2] = {n->with % 4, (unsigned char)(n->with / 4)};
        joins(m, (BUFFERS + k) * IN + 1, 1 << 16 | 1);
        const uint64_t is = waits(m, (Part){BUFFERS + k, 0, 2}, cell, 9);
        m->h = m->h * 31 +
               (((is & UINT32_MAX) * 16 + (is >> 32)) * 8 + cell[0]) * 8 +
               cell[1];
      }
      if (!act(m, n->first, n->count))
        return false;
      ended(m, BUFFERS + k);
      break;
    default:
      m->h = m->h * 31 + acts(m, n);
    }
  }
  return true;
}
/* Makes the k-th length in go the k-th bare operation. A number is the constant
   before it. */
static void put_bare(IR *p) {
  const Function *f = &p->f[p->main_id - 1];
  unsigned k = 0;
  for (unsigned r = f->first; r < f->end; r++) {
    Inst *i = &p->ins[r];
    if (i->op != LEN || i->arg[0] != f->first) /* a loan of s has one too */
      continue;
    REQUIRE(k < bares);
    const Node *n = bare[k++];
    const uint16_t cell = (uint16_t)(f->first + n->cell.buffer),
                   other = (uint16_t)(f->first + n->other.buffer);
    const bool number_first = n->kind >= LISTEN && n->kind <= WRITABLE;
    i->op = (unsigned char)(CLOCK + n->kind);
    i->n = n->kind == NOW ? 0 : n->kind == SHUT ? 1 : 2;
    i->arg[0] = n->kind == NOW ? 0 : number_first ? (uint16_t)(r - 1) : cell;
    i->arg[1] = i->n < 2 ? 0 : number_first ? cell : other;
    REQUIRE(!number_first ||
            (p->ins[r - 1].op == CONSTANT && p->ins[r - 1].type == U64));
  }
  REQUIRE(k == bares && check_ir(p) == IR_VALID);
}
/* The same requests. After a trap every socket that was left is closed, in an
   order that nothing promises. */
static void agree(const Model *m, const Wire *model, const Wire *w,
                  unsigned left) {
  const Script *a = model->s, *b = w->s;
  REQUIRE(!w->wrong && !b->full && w->opened == w->closed);
  if (!m->trap) {
    REQUIRE(stream_same(a, b));
    return;
  }
  enum { CLOSING = 12 };
  REQUIRE(b->logged == a->logged + (size_t)left * CLOSING &&
          b->calls == a->calls + left && !memcmp(a->log, b->log, a->logged));
  for (unsigned k = 0; k < left; k++)
    REQUIRE(b->log[a->logged + (size_t)k * CLOSING] == WIRE_CLOSE);
}
static void one(uint64_t which, unsigned long natives) {
  static Script script, other;
  static Model model;
  static Wire wire, second;
  static const unsigned sizes[] = {1, 1, 1, 2, 9, 1024, 1025, 0};
  state = which << 20;
  written = bares = 0;
  const Script begun = {.seed = 1 + which};
  script = begun;
  wire = (Wire){.s = &script};
  model = (Model){.h = pick(1000), .w = &wire};
  for (unsigned k = 0; k < SOCKETS; k++)
    model.owner[k] = NOBODY;
  for (unsigned b = 0; b < BUFFERS; b++)
    size[b] = b < OWNED ? sizes[pick(8)] : pick(10);
  say("import std::net fn go(b0:mut u8[],b1:mut u8[],b2:mut u8[],b3:mut u8[],"
      "b4:mut u8[],k:u64)->u64{let mut h=k ");
  const uint64_t begin = model.h;
  const unsigned count = 3 + pick(9);
  nodes = count;
  for (unsigned k = 0; k < count; k++)
    statement(k, 0);
  say("let mut i=0 ");
  for (unsigned b = 0; b < BUFFERS; b++) {
    number("i=0 while i<", size[b] < SHOWN ? size[b] : SHOWN,
           "{h=wrapping_add(wrapping_mul(h,31),cast(u64,b");
    number("", b, "[i])) i=i+1} ");
  }
  say("h}fn main()->u64{");
  for (unsigned b = 0; b < BUFFERS; b++) {
    number("let mut b", b, b < OWNED ? "=own(u8," : "=array(u8,");
    number("", size[b], ") ");
  }
  number("go(b0,b1,b2,b3,b4,", begin, ")}");
  if (act(&model, 0, count)) {
    for (unsigned b = 0; b < BUFFERS; b++)
      for (unsigned k = 0; k < size[b] && k < SHOWN; k++)
        model.h = model.h * 31 + model.bytes[b][k];
    for (unsigned b = OWNED; b-- > 0;)
      ended(&model, b);
  }
  REQUIRE(!script.full && !wire.wrong);
  const unsigned left = wire.opened - wire.closed;
  REQUIRE(model.trap || !left);
  Error e = {0};
  Program *p = compile((const unsigned char *)text, written, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  put_bare(&p->ir);
  other = begun;
  second = (Wire){.s = &other};
  const Net net = wire_net(&second);
  const Grants grants = {NULL, NULL, NULL, 0, &net, NULL};
  uint64_t v = 0;
  const bool ok = evaluate_granted(p, &grants, &v, &e);
  const Node *t = model.trap;
  REQUIRE(ok == !t);
  REQUIRE(ok ? v == model.h
             : e.code == 403 && e.at.start == t->start && e.at.end == t->stop);
  agree(&model, &wire, &second, left);
  trapped += !ok;
  runs++;
  if (which % natives == 0) {
    Object o;
    REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
#if RUNS_NATIVE
    static Loaded loaded;
    static const uint64_t none[8];
    REQUIRE(run_load(&loaded, &o, NULL, 0));
    run_grants = &grants;
    other = begun;
    second = (Wire){.s = &other};
    const Outcome r = run_call(&loaded, loaded.main, none);
    REQUIRE(r.trapped == (t != NULL) && !r.broken && !r.kept);
    REQUIRE(t ? r.code == 403 && r.start == t->start && r.end == t->stop
              : r.value == model.h && !r.held);
    agree(&model, &wire, &second, left);
#endif
    free_object(&o);
  }
  release(p);
}
int main(int argc, char **argv) {
  const unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 10) : 20000,
                      natives = argc > 2 ? strtoul(argv[2], NULL, 10) : 2;
  for (uint64_t k = 0; k < count; k++)
    one(k, natives);
  printf("programs: %lu, of them trapped: %lu, outcomes:", runs, trapped);
  for (unsigned k = 0; k < 11; k++)
    printf(" %lu", outcomes[k]);
  printf(", waits for several: %lu\n", waited);
  REQUIRE(count < 1000 || waited > count / 200);
  REQUIRE(count < 1000 || trapped > count / 100);
  for (unsigned k = 0; k < 11; k++)
    REQUIRE(count < 1000 || outcomes[k] > count / 200);
  return 0;
}
