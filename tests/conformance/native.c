/* The native backend: every operation at the edges of every width, the calling
   convention seen from both sides, frames of every size, what is refused, the
   limits, and the same bytes every time. The expected results come from wide.h,
   which shares no method with the compiler. Code runs in this process on Linux
   on x86-64 and is only emitted elsewhere. */
#include "backend/native/native.h"
#include "../differential/run.h"
#include "../differential/wide.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n", __LINE__, #x, text);         \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static char text[BYTES + 1];
static size_t length;
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text + length, sizeof text - length, format, args);
  va_end(args);
  REQUIRE(n >= 0 && (size_t)n < sizeof text - length);
  length += (size_t)n;
}
static Program *build(void) {
  Error e = {0};
  Program *p = compile((const unsigned char *)text, length, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
static void emit(const Program *p, Object *o) {
  Error e = {0};
  bool ok = emit_native(p, find_target("x86_64-linux"), o, &e);
  if (!ok)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(ok && o->size);
}
#if RUNS_NATIVE
static Loaded loaded;
#endif
static unsigned long calls;

/* Values at the edges of a type, as patterns. */
static unsigned edges(const Kind *k, uint64_t *v) {
  static const uint64_t small[] = {0, 1, 2, 3, 7, 10, 100, 127};
  uint64_t top = UINT64_MAX >> (64 - k->bits + k->sign);
  unsigned n = 0;
  for (unsigned i = 0; i < sizeof small / sizeof *small; i++)
    v[n++] = small[i];
  v[n++] = top;
  v[n++] = top - 1;
  v[n++] = top / 2;
  v[n++] = top / 2 + 1;
  for (unsigned bits = 8; bits < k->bits; bits *= 2) {
    v[n++] = (UINT64_C(1) << bits) - 1;
    v[n++] = UINT64_C(1) << bits;
    v[n++] = (UINT64_C(1) << (bits - 1)) - 1;
    v[n++] = UINT64_C(1) << (bits - 1);
  }
  if (k->sign)
    for (unsigned i = 0, all = n; i < all; i++)
      v[n++] = ~v[i];
  return n;
}
enum { EDGES = 48 };
typedef struct {
  Operation op;
  const char *before, *token, *between, *after;
} Form;
static const Form forms[] = {{W_ADD, "a", "+", "b", ""},
                             {W_SUB, "a", "-", "b", ""},
                             {W_MUL, "a", "*", "b", ""},
                             {W_DIV, "a", "/", "b", ""},
                             {W_REM, "a", "%", "b", ""},
                             {W_AND, "a", "&", "b", ""},
                             {W_OR, "a", "|", "b", ""},
                             {W_XOR, "a", "^", "b", ""},
                             {W_WADD, "", "wrapping_add", "(a,b", ")"},
                             {W_WSUB, "", "wrapping_sub", "(a,b", ")"},
                             {W_WMUL, "", "wrapping_mul", "(a,b", ")"},
                             {W_SHL, "a", "<<", "b", ""},
                             {W_SHR, "a", ">>", "b", ""},
                             {W_EQ, "a", "==", "b", ""},
                             {W_NE, "a", "!=", "b", ""},
                             {W_LT, "a", "<", "b", ""},
                             {W_LE, "a", "<=", "b", ""},
                             {W_GT, "a", ">", "b", ""},
                             {W_GE, "a", ">=", "b", ""}};
enum { FORMS = sizeof forms / sizeof *forms };
static Span spans[FUNCS];
/* An operand is the parameter or a constant. */
static void operand(const char *part, const char *name, const Kind *k,
                    const uint64_t *constant) {
  for (; *part; part++)
    if (*part != *name || !constant)
      say("%c", *part);
    else if (k->sign && *constant >> 63)
      say("-%" PRIu64 "%s", 0 - *constant, k->name);
    else
      say("%" PRIu64 "%s", *constant, k->name);
}
/* A function for one operation, with either operand fixed. When `branch` a
   comparison decides an `if` and is not a value. */
static void form(unsigned at, const Form *f, const Kind *k, const uint64_t *a,
                 const uint64_t *b, bool branch) {
  const Kind *count = f->op == W_SHL || f->op == W_SHR ? &kinds[U64K] : k;
  bool truth = f->op >= W_EQ && f->op <= W_GE;
  say("fn f%u(a:%s,b:%s)->%s{%s", at, k->name, count->name,
      truth ? "bool" : k->name, branch ? "if " : "return ");
  operand(f->before, "a", k, a);
  say(*f->before ? " " : "");
  spans[at].start = (unsigned)length;
  say("%s", f->token);
  spans[at].end = (unsigned)length;
  say(*f->before ? " " : "");
  if (*f->before)
    operand(f->between, "b", count, b);
  else {
    say("(");
    operand("a", "a", k, a);
    say(",");
    operand("b", "b", k, b);
  }
  say("%s%s}\n", f->after, branch ? "{return true} false" : "");
}
#if RUNS_NATIVE
static void agree(unsigned at, uint64_t a, uint64_t b, unsigned code,
                  uint64_t want) {
  uint64_t arguments[8] = {a, b, 0, 0, 0, 0, 0, 0};
  Outcome o = run_call(&loaded, loaded.entry[at], arguments);
  calls++;
  if (o.broken || o.trapped != (code != 0) ||
      (code ? o.code != code || o.start != spans[at].start ||
                  o.end != spans[at].end || o.module
            : o.value != want)) {
    fprintf(stderr,
            "f%u(%" PRIx64 ",%" PRIx64 "): E%u %u %u %" PRIx64
            ", expected E%u %" PRIx64 "\n",
            at, a, b, o.code, o.start, o.end, o.value, code, want);
    exit(1);
  }
}
#endif
static void load(void) {
  say("fn main()->u64{0}\n");
  Program *p = build();
  Object o;
  emit(p, &o);
#if RUNS_NATIVE
  REQUIRE(run_load(&loaded, &o, NULL, 0));
#endif
  free_object(&o);
  release(p);
}
/* Both operands in registers, over the edges, and over all pairs of 8 bits. */
static void variables(const Kind *k) {
  length = 0;
  for (unsigned f = 0; f < FORMS; f++) {
    form(2 * f, &forms[f], k, NULL, NULL, false);
    form(2 * f + 1, &forms[f], k, NULL, NULL,
         forms[f].op >= W_EQ && forms[f].op <= W_GE);
  }
  load();
#if RUNS_NATIVE
  uint64_t v[256], w[EDGES];
  unsigned n = edges(k, v);
  if (k->bits == 8)
    for (n = 0; n < 256; n++)
      v[n] = k->sign && n > 127 ? n | ~UINT64_C(255) : n;
  for (unsigned f = 0; f < FORMS; f++) {
    bool shift = forms[f].op == W_SHL || forms[f].op == W_SHR;
    unsigned m = n;
    if (shift) { /* counts around every power of two, and far too large */
      m = 0;
      for (uint64_t c = 0; c < 70; c += c < 9 || c > 60 ? 1 : 5)
        w[m++] = c;
      w[m++] = 256;
      w[m++] = UINT64_C(1) << 32;
      w[m++] = UINT64_MAX;
    }
    for (unsigned i = 0; i < n; i++)
      for (unsigned j = 0; j < m; j++) {
        uint64_t b = shift ? w[j] : v[j], want = 0;
        unsigned code = oracle_apply(forms[f].op, k, v[i], b, &want);
        agree(2 * f, v[i], b, code, want);
        agree(2 * f + 1, v[i], b, code, want);
      }
  }
#endif
}
/* One operand written as a constant, which instructions may carry. */
static void constants(const Kind *k) {
  uint64_t v[EDGES], counts[] = {0, 1, 7, 8, 31, 32, 63, 64};
  unsigned n = edges(k, v);
  for (unsigned f = 0; f < FORMS; f++) {
    bool shift = forms[f].op == W_SHL || forms[f].op == W_SHR,
         truth = forms[f].op >= W_EQ && forms[f].op <= W_GE;
    unsigned m = shift ? sizeof counts / sizeof *counts : n;
    for (unsigned from = 0; from < m || from < n; from += 20) {
      length = 0;
      for (unsigned j = from; j < from + 20; j++) {
        const uint64_t *right = shift ? counts : v;
        form(3 * (j - from), &forms[f], k, NULL, &right[j % m], truth && j % 2);
        form(3 * (j - from) + 1, &forms[f], k, &v[j % n], NULL, truth && j % 2);
        form(3 * (j - from) + 2, &forms[f], k, &v[j % n], &right[(j * 7) % m],
             false);
      }
      load();
#if RUNS_NATIVE
      for (unsigned j = from; j < from + 20; j++) {
        const uint64_t *right = shift ? counts : v;
        uint64_t want = 0;
        for (unsigned i = 0; i < n; i++) {
          unsigned code =
              oracle_apply(forms[f].op, k, v[i], right[j % m], &want);
          agree(3 * (j - from), v[i], 5, code, want);
        }
        for (unsigned i = 0; i < m; i++) {
          unsigned code =
              oracle_apply(forms[f].op, k, v[j % n], right[i], &want);
          agree(3 * (j - from) + 1, 5, right[i], code, want);
        }
        unsigned code =
            oracle_apply(forms[f].op, k, v[j % n], right[(j * 7) % m], &want);
        agree(3 * (j - from) + 2, 5, 5, code, want);
      }
#endif
    }
  }
}
/* Conversions to every type, and the operations on one operand. */
static void single(unsigned from) {
  const Kind *k = &kinds[from];
  length = 0;
  for (unsigned to = 0; to < KINDS; to++) {
    say("fn f%u(a:%s)->%s{", to, k->name, kinds[to].name);
    spans[to] = (Span){(unsigned)length, (unsigned)length + 4};
    say("cast(%s,a)}\n", kinds[to].name);
  }
  say("fn f8(a:%s)->%s{~a}\n", k->name, k->name);
  say("fn f9(a:bool)->bool{!a}\n");
  if (k->sign) {
    say("fn f10(a:%s)->%s{return ", k->name, k->name);
    spans[10] = (Span){(unsigned)length, (unsigned)length + 1};
    say("-a}\n");
  }
  load();
#if RUNS_NATIVE
  uint64_t v[256], want = 0;
  unsigned n = edges(k, v);
  for (unsigned i = 0; i < n; i++) {
    for (unsigned to = 0; to < KINDS; to++) {
      unsigned code = oracle_cast(k, &kinds[to], v[i], &want);
      agree(to, v[i], 0, code, want);
    }
    unsigned code = oracle_apply(W_NOT, k, v[i], 0, &want);
    agree(8, v[i], 0, code, want);
    if (k->sign) {
      code = oracle_apply(W_NEG, k, v[i], 0, &want);
      agree(10, v[i], 0, code, want);
    }
  }
  agree(9, 0, 0, 0, 1);
  agree(9, 1, 0, 0, 0);
#endif
}
/* Division of every width by constants, which the backend turns into products
   and shifts. */
static void divisions(void) {
  uint64_t seed = 7;
  for (unsigned round = 0; round < 60; round++)
    for (unsigned t = 0; t < KINDS; t++) {
      const Kind *k = &kinds[t];
      static const Form ops[] = {{W_DIV, "a", "/", "b", ""},
                                 {W_REM, "a", "%", "b", ""}};
      uint64_t top = UINT64_MAX >> (64 - k->bits + k->sign), d[24];
      length = 0;
      for (unsigned j = 0; j < 24; j++) {
        seed = seed * UINT64_C(6364136223846793005) + 1;
        d[j] = (seed ^ seed >> 31) >> (seed >> 58) & top;
        d[j] += !d[j];
        form(2 * j, &ops[0], k, NULL, &d[j], false);
        form(2 * j + 1, &ops[1], k, NULL, &d[j], false);
      }
      load();
#if RUNS_NATIVE
      for (unsigned j = 0; j < 24; j++) {
        /* Around multiples of the divisor, where a quotient changes. */
        uint64_t many = top / d[j], near[] = {many, many / 2, many / 3, 1};
        for (unsigned i = 0; i < 12; i++) {
          uint64_t a = (near[i / 3] * d[j] + i % 3 - 1) & top, want = 0;
          for (unsigned o = 0; o < 2; o++) {
            unsigned code = oracle_apply(ops[o].op, k, a, d[j], &want);
            agree(2 * j + o, a, 9, code, want);
          }
        }
      }
#endif
    }
}

#if RUNS_NATIVE
/* A callee that notes its arguments and the alignment of the stack, and leaves
   every register that it may change changed. */
uint64_t noted[9];
void note(void);
__asm__(".text\n.globl note\n.type note,@function\nnote:\n"
        "lea noted(%rip),%rax\n"
        "mov %rdi,(%rax)\nmov %rsi,8(%rax)\nmov %rdx,16(%rax)\n"
        "mov %rcx,24(%rax)\nmov %r8,32(%rax)\nmov %r9,40(%rax)\n"
        "mov 8(%rsp),%rcx\nmov %rcx,48(%rax)\n"
        "mov 16(%rsp),%rcx\nmov %rcx,56(%rax)\n"
        "mov %rsp,64(%rax)\n"
        "mov $0x5a5a5a5a5a5a5a5a,%rcx\nmov %rcx,%rdx\nmov %rcx,%rsi\n"
        "mov %rcx,%rdi\nmov %rcx,%r8\nmov %rcx,%r9\nmov %rcx,%r10\n"
        "mov %rcx,%r11\nmov %rcx,8(%rsp)\nmov %rcx,16(%rsp)\n"
        "mov $77,%eax\nret\n.size note,.-note\n");
#endif
/* `live` values that live across a call with eight arguments, for frames from
   nothing to all the values a function may have. */
static void pressure(unsigned live) {
  length = 0;
  say("fn g(a:u64,b:i8,c:u16,d:i32,e:bool,f:i64,h:u8,i:i16)->u64{"
      "wrapping_add(wrapping_mul(a,3),cast(u64,h))}\n"
      "fn f(a:u64)->u64{");
  for (unsigned k = 0; k < live; k++)
    say("let v%u=wrapping_mul(a,%u) ", k, 2 * k + 3);
  say("let r=g(a,-7i8,65535u16,-2147483648i32,true,-1i64,200u8,-300i16) "
      "let mut s=r ");
  for (unsigned k = 0; k < live; k++)
    say("s=wrapping_mul(s^v%u,31) ", k);
  say("s}\n");
  load();
#if RUNS_NATIVE
  uint64_t arguments[8] = {UINT64_C(0x123456789abcdef1)}, a = arguments[0];
  for (unsigned replaced = 0; replaced < 2; replaced++) {
    void (*routine)(void) = note;
    const void *callee;
    memcpy(&callee, &routine, sizeof callee);
    length = strlen(text);
    Program *p = build();
    Object o;
    emit(p, &o);
    REQUIRE(run_load(&loaded, &o, &callee, replaced));
    free_object(&o);
    release(p);
    memset(noted, 0, sizeof noted);
    Outcome out = run_call(&loaded, loaded.entry[1], arguments);
    uint64_t s = replaced ? 77 : a * 3 + 200;
    for (unsigned k = 0; k < live; k++)
      s = (s ^ a * (2 * k + 3)) * 31;
    REQUIRE(!out.trapped && !out.broken && out.value == s);
    if (replaced) {
      const uint64_t want[8] = {
          a, 0 - UINT64_C(7), 65535, 0 - UINT64_C(2147483648),
          1, UINT64_MAX,      200,   0 - UINT64_C(300)};
      REQUIRE(!memcmp(noted, want, sizeof want) && noted[8] % 16 == 8);
    }
    calls++;
  }
#endif
}
/* As many values at once as the names that a function may use allow, and beyond
   them the operands that wait for `deep` nested calls. Together they take a
   frame of more than a page. */
static void crowd(unsigned live, unsigned deep) {
  length = 0;
  say("fn g(a:u64,b:u64,c:u64,d:u64,e:u64,f:u64,h:u64,i:u64)->u64{b^i}\n"
      "fn f(p0:u64,p1:u64,p2:u64,p3:u64,p4:u64,p5:u64,p6:u64,p7:u64)->u64{");
  for (unsigned k = 0; k < live; k++)
    say("let v%u=~p%u ", k, k % 8);
  say("let r=g(p7,p6,p5,p4,p3,p2,p1,");
  for (unsigned k = 0; k < deep; k++)
    say("g(~p%u,~p%u,~p1,~p2,~p3,~p4,~p5,", k % 7, k % 8);
  say("p0");
  for (unsigned k = 0; k < deep; k++)
    say(")");
  say(") r");
  for (unsigned k = 0; k + 8 < live; k += 2)
    say("^v%u&v%u", k, (k * 7 + 9) % live);
  say("^p0^p1^p2^p3^p4^p5^p6^p7}\n");
  load();
#if RUNS_NATIVE
  uint64_t p[8], want = 0;
  for (unsigned k = 0; k < 8; k++)
    p[k] = UINT64_C(0x9e3779b97f4a7c15) * (k + 3);
  for (unsigned k = 0; k < 8; k++)
    want ^= p[k];
  want ^= p[0] ^ p[6]; /* r */
  for (unsigned k = 0; k < deep; k++)
    want ^= ~p[k % 8];
  for (unsigned k = 0; k + 8 < live; k += 2)
    want ^= ~p[k % 8] & ~p[(k * 7 + 9) % live % 8];
  Outcome o = run_call(&loaded, loaded.entry[1], p);
  REQUIRE(!o.trapped && !o.broken && o.value == want);
  calls++;
  /* sub rsp, 4096 and mov [rsp], rax: each page is touched as it is taken. */
  static const unsigned char page[] = {0x48, 0x81, 0xec, 0,    0x10, 0,
                                       0,    0x48, 0x89, 0x04, 0x24};
  bool found = false;
  for (size_t k = 0; k + sizeof page < loaded.size; k++)
    found |= !memcmp(loaded.text + k, page, sizeof page);
  REQUIRE(found || !deep);
#endif
}
/* A variable read before it is written and used after. */
static void old_values(void) {
  length = 0;
  say("fn f(a:u64,b:u64)->u64{let mut x=a let mut y=b let t=x x=y y=t "
      "x*10+y}");
  load();
#if RUNS_NATIVE
  uint64_t arguments[8] = {3, 4};
  Outcome o = run_call(&loaded, loaded.entry[0], arguments);
  REQUIRE(!o.trapped && !o.broken && o.value == 43);
#endif
}
/* Every parameter arrives, whatever its place, and may be the result. */
static void parameters(void) {
  static const char *const type[8] = {"u64",  "i8",  "u16", "i32",
                                      "bool", "i64", "u8",  "i16"};
  static const uint64_t value[8] = {
      UINT64_MAX, 0 - UINT64_C(128), 65535, 0 - UINT64_C(2147483648),
      1,          UINT64_C(1) << 63, 255,   0 - UINT64_C(32768)};
  for (unsigned used = 1; used <= 8; used++) {
    length = 0;
    for (unsigned r = 0; r < used; r++) {
      say("fn f%u(", r);
      for (unsigned k = 0; k < used; k++)
        say("%sp%u:%s", k ? "," : "", k, type[k]);
      say(")->%s{p%u}\n", type[r], r);
    }
    load();
#if RUNS_NATIVE
    for (unsigned r = 0; r < used; r++) {
      Outcome o = run_call(&loaded, loaded.entry[r], value);
      REQUIRE(!o.trapped && !o.broken && o.value == value[r]);
      calls++;
    }
#endif
  }
#if !RUNS_NATIVE
  (void)value;
#endif
}

/* A program that the profile does not cover leaves a diagnostic and nothing
   else, and still has its C. */
static void outside(const char *source, const char *token, unsigned bytes) {
  length = 0;
  say("%s", source);
  Program *p = build();
  Object o = {(unsigned char *)text, 1};
  Error e = {0};
  REQUIRE(!emit_native(p, find_target("x86_64-linux"), &o, &e));
  REQUIRE(e.code == 504 && !o.bytes && !o.size);
  const char *at = strstr(source, token);
  REQUIRE(at && e.at.start == (unsigned)(at - source) &&
          e.at.end == e.at.start + bytes);
  FILE *f = tmpfile();
  REQUIRE(f && emit_c(p, f) && !fclose(f));
  release(p);
}
static void refusals(void) {
  outside("fn main()->u64{let a=[1,2] a[0]}", "[", 1);
  outside("fn main()->u64{let a=array(4) a[0]}", "array", 5);
  outside("fn main()->u64{region{let a=alloc(3) return len(a)}}", "region", 6);
  outside("fn main()->u64{let a=own(3) len(a)}", "own", 3);
  outside("fn f(a:u8[])->u64{len(a)}fn main()->u64{1}", "a:", 1);
  outside("fn f(a:mut u8[])->u64{a[0]=1u8 1}fn main()->u64{1}", "a:", 1);
  outside("fn f(a:own u8[])->u64{len(a)}fn main()->u64{1}", "a:", 1);
  outside("fn f()->own u8[]{own(u8,1)}fn main()->u64{1}", "f()", 1);
  outside("struct P{x:u8}fn main()->u64{let p=P{x:1u8} cast(u64,p.x)}", "P{x:1",
          1);
  outside("struct P{x:u8}fn f(q:P)->u64{1}fn main()->u64{1}", "q:", 1);
  outside("struct P{x:u8}fn f()->P{P{x:1u8}}fn main()->u64{1}", "f()", 1);
  outside("enum E:u8{A=1}fn main()->u64{let e=E::A 1}", "E::A", 1);
  outside("enum E:u8{A=1}fn f(q:E)->u64{1}fn main()->u64{1}", "q:", 1);
}
static void targets(void) {
  length = 0;
  say("fn main()->u64{sizeof(u32)}");
  Program *p = build();
  Object o;
  Error e;
  REQUIRE(!find_target("") && !find_target("x86_64") &&
          !find_target("x86_64-linux "));
  static const char *const known[] = {"aarch64-linux", "x86_64-macos",
                                      "aarch64-macos"};
  for (unsigned k = 0; k < 3; k++) {
    const Target *t = find_target(known[k]);
    REQUIRE(t && !t->supported && !emit_native(p, t, &o, &e));
    REQUIRE(e.code == 503 && !o.bytes);
  }
  REQUIRE(!emit_native(p, NULL, &o, &e) && e.code == 503);
  /* Each part of a target counts, not its name. */
  for (unsigned k = 0; k < 6; k++) {
    Target t = *find_target("x86_64-linux");
    if (k == 0)
      t.isa = ISA_AARCH64;
    else if (k == 1)
      t.abi = ABI_AAPCS64;
    else if (k == 2)
      t.system = OS_MACOS;
    else if (k == 3)
      t.object = OBJECT_MACHO64;
    else if (k == 4)
      t.features |= 2;
    else
      t.runtime = RUNTIME_NONE;
    REQUIRE(!emit_native(p, &t, &o, &e) && e.code == 503 && !o.bytes);
  }
  release(p);
}
/* The text stops growing at its limit, without asking for more memory. */
static void limits(void) {
  Code c = {.size = TEXT_MOST - 100, .room = TEXT_MOST - 90};
  REQUIRE(!code_reserve(&c, 100, 0) && c.full && !c.text);
  c = (Code){.size = 100, .room = 200, .nlinks = 1, .link_room = 4};
  REQUIRE(code_reserve(&c, 84, 3) && !c.full && !c.text && !c.links);
  REQUIRE(code_reserve(&c, 85, 3) && c.room >= 201 && c.text && !c.links);
  free(c.text);
}
static void repeated(void) {
  length = 0;
  say("fn f(a:u8,b:u8)->u8{a+b}\nfn main()->u64{cast(u64,f(1u8,2u8))}");
  Program *p = build(), *q = build();
  Object a, b, c;
  emit(p, &a);
  emit(p, &b);
  emit(q, &c);
  REQUIRE(a.size == b.size && !memcmp(a.bytes, b.bytes, a.size));
  REQUIRE(a.size == c.size && !memcmp(a.bytes, c.bytes, a.size));
  free_object(&a);
  REQUIRE(!a.bytes && !a.size);
  free_object(&b);
  free_object(&c);
  release(p);
  release(q);
}
int main(void) {
#if !RUNS_NATIVE
  (void)oracle_apply; /* expectations of runs */
  (void)oracle_cast;
#endif
  targets();
  refusals();
  limits();
  repeated();
  parameters();
  old_values();
  for (unsigned live = 0; live < 24; live++)
    pressure(live);
  /* Frames up to one page, of two, and as many names as a function may have. */
  pressure(140);
  for (unsigned live = 440; live < 502; live += 6)
    crowd(live, 0);
  crowd(380, 28);
#if RUNS_NATIVE
  REQUIRE(calls == 36 + 2 * (24 + 1) + 12);
#endif
  for (unsigned t = 0; t < KINDS; t++) {
    variables(&kinds[t]);
    constants(&kinds[t]);
    single(t);
  }
  divisions();
  printf("native calls checked: %lu\n", calls);
  return 0;
}
