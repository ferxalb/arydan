/* Random programs that move bytes among loads, stores, loops and branches. For
   each one a model of its own computes the result, every request to the
   streams in order, the bytes that moved and the memory at the end, or the trap
   and all that came before it. The interpreter and native code have to agree
   with that. Most transfers are the bare operations, which only the library may
   name: the test puts them in, and the validator and the witness see them next
   to everything else.

   With `write DIRECTORY COUNT` it writes programs of the language alone, with
   an input and what each has to do, for streams.cmake to build and run. */
#include "../conformance/once.h"
#include "../stream.h"
#include "run.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
enum { TEXT = 1 << 15, NODES = 64, DEEP = 3, ROOM = 40, PLACED = 64 };
static char text[TEXT];
static size_t length;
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
typedef enum {
  BARE, /* the operation `way` on a whole parameter */
  LIB,  /* the same of the library, or write_all, on a part */
  PUT,  /* p[at] = the accumulator */
  TAKE,
  HOLD, /* a load whose value is used after the statement inside */
  LOOP,
  WHEN,
  KINDS
} Kind;
enum { READS, WRITES, ERRORS, ALL };
typedef struct {
  Kind kind;
  unsigned way, side; /* of the two parameters */
  uint64_t at, end;   /* an index, or the bounds of a part, or how many times */
  bool used;          /* whether the result of a transfer is */
  bool turning;       /* the index is that of the loop outside */
  uint32_t from, to;  /* the token that a trap reports */
  unsigned first, count;
} Node;
static Node node[NODES];
static unsigned nodes;
static unsigned char placed[PLACED];
static unsigned places;
static bool bare; /* whether the bare operations may be used */
static uint64_t size[2];

/* The program. */
static void say(const char *s) {
  size_t n = strlen(s);
  REQUIRE(length + n < TEXT);
  memcpy(text + length, s, n + 1);
  length += n;
}
static void number(const char *before, uint64_t v, const char *after) {
  char s[24];
  snprintf(s, sizeof s, "%" PRIu64, v);
  say(before);
  say(s);
  say(after);
}
static uint64_t index_of(unsigned side) {
  return size[side] && pick(60) ? pick((unsigned)size[side]) : size[side];
}
static void statements(unsigned first, unsigned count, unsigned deep,
                       unsigned loop);
static void element(Node *n, unsigned loop) {
  n->turning = loop && !pick(3);
  say(n->side ? "q" : "p");
  n->from = (uint32_t)length;
  say("[");
  n->to = (uint32_t)length;
  if (n->turning)
    number("i", loop - 1, "]");
  else
    number("", n->at, "]");
}
static void inside(Node *n, unsigned most, unsigned deep, unsigned loop) {
  const unsigned count = 1 + pick(most);
  if (nodes + count > NODES)
    return;
  n->first = nodes;
  n->count = count;
  nodes += count;
  statements(n->first, count, deep + 1, loop);
}
static void statement(unsigned id, unsigned deep, unsigned loop) {
  static const char *const call[] = {"io::read(", "io::write(",
                                     "io::write_err(", "io::write_all("};
  Node *n = &node[id];
  *n = (Node){.kind = (Kind)pick(deep < DEEP ? KINDS : HOLD), .side = pick(2)};
  if (n->kind == BARE && (!bare || places == PLACED))
    n->kind = LIB;
  const char *slice = n->side ? "q" : "p";
  switch (n->kind) {
  case BARE:
    n->way = pick(ALL);
    n->used = pick(4);
    placed[places++] = (unsigned char)(READ_IN + n->way);
    number("let r", id, "=len(");
    say(slice);
    say(") ");
    if (n->used)
      number("h=wrapping_add(wrapping_mul(h,31),r", id, ") ");
    break;
  case LIB:
    n->way = pick(ALL + 1);
    n->used = pick(4);
    n->end = pick(60) ? size[n->side] : size[n->side] + 1;
    n->at = pick(3) ? 0 : pick((unsigned)n->end + 1);
    number("let r", id, "=");
    say(call[n->way]);
    say(slice);
    number("[", n->at, "");
    n->from = (uint32_t)length;
    say("..");
    n->to = (uint32_t)length;
    number("", n->end, "]) ");
    if (n->used) {
      number("h=wrapping_add(wrapping_mul(h,31),r", id, ".count+");
      number("cast(u64,cast(u8,r", id, ".status))*1000) ");
    }
    break;
  case PUT:
    n->at = index_of(n->side);
    element(n, loop);
    say("=cast(u8,h&255) ");
    break;
  case TAKE:
    n->at = index_of(n->side);
    say("h=wrapping_add(wrapping_mul(h,31),cast(u64,");
    element(n, loop);
    say(")) ");
    break;
  case HOLD:
    n->at = index_of(n->side);
    number("let s", id, "=");
    element(n, loop);
    say(" ");
    inside(n, 2, deep, loop);
    number("h=wrapping_add(wrapping_mul(h,31),cast(u64,s", id, ")) ");
    break;
  case LOOP:
    n->end = pick(5);
    number("let mut i", id, "=0 ");
    number("while i", id, "<");
    number("", n->end, "{");
    inside(n, 4, deep, id + 1);
    number("i", id, "=i");
    number("", id, "+1} ");
    break;
  default:
    say("if h&1==0{");
    inside(n, 3, deep, loop);
    say("} ");
  }
}
static void statements(unsigned first, unsigned count, unsigned deep,
                       unsigned loop) {
  for (unsigned k = 0; k < count; k++)
    statement(first + k, deep, loop);
}

/* The model. */
typedef struct {
  unsigned char bytes[2][ROOM];
  uint64_t h, turn;
  const Node *trap;
  Script *s;
} Model;
static void mix(Model *m, uint64_t v) { m->h = m->h * 31 + v; }
static uint64_t transfer(Model *m, unsigned way, unsigned char *at,
                         uint64_t n) {
  if (!n)
    return 0;
  return way == READS
             ? stream_read(m->s, at, (size_t)n)
             : stream_write(m->s, way == ERRORS ? STREAM_ERR : STREAM_OUT, at,
                            (size_t)n);
}
static uint64_t library(Model *m, unsigned way, unsigned char *at, uint64_t n) {
  uint64_t done = 0;
  do {
    uint64_t moved = transfer(m, way, at + done, n - done);
    if (moved == HOST_CLOSED)
      return done + 2000;
    if (moved == HOST_FAILED)
      return done + 3000;
    if (way == READS && !moved && n)
      return 1000;
    done += moved;
  } while (way == ALL && done < n);
  return done;
}
static bool act(Model *m, unsigned first, unsigned count) {
  for (unsigned k = first; k < first + count; k++) {
    const Node *n = &node[k];
    unsigned char *bytes = m->bytes[n->side];
    const uint64_t at = n->turning ? m->turn : n->at;
    bool holds = n->kind == LIB ? n->end <= size[n->side] && n->at <= n->end
                 : n->kind == PUT || n->kind == TAKE || n->kind == HOLD
                     ? at < size[n->side]
                     : true;
    if (!holds) {
      m->trap = n;
      return false;
    }
    uint64_t v;
    switch (n->kind) {
    case BARE:
      v = transfer(m, n->way, bytes, size[n->side]);
      if (n->used)
        mix(m, v);
      break;
    case LIB:
      v = library(m, n->way, bytes + n->at, n->end - n->at);
      if (n->used)
        mix(m, v);
      break;
    case PUT:
      bytes[at] = (unsigned char)m->h;
      break;
    case TAKE:
      mix(m, bytes[at]);
      break;
    case HOLD:
      v = bytes[at];
      if (!act(m, n->first, n->count))
        return false;
      mix(m, v);
      break;
    case LOOP: {
      const uint64_t outer = m->turn;
      for (m->turn = 0; m->turn < n->end; m->turn++)
        if (!act(m, n->first, n->count))
          return false;
      m->turn = outer;
      break;
    }
    default:
      if (m->h % 2 == 0 && !act(m, n->first, n->count))
        return false;
    }
  }
  return true;
}
/* A program and all that it does. Its memory is what it writes in the end. */
static Script script, other;
static unsigned char input[200];
static Model model;
static void make(uint64_t which, bool with_bare) {
  state = which << 20;
  bare = with_bare;
  length = places = 0;
  size[0] = pick(5) ? 1 + pick(ROOM - 1) : pick(3);
  size[1] = pick(5) ? 1 + pick(ROOM - 1) : pick(3);
  script = (Script){.input = input,
                    .bytes = pick((unsigned)sizeof input),
                    .seed = bare && pick(4) ? 1 + which : 0};
  for (size_t k = 0; k < sizeof input; k++)
    input[k] = (unsigned char)pick(256);
  const uint64_t begin = pick(1000);
  say("import std::io fn go(p:mut u8[],q:mut u8[],k:u64)->u64{let mut h=k ");
  const unsigned count = 2 + pick(6);
  nodes = count;
  statements(0, count, 0, 0);
  number("h}fn main()->u64{let mut a=own(u8,", size[0], ") ");
  number("let mut b=array(u8,", size[1], ") ");
  number("let r=go(a,b,", begin, ") let x=io::write_all(a) ");
  say("let y=io::write_all(b) ");
  say(bare ? "r}" : "r%120}");
  model = (Model){.h = begin, .s = &script};
  stream_begin(&script);
  if (act(&model, 0, count)) {
    library(&model, ALL, model.bytes[0], size[0]);
    library(&model, ALL, model.bytes[1], size[1]);
    if (!bare)
      model.h %= 120;
  }
  REQUIRE(!script.full);
}
static unsigned trap_code(const Node *n) { return n->kind == LIB ? 404 : 403; }
static unsigned long trapped, transfers, runs;
static void one(uint64_t which, unsigned long natives) {
  make(which, true);
  Error e = {0};
  Program *p = compile((const unsigned char *)text, length, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p && stream_place(p, p->ir.main_id - 1, placed, places));
  other = script;
  stream_begin(&other);
  Host host = stream_host(&other);
  uint64_t v = 0;
  bool ok = evaluate_with(p, &host, &v, &e);
  const Node *t = model.trap;
  REQUIRE(ok == !t);
  REQUIRE(ok ? v == model.h
             : e.code == trap_code(t) && e.at.start == t->from &&
                   e.at.end == t->to);
  REQUIRE(stream_same(&script, &other));
  trapped += !ok;
  transfers += script.calls;
  runs++;
  if (which % natives == 0) {
    Object o;
    REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e));
#if RUNS_NATIVE
    static Loaded loaded;
    static const uint64_t none[8];
    REQUIRE(run_load(&loaded, &o, NULL, 0));
    run_host = &host;
    run_guarded = true;
    stream_begin(&other);
    Outcome r = run_call(&loaded, loaded.main, none);
    REQUIRE(r.trapped == (t != NULL) && !r.broken && !r.kept);
    REQUIRE(t ? r.code == trap_code(t) && r.start == t->from && r.end == t->to
              : r.value == model.h && !r.held);
    REQUIRE(stream_same(&script, &other));
#endif
    free_object(&o);
  }
  release(p);
}

/* For the driver. */
static void save(const char *directory, unsigned k, const char *what,
                 const void *bytes, size_t n) {
  char path[512];
  REQUIRE((size_t)snprintf(path, sizeof path, "%s/%u.%s", directory, k, what) <
          sizeof path);
  FILE *f = fopen(path, "wb");
  REQUIRE(f && fwrite(bytes, 1, n, f) == n && !fclose(f));
}
static void write_out(const char *directory, unsigned count) {
  static unsigned char out[2][STREAM_LOG];
  for (unsigned k = 0; k < count; k++) {
    make(1000000 + k, false);
    size_t n[2] = {0};
    for (size_t at = 0; at < script.logged;) {
      const unsigned char *head = script.log + at;
      size_t bytes = (size_t)(head[1] | head[2] << 8 | head[3] << 16);
      at += 4;
      if (!head[0]) /* a read moves nothing here */
        continue;
      memcpy(out[head[0] - 1] + n[head[0] - 1], script.log + at, bytes);
      n[head[0] - 1] += bytes;
      at += bytes;
    }
    char status[16];
    int said = 0;
    if (model.trap)
      said =
          snprintf((char *)out[1] + n[1], sizeof out[1] - n[1], "E%u %u %u\n",
                   trap_code(model.trap), model.trap->from, model.trap->to);
    snprintf(status, sizeof status, "%u", model.trap ? 121 : (unsigned)model.h);
    save(directory, k, "ery", text, length);
    save(directory, k, "in", input, script.bytes);
    save(directory, k, "out", out[0], n[0]);
    save(directory, k, "err", out[1], n[1] + (size_t)said);
    save(directory, k, "status", status, strlen(status));
  }
}
int main(int argc, char **argv) {
  if (argc == 4 && !strcmp(argv[1], "write")) {
    write_out(argv[2], (unsigned)atoi(argv[3]));
    return 0;
  }
  const unsigned long count = argc > 1 ? strtoul(argv[1], NULL, 10) : 60000,
                      natives = argc > 2 ? strtoul(argv[2], NULL, 10) : 4;
  for (uint64_t k = 0; k < count; k++)
    one(k, natives);
  printf("programs: %lu, of them trapped: %lu, transfers: %lu\n", runs, trapped,
         transfers);
  REQUIRE(count < 1000 || (trapped > count / 50 && transfers > count));
  return 0;
}
