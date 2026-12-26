/* Computational Core: diagnostics, semantics, limits and hostile EryIR. Spans
   are stated by splitting each source around the expected token. */
#include "../ir_tables.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *s, Error *e) {
  return compile((const unsigned char *)s, strlen(s), e);
}
static void expect_code(int line, const char *s, unsigned code, unsigned a,
                        unsigned b) {
  Error e;
  Program *p = build(s, &e);
  uint64_t v;
  if (p) {
    if (evaluate(p, &v, &e))
      e = (Error){0};
    release(p);
  }
  if (e.code != code || e.at.start != a || e.at.end != b) {
    fprintf(stderr, "line %d: got E%03u %u %u, want E%03u %u %u\n%s\n", line,
            e.code, e.at.start, e.at.end, code, a, b, s);
    exit(1);
  }
}
/* before + token + after must report code exactly at token. */
static void at(int line, unsigned code, const char *before, const char *token,
               const char *after) {
  char s[1024];
  REQUIRE((size_t)snprintf(s, sizeof s, "%s%s%s", before, token, after) <
          sizeof s);
  unsigned a = (unsigned)strlen(before);
  expect_code(line, s, code, a, a + (unsigned)strlen(token));
}
#define AT(code, before, token, after) at(__LINE__, code, before, token, after)
static void value(int line, const char *s, uint64_t want) {
  Error e;
  Program *p = build(s, &e);
  uint64_t got = 0;
  if (!p || !evaluate(p, &got, &e) || got != want) {
    fprintf(stderr, "line %d: E%03u %u %u value %" PRIu64 "\n%s\n", line,
            e.code, e.at.start, e.at.end, got, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
#define M "fn main()->u64{"

static void types(void) {
  AT(208, M "1", "+", "true}");
  AT(208, M "true", "*", "1}");
  AT(208, M "if 1", "==", "true{} 0}");
  AT(208, M "if true", "<", "false{} 0}");
  AT(208, M "if ", "1", "{} 0}");
  AT(208, M "while ", "0", "{} 0}");
  AT(208, M "if ", "!", "1{} 0}");
  AT(208, M "if 1 ", "&&", " true{} 0}");
  AT(208, M "if true ", "||", " 1{} 0}");
  AT(208, M "let x:bool=", "1", " 0}");
  AT(208, M "let mut x=1 x=", "true", " x}");
  AT(208, M "return ", "false", "}");
  AT(208, M, "true", "}");
  AT(208, "fn f(a:bool)->u64{0} " M "f(", "1", ")}");
  AT(208, "fn f()->bool{true} " M "1", "+", "f()}");
  AT(202, "fn main()->", "bool", "{true}");
  AT(202, M "let x:", "i128", "=1 x}");
  AT(202, "fn f(a:", "int", ")->u64{0}");
  AT(101, M "if 1 ", "$", " 2{} 0}");
  AT(101, M "if 1 ", "@", " 2{} 0}");
  AT(102, M "if 1<2", "<", "3{} 0}");
  AT(102, M "if 1==2", "==", "3{} 0}");
  AT(103, M "let ", "if", "=1 0}");
  AT(103, M "let ", "true", "=1 0}");
  AT(102, "fn f(a:u64)->u64{a} " M "if true{", "f", "(1)} 0}");
  AT(102, M "if true{", "1", "} 0}");
  AT(102, M "let x ", "1", "}");
  AT(102, M "let x:u64 ", "x", "}");
  AT(102, M "let mut x ", "x", "}");
  AT(105, M "1 ", "let", " x=1}");
}
static void scope_and_mutation(void) {
  AT(209, M "let x=1 ", "x", "=2 x}");
  AT(209, "fn f(a:u64)->u64{", "a", "=2 a} " M "f(1)}");
  AT(209, "fn f(a:u64)->u64{if true{", "a", "=2} a} " M "f(1)}");
  AT(204, M, "y", "=2 0}");
  AT(204, "fn f()->u64{0} " M, "f", "=2 0}");
  AT(204, M "if true{let t=1} ", "t", "}");
  AT(204, M "if true{}else{let t=1} ", "t", "}");
  AT(204, M "while false{let t=1} ", "t", "}");
  AT(204, M "let mut x=", "x", " x}");
  AT(207, M "let x=1 if true{let ", "x", "=2} x}");
  AT(207, M "let mut x=1 while true{let mut ", "x", "=2} x}");
  VALUE(M "if true{let t=1}else{let t=2} let t=3 t}", 3);
  VALUE(M "let mut s=0 if true{let t=1 s=t} if true{let t=2 s=s*10+t} s}", 12);
}
static void initialization(void) {
  AT(210, M "let mut x:u64 ", "x", "}");
  AT(210, M "let mut x:u64 x=", "x", "+1 x}");
  AT(210, M "let mut x:u64 if true{x=1} ", "x", "}");
  AT(210, M "let mut x:u64 if 1<2{}else{x=1} ", "x", "}");
  AT(210, M "let mut x:u64 while true{x=1} ", "x", "}");
  AT(210, M "let mut x:u64 while false{let y=", "x", "} 0}");
  AT(210, M "let mut x:u64 if true{x=1}else if false{x=2} ", "x", "}");
  AT(210, M "let mut x:u64 while ", "x", "<1{x=1} 0}");
  AT(210, M "let mut i=0 while i<2{let mut t:u64 if i==0{t=1} i=i+", "t",
     "} i}");
  VALUE(M "let mut x:u64 if 1<2{x=1}else{x=2} x}", 1);
  VALUE(M "let mut x:u64 if 1>2{x=1}else{x=2} x}", 2);
  VALUE(M "let mut x:u64 if false{x=1}else if false{x=2}else{x=3} x}", 3);
  VALUE(M "let mut x:u64 if true{return 7}else{x=1} x}", 7);
  VALUE(M "let mut x:u64 if false{x=1}else{return 8} x}", 8);
  VALUE(M "let mut x:u64 x=4 while x<9{x=x+1} x}", 9);
  VALUE(M "let mut b:bool b=false if !b{return 1} 2}", 1);
}
static void control(void) {
  AT(104, M "if true{return 1} ", "}", "");
  AT(104, M "while true{return 1} ", "}", "");
  AT(104, M "let x=1 ", "}", "");
  AT(212, M "return 1 ", "2", "}");
  AT(212, M "return 1 ", "let", " x=1}");
  AT(212, M "if true{return 1 ", "return", " 2} 0}");
  AT(212, M "if true{return 1}else{return 2} ", "3", "}");
  AT(212, M "while true{if true{return 1}else{return 2} ", "return", " 3} 0}");
  VALUE(M "if true{return 1}else{return 2}}", 1);
  VALUE(M "if false{return 1}else if false{return 2}else{return 3}}", 3);
  VALUE(M "return 5}", 5);
  VALUE(M "let mut n=0 while n<0{n=n+1} n}", 0);
  VALUE(M "let mut n=0 while false{n=1/0} n}", 0);
  VALUE(M "let mut i=0 let mut s=0 while i<10{let mut j=0 while j<i{s=s+1 "
          "j=j+1} i=i+1} s}",
        45);
  VALUE(M "let mut i=0 while true{i=i+1 if i==5{return i*i}} 0}", 25);
  VALUE("fn odd(n:u64)->bool{n%2==1} " M
        "let mut i=0 let mut s=0 while i<7{if odd(i){s=s+i} i=i+1} s}",
        9);
  VALUE("fn pick(c:bool,a:u64,b:u64)->u64{if c{return a} b} " M
        "pick(true,1,2)*10+pick(false,1,2)}",
        12);
}
static void arithmetic(void) {
  VALUE(M "2+3*4-10/3%2}", 13);
  VALUE(M "(2+3)*(4-1)}", 15);
  VALUE(M "20-5-5}", 10);
  VALUE(M "100/5/2}", 10);
  VALUE(M "18446744073709551615*1}", UINT64_MAX);
  VALUE(M "4294967295*4294967297}", UINT64_MAX);
  VALUE(M "18446744073709551615/18446744073709551615}", 1);
  VALUE(M "18446744073709551615%10}", 5);
  VALUE(M "0*18446744073709551615}", 0);
  VALUE(M "if 1==1&&1!=2&&1<2&&2<=2&&3>2&&3>=3{return 1} 0}", 1);
  VALUE(M "if 1!=1||1<1||2<1||3<=2||2>2||2>=3{return 1} 0}", 0);
  AT(401, M "1", "-", "2}");
  AT(401, M "4294967296", "*", "4294967296}");
  AT(401, M "18446744073709551615", "+", "1}");
  AT(402, M "1", "/", "0}");
  AT(402, M "0", "%", "0}");
  /* The left operand traps before the right one is evaluated. */
  AT(402, M "(1", "/", "0)+(0-1)}");
  AT(401, M "(0", "-", "1)+(1/0)}");
  AT(402, "fn f(a:u64,b:u64)->u64{a} " M "f(1", "/", "0,0-1)}");
  /* Unused initializers still run. */
  AT(402, M "let x=1", "/", "0 0}");
}
static void short_circuit(void) {
  VALUE(M "if false&&1/0==0{return 1} 0}", 0);
  VALUE(M "if true||1/0==0{return 1} 0}", 1);
  VALUE(M "if false&&(0-1==0||1/0==0){return 1} 0}", 0);
  AT(402, M "if true&&1", "/", "0==0{} 0}");
  AT(402, M "if false||1", "/", "0==0{} 0}");
  AT(402, M "if 1", "/", "0==0&&false{} 0}");
  VALUE(M "let a=true let b=false let c=a&&!b||b&&1/0==0 if c{return 1} 0}", 1);
  /* A value computed before a short circuit survives it. */
  VALUE("fn f(a:u64,b:bool)->u64{if b{return a+1} a} " M
        "f(40,true&&!false)+f(1,false||false)}",
        42);
  VALUE(M "let mut i=0 while i<10&&i*i<20{i=i+1} i}", 5);
}
static void append(char *s, size_t cap, const char *piece, unsigned n) {
  size_t used = strlen(s), len = strlen(piece);
  for (unsigned j = 0; j < n; j++) {
    REQUIRE(used + len < cap);
    memcpy(s + used, piece, len + 1);
    used += len;
  }
}
static void compiles(int line, const char *s, unsigned code) {
  Error e;
  Program *p = build(s, &e);
  if (e.code != code || !p != (code != 0)) {
    fprintf(stderr, "line %d: got E%03u want E%03u\n", line, e.code, code);
    exit(1);
  }
  release(p);
}
static void nested(const char *open, const char *mid, const char *close,
                   unsigned n, const char *head, const char *tail,
                   unsigned code) {
  static char s[8192];
  s[0] = 0;
  append(s, sizeof s, head, 1);
  append(s, sizeof s, open, n);
  append(s, sizeof s, mid, 1);
  append(s, sizeof s, close, n);
  append(s, sizeof s, tail, 1);
  compiles(__LINE__, s, code);
}
static void limits(void) {
  static char s[BYTES + 1];
  nested("(", "1", ")", NEST, M, "}", 0);
  nested("(", "1", ")", NEST + 1, M, "}", 2);
  nested("!", "true", "", NEST, M "if ", "{} 0}", 0);
  nested("!", "true", "", NEST + 1, M "if ", "{} 0}", 2);
  nested("if true{", "", "}", NEST, M, "0}", 0);
  nested("if true{", "", "}", NEST + 1, M, "0}", 2);
  nested("while false{", "", "}", NEST, M, "0}", 0);
  nested("while false{", "", "}", NEST + 1, M, "0}", 2);
  nested("else if true{}", "", "", NEST - 1, M "if true{}", "0}", 0);
  nested("else if true{}", "", "", NEST, M "if true{}", "0}", 2);

  /* Entry, two blocks per if and three per while. */
  strcpy(s, M);
  append(s, sizeof s, "if true{}", (BLOCKS - 4) / 2);
  append(s, sizeof s, "while false{}0}", 1);
  compiles(__LINE__, s, 0);
  strcpy(s, M);
  append(s, sizeof s, "if true{}", BLOCKS / 2);
  append(s, sizeof s, "0}", 1);
  compiles(__LINE__, s, 2);

  /* 93 * 33 + 2 + 1 instructions is exactly the limit. */
  for (unsigned extra = 0; extra < 2; extra++) {
    strcpy(s, M);
    for (unsigned j = 0; j < 93; j++) {
      snprintf(s + strlen(s), sizeof s - strlen(s), "let v%u=", j);
      append(s, sizeof s, "!", 32);
      append(s, sizeof s, "true ", 1);
    }
    append(s, sizeof s, extra ? "let w=!!true 0}" : "let w=!true 0}", 1);
    compiles(__LINE__, s, extra ? 2 : 0);
  }

  /* Uninitialized declarations consume slots but no atoms. */
  for (unsigned extra = 0; extra < 2; extra++) {
    strcpy(s, M);
    size_t used = strlen(s);
    for (unsigned j = 0; j < SLOTS + extra; j++) {
      if (j % 1024 == 0)
        used += (size_t)snprintf(s + used, sizeof s - used, "%sif true{",
                                 j ? "}" : "");
      used += (size_t)snprintf(s + used, sizeof s - used, "let mut %c%c:u64 ",
                               "abcdeghjklmnopqrs"[j % 1024 / 63],
                               "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrst"
                               "uvwxyz0123456789_"[j % 1024 % 63]);
      REQUIRE(used < sizeof s);
    }
    append(s, sizeof s, "}0}", 1);
    compiles(__LINE__, s, extra ? 2 : 0);
  }
}
/* 9n + 9 units for the loop, plus one for each padding binding. */
static Program *counter(unsigned n, unsigned pad) {
  char s[256];
  snprintf(s, sizeof s, M "%s let mut i=0 while i<%u{i=i+1} i}",
           pad == 1   ? "let p=0"
           : pad == 2 ? "let p=0 let q=0"
                      : "",
           n);
  Error e;
  Program *p = build(s, &e);
  REQUIRE(p);
  return p;
}
static void fuel(void) {
  Error e;
  uint64_t v;
  Program *p = counter(3, 0);
  REQUIRE(evaluate_fuel(p, 36, &v, &e) && v == 3);
  REQUIRE(!evaluate_fuel(p, 35, &v, &e) && e.code == 3);
  REQUIRE(!evaluate_fuel(p, 0, &v, &e) && e.code == 3);
  release(p);
  _Static_assert((FUEL - 10) % 9 == 0, "the counter cannot reach the budget");
  unsigned n = (FUEL - 10) / 9;
  p = counter(n, 1);
  REQUIRE(evaluate(p, &v, &e) && v == n);
  release(p);
  p = counter(n, 2);
  REQUIRE(!evaluate(p, &v, &e) && e.code == 3 && e.at.end > e.at.start);
  release(p);
  p = build(M "while true{} 0}", &e);
  /* One entry jump, then three units per iteration: the next is `true`. */
  REQUIRE(p && !evaluate(p, &v, &e) && e.code == 3 && e.at.start == 21 &&
          e.at.end == 25);
  release(p);
}

/* Hostile EryIR: every targeted mutation must be rejected. */
static const char *const shape =
    "fn pick(c:bool,a:u64)->u64{if c{return a} 0} "
    "fn main()->u64{let mut x:u64 if 1<2{x=pick(true,5)}else{x=1+2} "
    "let mut i=0 while i<2{i=i+1} x+i}";
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
  exit(1);
}
static unsigned boolean(const IR *r) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == CONSTANT && r->ins[j].type == BOOL)
      return j;
  fputs("missing constant\n", stderr);
  exit(1);
}
static unsigned branch(const IR *r, unsigned function) {
  for (unsigned b = r->f[function].block; b < r->f[function].block_end; b++)
    if (r->blocks[b].term == BRANCH)
      return b;
  fputs("missing branch\n", stderr);
  exit(1);
}
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, good);                                                              \
    bad->field = (val);                                                        \
    if (validate(bad)) {                                                       \
      fprintf(stderr, "accepted mutation at line %d\n", __LINE__);             \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void malformed_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  REQUIRE(p);
  const IR *good = &p->ir;
  IR *bad = calloc(1, sizeof *bad);
  REQUIRE(bad && validate(good));
  const Function *m = &good->f[1];
  unsigned br = branch(good, 1), entry_block = m->block;
  unsigned call_at = find(good, CALL, 0), load = find(good, LOAD, 0),
           st = find(good, STORE, 0), add_at = find(good, ADD, 0),
           lt = find(good, LT, 0), lit = find(good, CONSTANT, 1);
  /* Terminators and targets. */
  BAD(blocks[br].term, 0);
  BAD(blocks[br].term, 9);
  BAD(blocks[br].to, (uint16_t)entry_block);
  BAD(blocks[br].to, 0);
  BAD(blocks[br].other, (uint16_t)good->nb);
  BAD(blocks[br].to, good->blocks[br].other); /* leaves a block unreachable */
  BAD(blocks[br].value, good->ins[add_at].arg[0]); /* u64 condition */
  BAD(blocks[br].value, (uint16_t)add_at);         /* later, other branch */
  BAD(blocks[br].at.end, 0);
  BAD(blocks[br].end, good->count + 1);
  BAD(blocks[br].first, good->blocks[br].first + 1);
  BAD(blocks[m->block_end - 1].value, (uint16_t)lt); /* bool returned as u64 */
  BAD(blocks[m->block_end - 1].term, JUMP);
  /* Types, operands and dominance. */
  BAD(ins[add_at].arg[0], (uint16_t)lt);
  BAD(ins[add_at].arg[0], 0); /* another function */
  BAD(ins[add_at].arg[0], (uint16_t)st);
  BAD(ins[add_at].arg[0], (uint16_t)add_at);
  BAD(ins[add_at].arg[1], (uint16_t)call_at); /* other branch */
  BAD(ins[add_at].arg[1], OPS);
  BAD(ins[add_at].n, 1);
  BAD(ins[add_at].n, 200);
  BAD(ins[add_at].type, BOOL);
  BAD(ins[add_at].op, 0);
  BAD(ins[add_at].op, 99);
  BAD(ins[add_at].op, PARAM);
  BAD(ins[lt].type, U64);
  BAD(ins[lit].type, 0);
  BAD(ins[lit].n, 1);
  BAD(ins[lit].at.start, BYTES);
  BAD(ins[boolean(good)].value, 2);
  /* Slots. */
  BAD(ins[load].target, 0 + SLOTS - 1);
  BAD(ins[load].type, BOOL);
  BAD(ins[load].n, 1);
  BAD(ins[st].type, U64);
  BAD(ins[st].n, 0);
  BAD(ins[st].arg[0], (uint16_t)lt);
  BAD(slots[m->slot], 0);
  BAD(slots[m->slot], BOOL);
  /* A load on a path with no store: x = 1 + 2 becomes a store elsewhere. */
  BAD(ins[find(good, STORE, 1)].target, (uint16_t)(m->slot_end - 1));
  /* Calls. */
  BAD(ins[call_at].target, 1);
  BAD(ins[call_at].n, 1);
  BAD(ins[call_at].type, BOOL);
  BAD(ins[call_at].arg[0], good->ins[call_at].arg[1]);
  BAD(ins[good->f[0].first].type, U64); /* parameter type */
  /* Headers. */
  BAD(main_id, 0);
  BAD(main_id, FUNCS);
  BAD(f[1].returns, BOOL);
  BAD(f[0].returns, 0);
  BAD(f[0].arity, 1);
  BAD(f[1].block, 0);
  BAD(f[1].block_end, BLOCKS + 1);
  BAD(f[1].slot, 1);
  BAD(f[1].slot_end, SLOTS + 1);
  BAD(f[1].first, 0);
  BAD(f[1].end, good->count - 1);
  BAD(f[1].symbol, good->f[0].symbol);
  BAD(nf, FUNCS + 1);
  BAD(nb, BLOCKS + 1);
  BAD(nb, good->nb - 1);
  BAD(ns, SLOTS + 1);
  BAD(ns, good->ns + 1);
  BAD(count, OPS + 1);
  BAD(terms, 0);
  BAD(terms, TERMS + 1);
  ir_discard(bad);
  free(bad);
  release(p);
}
static uint64_t seed = 29;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
/* Random field mutations. Whatever the validator accepts must interpret and
   emit without memory errors, which the sanitizer build observes. */
static void random_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  Program *q = calloc(1, sizeof *q);
  FILE *sink = tmpfile();
  REQUIRE(p && q && sink);
  unsigned accepted = 0;
  for (unsigned n = 0; n < 20000; n++) {
    ir_copy(&q->ir, &p->ir);
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(48) : pick(70000);
      switch (pick(11)) {
      case 0:
        i->op = (unsigned char)x;
        break;
      case 1:
        i->type = (unsigned char)(x % 4);
        break;
      case 2:
        i->n = (unsigned char)x;
        break;
      case 3:
        i->target = (uint16_t)x;
        break;
      case 4:
        i->arg[pick(2)] = (uint16_t)x;
        break;
      case 5:
        b->term = (unsigned char)(x % 5);
        break;
      case 6:
        b->value = (uint16_t)x;
        break;
      case 7:
        b->to = (uint16_t)x;
        break;
      case 8:
        b->other = (uint16_t)x;
        break;
      case 9:
        r->slots[pick(r->ns)] = (unsigned char)(x % 4);
        break;
      default:
        if (pick(2))
          b->first = x;
        else
          b->end = x;
      }
    }
    if (validate(r)) {
      uint64_t v;
      accepted++;
      if (!evaluate_fuel(q, 2000, &v, &e))
        REQUIRE(e.code == 3 || e.code == 401 || e.code == 402 ||
                lacks_arguments(q, &e));
      rewind(sink);
      REQUIRE(emit_c(q, sink));
    }
  }
  REQUIRE(accepted > 0 && accepted < 20000);
  REQUIRE(!fclose(sink));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
/* Random source edits must yield a program or a diagnostic inside the file. */
static void random_source(void) {
  static const char *const pieces[] = {
      " ",   "if", "else", "while", "return", "let", "mut", "true", "bool",
      "u64", "x",  "i",    "pick",  "(",      ")",   "{",   "}",    "=",
      "==",  "!",  "&&",   "||",    "<",      "-",   "*",   "/",    "%",
      ":",   ",",  "0",    "->",    "fn",     "&",   "\xff"};
  for (unsigned n = 0; n < 20000; n++) {
    char s[512];
    strcpy(s, shape);
    for (unsigned edits = 1 + pick(4); edits; edits--) {
      size_t len = strlen(s), from = pick((unsigned)len + 1), drop = pick(8),
             rest = from + drop < len ? from + drop : len;
      const char *add = pieces[pick(sizeof pieces / sizeof *pieces)];
      size_t added = strlen(add);
      REQUIRE(len + added < sizeof s);
      memmove(s + from + added, s + rest, len - rest + 1);
      memcpy(s + from, add, added);
    }
    Error e;
    Program *p = build(s, &e);
    if (p) {
      uint64_t v;
      if (!evaluate_fuel(p, 2000, &v, &e))
        REQUIRE(e.code == 3 || e.code == 401 || e.code == 402);
      release(p);
    } else
      REQUIRE(e.code && e.code != 301 && e.at.start <= e.at.end &&
              e.at.end <= strlen(s));
  }
}
int main(void) {
  types();
  scope_and_mutation();
  initialization();
  control();
  arithmetic();
  short_circuit();
  limits();
  fuel();
  malformed_ir();
  random_ir();
  random_source();
  return 0;
}
