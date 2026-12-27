/* Random programs that take arguments and use files, among loads, stores, loops
   and branches. For each one a model of its own computes the result, every
   request to the files in order, the bytes that each got and gave, and the
   memory at the end, or the trap and all that came before it. The interpreter
   and native code have to agree with that. Half of the operations are those of
   the library. The others are the bare ones, which only the library may name:
   the test puts them in, so that the validator and the witness see them next to
   everything else. */
#include "../access.h"
#include "../conformance/once.h"
#include "run.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
enum {
  TEXT = 1 << 14,
  NODES = 48,
  DEEP = 3,
  MOST = 12, /* bytes of a buffer */
  ROOM = 64, /* and what the model has for them */
  BUFFERS = 2,
  WORDS = 4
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
typedef enum { COUNT, WORD, READ, CREATE, PUT, TAKE, LOOP, WHEN, KINDS } Kind;
typedef struct {
  Kind kind;
  bool bare;
  unsigned side;    /* the buffer that is used, or written */
  uint64_t at, end; /* an index, a part or how many times */
  uint64_t of, to;  /* the part of the other buffer, or the index of a word */
  uint32_t start;   /* the token that a trap reports */
  uint32_t stop;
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
static const char *buffer(unsigned side) { return side ? "q" : "p"; }
static void part(unsigned side, uint64_t from, uint64_t to) {
  say(buffer(side));
  number("[", from, "..");
  number("", to, "]");
}
static void bounds(unsigned side, uint64_t *from, uint64_t *to) {
  *to = pick(4) ? size[side] : pick((unsigned)size[side] + 1);
  *from = pick(2) ? 0 : pick((unsigned)*to + 1);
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
static void statement(unsigned id, unsigned deep) {
  static const char *const call[] = {"args::count(", "args::get(",
                                     "fs::read_file(", "fs::create_file("};
  Node *n = &node[id];
  *n = (Node){.kind = (Kind)pick(deep < DEEP ? KINDS : LOOP),
              .side = pick(BUFFERS),
              .bare = pick(2)};
  switch (n->kind) {
  case COUNT:
  case WORD:
  case READ:
  case CREATE:
    n->to = size[!n->side];
    n->end = size[n->side];
    if (!n->bare) {
      bounds(n->side, &n->at, &n->end);
      bounds(!n->side, &n->of, &n->to);
    }
    if (n->kind == WORD)
      n->of = pick(20) ? pick(WORDS + 1) : UINT64_C(1) << (32 + pick(32));
    if (n->bare) {
      /* What stands for the operation is a length. */
      bare[bares++] = n;
      if (n->kind == WORD) {
        number("let k", id, "=");
        number("", n->of, " ");
      }
      number("let r", id, "=len(p) ");
      number("h=wrapping_add(wrapping_mul(h,31),r", id, ") ");
      break;
    }
    number("let r", id, "=");
    say(call[n->kind]);
    if (n->kind == WORD)
      number("", n->of, ",");
    else if (n->kind != COUNT) {
      part(!n->side, n->of, n->to);
      say(",");
    }
    if (n->kind != COUNT)
      part(n->side, n->at, n->end);
    say(") ");
    if (n->kind == COUNT)
      number("h=wrapping_add(wrapping_mul(h,31),r", id, ") ");
    else {
      number("h=wrapping_add(wrapping_mul(h,31),r", id, ".count+");
      number("cast(u64,cast(u8,r", id, ".status))*4294967296) ");
    }
    break;
  case PUT:
  case TAKE:
    n->at = size[n->side] && pick(80) ? pick((unsigned)size[n->side])
                                      : size[n->side];
    if (n->kind == TAKE)
      say("h=wrapping_add(wrapping_mul(h,31),cast(u64,");
    say(buffer(n->side));
    n->start = (uint32_t)written;
    number("[", n->at, "]");
    n->stop = n->start + 1;
    say(n->kind == TAKE ? ")) " : "=cast(u8,h&255) ");
    break;
  case LOOP:
    n->end = pick(4);
    number("let mut i", id, "=0 ");
    number("while i", id, "<");
    number("", n->end, "{");
    inside(n, 3, deep);
    number("i", id, "=i");
    number("", id, "+1} ");
    break;
  default:
    say("if h&1==0{");
    inside(n, 3, deep);
    say("} ");
  }
}
/* The model. */
static unsigned char long_word[ARGUMENT_BYTES + 1];
static const Argument words[WORDS] = {{(const unsigned char *)"", 0},
                                      {(const unsigned char *)"a.\xff", 3},
                                      {(const unsigned char *)"/\0bcdefgh", 9},
                                      {long_word, sizeof long_word}};
typedef struct {
  unsigned char bytes[BUFFERS][ROOM];
  uint64_t h;
  const Node *trap;
  Script *s;
  unsigned words;
} Model;
static uint64_t said(unsigned outcome, uint64_t count) {
  return (uint64_t)outcome << 32 | count;
}
static uint64_t word(const Model *m, uint64_t index, unsigned char *to,
                     uint64_t n) {
  if (index >= m->words)
    return said(1, 0);
  if (words[index].n > 65536)
    return said(3, 0);
  if (words[index].n > n)
    return said(2, words[index].n);
  for (size_t k = 0; k < words[index].n; k++)
    to[k] = words[index].bytes[k];
  return said(0, words[index].n);
}
static uint64_t file(Model *m, bool creates, const unsigned char *path,
                     uint64_t bytes, unsigned char *at, uint64_t n) {
  char name[ROOM + 1] = {0};
  bool dots = true;
  for (uint64_t k = 0; k < bytes; k++) {
    if (path[k] == 0 || path[k] == '/')
      return said(4, 0);
    dots &= path[k] == '.';
    name[k] = (char)path[k];
  }
  if (!bytes || (dots && bytes < 3))
    return said(4, 0);
  const Moved a = creates ? access_create(m->s, name, at, (size_t)n)
                          : access_read(m->s, name, at, (size_t)n);
  return said(a.outcome, a.count);
}
static unsigned long outcomes[9], trapped, runs;
static bool act(Model *m, unsigned first, unsigned count) {
  for (unsigned k = first; k < first + count; k++) {
    const Node *n = &node[k];
    unsigned char *bytes = m->bytes[n->side], *other = m->bytes[!n->side];
    uint64_t v;
    switch (n->kind) {
    case COUNT:
      m->h = m->h * 31 + m->words;
      break;
    case WORD:
    case READ:
    case CREATE:
      v = n->kind == WORD ? word(m, n->of, bytes + n->at, n->end - n->at)
                          : file(m, n->kind == CREATE, other + n->of,
                                 n->to - n->of, bytes + n->at, n->end - n->at);
      outcomes[v >> 32]++;
      m->h = m->h * 31 + v;
      break;
    case PUT:
    case TAKE:
      if (n->at >= size[n->side]) {
        m->trap = n;
        return false;
      }
      if (n->kind == PUT)
        bytes[n->at] = (unsigned char)m->h;
      else
        m->h = m->h * 31 + bytes[n->at];
      break;
    case LOOP:
      for (uint64_t turn = 0; turn < n->end; turn++)
        if (!act(m, n->first, n->count))
          return false;
      break;
    default:
      if (m->h % 2 == 0 && !act(m, n->first, n->count))
        return false;
    }
  }
  return true;
}
/* Makes the k-th length in go the k-th bare operation. The index of an argument
   is the constant before it. */
static void place(IR *p) {
  const Function *f = &p->f[p->main_id - 1];
  unsigned k = 0;
  for (unsigned r = f->first; r < f->end; r++) {
    Inst *i = &p->ins[r];
    if (i->op != LEN)
      continue;
    REQUIRE(k < bares);
    const Node *n = bare[k++];
    static const unsigned char op[] = {ARG_COUNT, ARG_GET, READ_FILE,
                                       CREATE_FILE};
    i->op = op[n->kind];
    i->n = n->kind == COUNT ? 0 : 2;
    i->arg[0] = n->kind == COUNT  ? 0
                : n->kind == WORD ? (uint16_t)(r - 1)
                                  : (uint16_t)(f->first + !n->side);
    i->arg[1] = n->kind == COUNT ? 0 : (uint16_t)(f->first + n->side);
    REQUIRE(n->kind != WORD ||
            (p->ins[r - 1].op == CONSTANT && p->ins[r - 1].type == U64));
  }
  REQUIRE(k == bares && check_ir(p) == IR_VALID);
}
static void one(uint64_t which, unsigned long natives) {
  static Script script, other;
  static Model model;
  static const unsigned char letters[] = "ab./\0\xff.x";
  state = which << 20;
  written = bares = 0;
  Script begun = {.seed = 1 + which};
  script = begun;
  model = (Model){.h = pick(1000), .s = &script, .words = pick(WORDS + 1)};
  for (unsigned b = 0; b < BUFFERS; b++)
    size[b] = pick(8) ? 1 + pick(MOST - 1) : 0;
  say("import std::fs import std::args "
      "fn go(p:mut u8[],q:mut u8[],k:u64)->u64{let mut h=k ");
  const uint64_t begin = model.h;
  const unsigned count = 2 + pick(6);
  nodes = count;
  for (unsigned k = 0; k < count; k++)
    statement(k, 0);
  say("let mut i=0 while i<");
  number("", size[0], "{h=wrapping_add(wrapping_mul(h,31),cast(u64,p[i])) ");
  say("i=i+1} i=0 while i<");
  number("", size[1], "{h=wrapping_add(wrapping_mul(h,31),cast(u64,q[i])) ");
  number("i=i+1} h}fn main()->u64{let mut a=own(u8,", size[0], ") ");
  number("let mut b=array(u8,", size[1], ") ");
  for (unsigned b = 0; b < BUFFERS; b++)
    for (unsigned k = 0; k < size[b]; k++) {
      model.bytes[b][k] = letters[pick(8)];
      if (!pick(3))
        model.bytes[b][k] = 'a';
      number(b ? "b[" : "a[", k, "]=");
      number("", model.bytes[b][k], "u8 ");
    }
  number("go(a,b,", begin, ")}");
  if (act(&model, 0, count))
    for (unsigned b = 0; b < BUFFERS; b++)
      for (unsigned k = 0; k < size[b]; k++)
        model.h = model.h * 31 + model.bytes[b][k];
  REQUIRE(!script.full);
  Error e = {0};
  Program *p = compile((const unsigned char *)text, written, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  place(&p->ir);
  other = begun;
  const Files files = access_files(&other);
  const Grants grants = {NULL, &files, words, model.words, NULL, NULL};
  uint64_t v = 0;
  const bool ok = evaluate_granted(p, &grants, &v, &e);
  const Node *t = model.trap;
  REQUIRE(ok == !t);
  REQUIRE(ok ? v == model.h
             : e.code == 403 && e.at.start == t->start && e.at.end == t->stop);
  REQUIRE(stream_same(&script, &other));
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
    run_guarded = true;
    other = begun;
    Outcome r = run_call(&loaded, loaded.main, none);
    REQUIRE(r.trapped == (t != NULL) && !r.broken && !r.kept);
    REQUIRE(t ? r.code == 403 && r.start == t->start && r.end == t->stop
              : r.value == model.h && !r.held);
    REQUIRE(stream_same(&script, &other));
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
  for (unsigned k = 0; k < 9; k++)
    printf(" %lu", outcomes[k]);
  puts("");
  REQUIRE(count < 1000 || trapped > count / 100);
  for (unsigned k = 0; k < 9; k++)
    REQUIRE(count < 1000 || outcomes[k] > count / 200);
  return 0;
}
