/* The standard streams of the language: what std::io makes of every answer that
   a host can give, in what order, and who may use it. The host is given by the
   test, so each expectation is written out here. Then the rules of the
   validator for the three operations, one broken at a time. */
#include "../ir_tables.h"
#include "../stream.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
static const char *source;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, source);       \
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
/* A host that says what a list has, whatever it is asked. */
enum { ANSWERS = 8, SAID = 64 };
typedef struct {
  uint64_t answer[ANSWERS];
  unsigned answers, asked;
  size_t n[ANSWERS]; /* the length of each request */
  Stream to[ANSWERS];
  char said[SAID]; /* the bytes that were offered, one after another */
  size_t bytes;
} List;
static uint64_t next(List *l, Stream s, size_t n) {
  REQUIRE(l->asked < l->answers);
  l->to[l->asked] = s;
  l->n[l->asked] = n;
  return l->answer[l->asked++];
}
static uint64_t list_read(void *context, unsigned char *to, size_t n) {
  uint64_t moved = next(context, STREAM_IN, n);
  for (size_t k = 0; k < n && k < moved && moved < HOST_FAILED; k++)
    to[k] = (unsigned char)('a' + k);
  return moved;
}
static uint64_t list_write(void *context, Stream s, const unsigned char *from,
                           size_t n) {
  List *l = context;
  uint64_t moved = next(l, s, n);
  REQUIRE(l->bytes + n <= SAID);
  memcpy(l->said + l->bytes, from, n);
  l->bytes += n;
  return moved;
}
typedef struct {
  bool ok;
  uint64_t value;
  Error error;
} Ran;
static Ran run(const char *text, List *l) {
  Program *p = build(text);
  Ran r = {0};
  l->asked = 0;
  l->bytes = 0;
  r.ok =
      evaluate_with(p, &(Host){l, list_read, list_write}, &r.value, &r.error);
  REQUIRE(!r.ok || l->asked == l->answers);
  release(p);
  return r;
}
enum { OK = 0, END = 1, CLOSED = 2, FAILED = 3 };
/* One transfer of four bytes: its status times 100, and its count. */
static void single(void) {
  static const struct {
    const char *text;
    Stream stream;
  } way[] = {
      {"import std::io fn main(){let mut b=array(u8,4) let r=io::read(b) "
       "cast(u64,cast(u8,r.status))*100+r.count}",
       STREAM_IN},
      {"import std::io fn main(){let r=io::write(b\"wxyz\") "
       "cast(u64,cast(u8,r.status))*100+r.count}",
       STREAM_OUT},
      {"import std::io fn main(){let r=io::write_err(b\"wxyz\") "
       "cast(u64,cast(u8,r.status))*100+r.count}",
       STREAM_ERR}};
  static const struct {
    uint64_t answer;
    unsigned status[2], count; /* of a read and of a write */
  } said[] = {{4, {OK, OK}, 4},
              {1, {OK, OK}, 1},
              {3, {OK, OK}, 3},
              {0, {END, FAILED}, 0}, /* no progress is no success */
              {HOST_CLOSED, {CLOSED, CLOSED}, 0},
              {HOST_FAILED, {FAILED, FAILED}, 0},
              {5, {FAILED, FAILED}, 0}, /* more than was offered */
              {UINT64_MAX - 2, {FAILED, FAILED}, 0},
              {UINT64_C(1) << 63, {FAILED, FAILED}, 0},
              {(UINT64_C(1) << 32) + 1, {FAILED, FAILED}, 0}};
  for (unsigned w = 0; w < 3; w++)
    for (unsigned k = 0; k < sizeof said / sizeof *said; k++) {
      List l = {.answer = {said[k].answer}, .answers = 1};
      Ran r = run(way[w].text, &l);
      REQUIRE(r.ok && r.value == said[k].status[w > 0] * 100 + said[k].count);
      REQUIRE(l.to[0] == way[w].stream && l.n[0] == 4);
      REQUIRE(!w || !memcmp(l.said, "wxyz", 4));
    }
}
/* Nothing is asked for an empty slice, and that is a success, not an end. */
static void empty(void) {
  List l = {.answers = 0};
  Ran r = run("import std::io fn main(){let mut b=array(u8,4) "
              "let r=io::read(b[4..]) let w=io::write(b[2..2]) "
              "let e=io::write_err(b\"\") let a=io::write_all(b[..0]) "
              "cast(u64,cast(u8,r.status))+cast(u64,cast(u8,w.status))+cast("
              "u64,cast(u8,e.status))+"
              "cast(u64,cast(u8,a.status))+r.count+w.count+e.count+a.count}",
              &l);
  REQUIRE(r.ok && !r.value && !l.asked);
}
/* write_all goes on where a part ended, and stops at the first failure with
   what went before it. */
static void parts(void) {
  static const char text[] =
      "import std::io fn main(){let r=io::write_all(b\"abcdef\") "
      "cast(u64,cast(u8,r.status))*100+r.count}";
  static const struct {
    List list;
    uint64_t value;
    const char *said;
  } cases[] = {
      {{.answer = {6}, .answers = 1}, 6, "abcdef"},
      {{.answer = {1, 2, 3}, .answers = 3}, 6, "abcdefbcdefdef"},
      {{.answer = {5, 1}, .answers = 2}, 6, "abcdeff"},
      {{.answer = {HOST_CLOSED}, .answers = 1}, 200, "abcdef"},
      {{.answer = {2, HOST_CLOSED}, .answers = 2}, 202, "abcdefcdef"},
      {{.answer = {2, 3, HOST_FAILED}, .answers = 3}, 305, "abcdefcdeff"},
      {{.answer = {4, 0}, .answers = 2}, 304, "abcdefef"},
      {{.answer = {4, 3}, .answers = 2}, 304, "abcdefef"}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    List l = cases[k].list;
    Ran r = run(text, &l);
    REQUIRE(r.ok && r.value == cases[k].value);
    REQUIRE(l.bytes == strlen(cases[k].said) &&
            !memcmp(l.said, cases[k].said, l.bytes));
  }
}
/* A read changes the bytes that moved and no others, and what was loaded before
   it stays what it was. */
static void effects(void) {
  List l = {.answer = {2, HOST_FAILED, 0}, .answers = 3};
  Ran r = run("import std::io fn main(){let mut b=array(u8,4) b[1]=9u8 "
              "b[2]=7u8 b[3]=8u8 let old=b[1] let r=io::read(b[..3]) "
              "let s=io::read(b[1..]) let t=io::read(b[2..]) "
              "if s.status!=io::Status::Failed||t.status!=io::Status::End{"
              "return 0} "
              "((((cast(u64,b[0])*1000+cast(u64,b[1]))*10+cast(u64,b[2]))*10+"
              "cast(u64,b[3]))*10+cast(u64,old))*10+r.count}",
              &l);
  REQUIRE(r.ok && r.value == UINT64_C(970987892));
  REQUIRE(l.n[0] == 3 && l.n[1] == 3 && l.n[2] == 2);
}
/* What was written stays written when a trap follows, and what is behind one is
   never asked for. */
static void traps(void) {
  static const char after[] =
      "import std::io fn main(){let mut a=array(3) let w=io::write(b\"ab\") "
      "let e=io::write_err(b\"c\") a[w.count+1]=1 io::write(b\"d\").count}";
  List l = {.answer = {2, 1}, .answers = 2};
  Ran r = run(after, &l);
  REQUIRE(!r.ok && r.error.code == 403);
  REQUIRE(l.asked == 2 && l.bytes == 3 && !memcmp(l.said, "abc", 3) &&
          l.to[0] == STREAM_OUT && l.to[1] == STREAM_ERR);
  l = (List){.answers = 0};
  r = run("import std::io fn main(){let b=b\"ab\" let n=len(b)+1 "
          "io::write(b[..n]).count}",
          &l);
  REQUIRE(!r.ok && r.error.code == 404 && !l.asked);
}
/* Without a host such a program does not start, though it might never use one.
   Any other program needs no permission. */
static void permission(void) {
  Program *p = build("import std::io fn main(){1/0}");
  uint64_t v;
  Error e;
  REQUIRE(uses_streams(p));
  REQUIRE(!evaluate(p, &v, &e) && e.code == 15);
  REQUIRE(!evaluate_with(p, NULL, &v, &e) && e.code == 15);
  for (unsigned s = STREAM_IN; s <= STREAM_ERR; s++)
    REQUIRE(!reaches_stream(p, (Stream)s));
  release(p);
  p = build("fn main(){7}");
  REQUIRE(!uses_streams(p) && evaluate(p, &v, &e) && v == 7);
  release(p);
  p = build("import std::io fn quiet(){io::write_err(b\"a\").count} "
            "fn main(){io::write_all(b\"a\").count}");
  REQUIRE(!reaches_stream(p, STREAM_IN) && reaches_stream(p, STREAM_OUT) &&
          !reaches_stream(p, STREAM_ERR));
  release(p);
}
/* The smallest budget with which a program ends, the host giving this answer.
 */
static uint64_t least_fuel(const char *text, uint64_t answer) {
  Program *p = build(text);
  uint64_t least = 0;
  for (;; least++) {
    List l = {.answer = {answer}, .answers = 1};
    Host host = {&l, list_read, list_write};
    Run limited = {.fuel = least, .host = &host};
    uint64_t v;
    Error e;
    if (evaluate_run(p, &limited, &v, &e))
      break;
    REQUIRE(e.code == 3 && least < 1000);
  }
  release(p);
  return least;
}
/* What a transfer costs depends on what is offered, never on what moved. */
static void fuel(void) {
  static const char text[] =
      "import std::io fn main(){let mut b=array(u8,100) io::read(b).count}";
  const uint64_t least[] = {least_fuel(text, 100), least_fuel(text, 1),
                            least_fuel(text, HOST_FAILED)};
  /* One unit for each eight bytes and for what is left of them. */
  static const unsigned size[] = {1, 8, 9, 16, 17}, units[] = {1, 1, 2, 2, 3};
  uint64_t rest = 0;
  for (unsigned k = 0; k < 5; k++) {
    char window[128];
    snprintf(window, sizeof window,
             "import std::io fn main(){let mut b=array(u8,100) "
             "io::read(b[..%u]).count}",
             size[k]);
    uint64_t all = least_fuel(window, 1);
    if (!k)
      rest = all - units[k];
    REQUIRE(all == rest + units[k]);
  }
  REQUIRE(least[0] > 13); /* 100 bytes, eight for a unit, rounded up */
  /* A failure takes another way through the library, but its bytes are paid. */
  REQUIRE(least[0] == least[1] && least[2] > 13 && least[2] < least[1] + 13);
  /* Too little for the bytes: the host is not even asked. */
  Program *p = build(text);
  List l = {.answers = 0};
  Host host = {&l, list_read, list_write};
  Run limited = {.fuel = 13, .host = &host};
  uint64_t v;
  Error e;
  REQUIRE(!evaluate_run(p, &limited, &v, &e) && e.code == 3 && !l.asked);
  release(p);
}
/* What the import is and is not. */
static void naming(void) {
  static const struct {
    const char *text;
    unsigned code, start, end;
  } bad[] = {
      {"import std::other fn main(){0}", 234, 12, 17},
      {"import std::Io fn main(){0}", 234, 12, 14},
      {"import std::io import std::io fn main(){0}", 236, 27, 29},
      {"import std::5 fn main(){0}", 103, 12, 13},
      {"import std:: fn main(){0}", 103, 13, 15},
      {"import std::io::read fn main(){0}", 102, 14, 16},
      {"fn main(){io::write(b\"a\").count}", 234, 10, 12},
      {"import std::io fn main(){std::io::write(b\"a\").count}", 234, 25, 28},
      {"import std::io fn main(){io::outcome(1).count}", 231, 29, 36},
      {"import std::io fn main(){let b=[1u8] io::read(b).count}", 225, 46, 47},
      {"import std::io fn main(){let b=[1u16] io::write(b).count}", 208, 48,
       49},
      /* The host's own operations have no name outside of the library. */
      {"fn main(){let mut b=array(u8,2) host_read(b)}", 205, 32, 41},
      {"import std::io fn main(){let b=b\"a\" host_write(b)}", 205, 36, 46},
      {"import std::io fn main(){let b=b\"a\" host_error(b)}", 205, 36, 46},
      {"import std::io fn main(){let b=b\"a\" io::host_write(b)}", 205, 40,
       50}};
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
    Error e = {0};
    source = bad[k].text;
    Program *p = compile((const unsigned char *)source, strlen(source), &e);
    if (p || e.code != bad[k].code || e.at.start != bad[k].start ||
        e.at.end != bad[k].end)
      fprintf(stderr, "E%u %u %u\n", e.code, e.at.start, e.at.end);
    REQUIRE(!p && e.code == bad[k].code && e.at.start == bad[k].start &&
            e.at.end == bad[k].end);
  }
  /* A function of the program may have the name of an operation. */
  List l = {.answers = 0};
  Ran r = run("fn host_write(a){a+1} fn main(){host_write(2)}", &l);
  REQUIRE(r.ok && r.value == 3);
}
/* One field of an instruction that was right. */
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, &p->ir);                                                      \
    bad->field = (val);                                                        \
    if (check_ir(bad) != IR_INVALID) {                                         \
      fprintf(stderr, "accepted mutation at line %d\n", __LINE__);             \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void rules(void) {
  static const char text[] =
      "fn f(v:u8[],m:mut u8[],w:mut u16[],o:own u8[],n:u64,s:mut i8[])->u64{"
      "let x=array(u8,4) let t=m[1..2] let a=len(m) let b=len(v) a+b+n}"
      "fn main()->u64{let mut m=array(u8,2) let mut w=array(u16,2) "
      "let mut s=array(i8,2) f(b\"abc\",m,w,own(u8,3),5,s)}";
  Program *p = build(text), *q = calloc(1, sizeof *q);
  REQUIRE(q);
  IR *bad = &q->ir;
  static const unsigned char op[] = {READ_IN, WRITE_ERR};
  REQUIRE(stream_place(p, 0, op, 2));
  unsigned at[2] = {0}, found = 0, array = 0, window = 0;
  for (unsigned r = 0; r < p->ir.f[0].end; r++) {
    const Inst *i = &p->ir.ins[r];
    if (is_host(i->op))
      at[found++] = r;
    if (i->op == ARRAY)
      array = r;
    if (i->op == SLICE)
      window = r;
  }
  REQUIRE(found == 2 && array && window);
  enum { V, M, W, O, N, S };
  for (unsigned k = 0; k < 2; k++) {
    const unsigned j = at[k];
    BAD(ins[j].arg[0], W); /* elements of another type */
    BAD(ins[j].arg[0], S);
    BAD(ins[j].arg[0], O); /* an owner, a number, storage and a window */
    BAD(ins[j].arg[0], N);
    BAD(ins[j].arg[0], (uint16_t)array);
    BAD(ins[j].arg[0], (uint16_t)window);
    BAD(ins[j].arg[0], (uint16_t)j);
    BAD(ins[j].arg[0], (uint16_t)(j + 1));
    BAD(ins[j].arg[0], UINT16_MAX);
    BAD(ins[j].arg[0], (uint16_t)p->ir.f[1].first);
    BAD(ins[j].n, 0);
    BAD(ins[j].n, 2);
    BAD(ins[j].type, U32);
    BAD(ins[j].type, BOOL);
    BAD(ins[j].type, UNIT);
    BAD(ins[j].type, 0);
    BAD(ins[j].elem, U8);
    BAD(ins[j].target, 1); /* nor is there a stream to choose */
    BAD(ins[j].target, UINT16_MAX);
  }
  BAD(ins[at[0]].arg[0], V); /* a view cannot be read into */
  BAD(ins[at[1]].op, READ_IN);
  ir_copy(bad, &p->ir); /* either may be written */
  bad->ins[at[0]].op = WRITE_OUT;
  bad->ins[at[1]].arg[0] = M;
  REQUIRE(check_ir(bad) == IR_VALID);
  ir_discard(bad);
  free(q);
  release(p);
}
/* A window made before a read shows what is not there any more, as after a
   store. A write leaves it as it is. */
static void windows(void) {
  static const struct {
    const char *text;
    bool stale;
  } cases[] = {
      {"fn f(m:mut u8[])->u64{let t=m[1..2] let a=len(m) a+cast(u64,t[0])}"
       "fn main()->u64{let mut m=array(u8,2) f(m)}",
       true},
      {"fn f(m:mut u8[])->u64{let a=len(m) let t=m[1..2] a+cast(u64,t[0])}"
       "fn main()->u64{let mut m=array(u8,2) f(m)}",
       false},
      {"fn f(m:mut u8[],o:u8[])->u64{let t=o[1..2] let a=len(m) "
       "a+cast(u64,t[0])}"
       "fn main()->u64{let mut m=array(u8,2) f(m,b\"ab\")}",
       false},
      {"fn f(m:mut u8[])->u64{let mut i=0 let mut n=0 while i<2{"
       "let t=m[1..2] n=n+cast(u64,t[0]) let a=len(m) n=n+a i=i+1} n}"
       "fn main()->u64{let mut m=array(u8,2) f(m)}",
       false}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++)
    for (unsigned op = READ_IN; op <= WRITE_ERR; op++) {
      Program *p = build(cases[k].text);
      const unsigned char one[] = {(unsigned char)op};
      REQUIRE(stream_place(p, 0, one, 1) == !(cases[k].stale && op == READ_IN));
      release(p);
    }
}
int main(void) {
  single();
  empty();
  parts();
  effects();
  traps();
  permission();
  fuel();
  naming();
  rules();
  windows();
  return 0;
}
