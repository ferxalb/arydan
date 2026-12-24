/* Type & Data Core: earlier sources, diagnostics, semantics, traps, limits on
   both sides, layout, exhaustive 8-bit operations, every width's boundaries,
   hostile EryIR and host allocation failure. Expected numbers come from
   tests/differential/wide.h or are written out by hand. */
#include "../ir_tables.h"
#include "../differential/wide.h"
#include "ir/internal.h"
#include "tables.h"
#include <inttypes.h>
#include <stddef.h>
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
static bool balanced(const Program *p, unsigned fail_at, uint64_t *v, Error *e,
                     unsigned *made) {
  Run run = {.fuel = FUEL, .fail_at = fail_at};
  bool ok = evaluate_run(p, &run, v, e);
  REQUIRE(run.allocations == run.releases);
  if (made)
    *made = run.allocations;
  return ok;
}
/* before + token + after must report code exactly at token. */
static void at(int line, unsigned code, const char *before, const char *token,
               const char *after) {
  static char s[BYTES + 1];
  REQUIRE((size_t)snprintf(s, sizeof s, "%s%s%s", before, token, after) <
          sizeof s);
  unsigned a = (unsigned)strlen(before), b = a + (unsigned)strlen(token);
  Error e;
  Program *p = build(s, &e);
  uint64_t v;
  if (p) {
    if (balanced(p, 0, &v, &e, NULL))
      e = (Error){0};
    release(p);
  }
  if (e.code != code || e.at.start != a || e.at.end != b) {
    fprintf(stderr, "line %d: got E%03u %u %u, want E%03u %u %u\n%s\n", line,
            e.code, e.at.start, e.at.end, code, a, b, s);
    exit(1);
  }
}
#define AT(code, before, token, after) at(__LINE__, code, before, token, after)
static void value(int line, const char *s, uint64_t want) {
  Error e;
  Program *p = build(s, &e);
  uint64_t got = 0;
  bool ok = p && balanced(p, 0, &got, &e, NULL);
  if (!ok || got != want) {
    fprintf(stderr, "line %d: E%03u at %u, value %" PRIu64 "\n%s\n", line,
            e.code, e.at.start, got, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
#define M "fn main()->u64{"
/* Declarations shared by many cases. */
#define T                                                                      \
  "enum C:u8{R=1,G=2}enum W:u32{Z=0,H=4294967295}"                             \
  "struct P{x:u8,y:i32}struct Q{p:P,c:C,on:bool}"

/* Sources from before numbers had prefixes and suffixes. There a number ended
   at its first letter, so putting a space at that point changes nothing but the
   spans. Each value is also written out from that rule. */
static void legacy_numbers(void) {
  static const char *const digits[] = {"0", "5", "00", "255"};
  static const char *const words[] = {
      "u8",  "u16", "u32", "u64",   "i8",  "i16",  "i32",   "i64",
      "x1",  "xf",  "xF0", "xffu8", "x1g", "b1",   "b10",   "b1u8",
      "b12", "x",   "b",   "b1x",   "xu8", "u8u8", "x1i64", "u8_"};
  /* # is the word, @ the digits and the word. */
  static const struct {
    const char *source;
    unsigned value, times; /* value plus times the digits */
  } shapes[] = {
      {M "let #=2 let X=@}", 2, 0},
      {M "let #=2 let X=@+X}", 2, 1},
      {"fn #(X:u64)->u64{X+10}" M "let A=@(5)}", 15, 0},
      {"fn #(X:u64)->u64{X+10}" M "let mut A=1 A=@ (A)}", 10, 1},
      {"fn #()->u64{9}" M "let mut A=[1,2] A[1]=@()}", 9, 0},
      {M "let #=@}", 0, 1},
      {M "let #=1+@*3}", 3, 3},
      {M "let mut #=@=7 #}", 7, 0},
      {M "let mut #:u64=@=7 #}", 7, 0},
      {M "let mut #=1 let Y=@=7 #+Y}", 7, 1},
      {M "let mut #=[1,2] if true{let Y=@[0]=9} #[0]}", 9, 0},
      {M "let #=[8,9] let Y=@[1]}", 9, 0},
      {"fn F(#:u64)->u64{let Y=@}" M "F(3)}", 3, 0},
      {"fn F(#:u64[])->u64{let Y=@[1]}" M "let A=[4,6] F(A[..])}", 6, 0},
      {M "let mut #=1 let mut I=0 while I<3{I=I+1 let Y=@=#+Y} #}", 1, 3}};
  for (unsigned c = 0; c < sizeof shapes / sizeof *shapes; c++)
    for (unsigned w = 0; w < sizeof words / sizeof *words; w++)
      for (unsigned d = 0; d < sizeof digits / sizeof *digits; d++)
        for (unsigned space = 0; space < 2; space++) {
          char s[256];
          size_t n = 0;
          for (const char *q = shapes[c].source; *q; q++)
            n += (size_t)(*q == '#'
                              ? snprintf(s + n, sizeof s - n, "%s", words[w])
                          : *q == '@'
                              ? snprintf(s + n, sizeof s - n, "%s%s%s",
                                         digits[d], space ? " " : "", words[w])
                              : snprintf(s + n, sizeof s - n, "%c", *q));
          VALUE(s, shapes[c].value +
                       shapes[c].times * strtoull(digits[d], NULL, 10));
        }
  /* A trap keeps the span it had. */
  AT(402, M "let u8=2 let z=0 let x=1u8", "/", "z}");
  AT(401, "fn x1(x:u64)->u64{x}" M "let a=0x1(5)", "-", "9}");
  /* The word is a literal's own when nothing it could name is in scope. */
  VALUE(M "if true{let u8=9} let x=1u8 cast(u64,x)}", 1);
  VALUE("fn f(u8:u64)->u64{u8}" M "let x=1u8 cast(u64,x)}", 1);
  VALUE(M "let x=0x10 let x10=3 x+x10}", 19);
  VALUE("fn f()->u64{let x=0b11 x}fn b11()->u64{7}" M "f()+b11()}", 10);
  VALUE("struct xff{u8:u64}" M "let s=xff{u8:0xff} s.u8+cast(u64,1u8)}", 256);
  VALUE(M "let u8=7 let x=1u16 u8+cast(u64,x)}", 8);
  /* A name in scope wins, so mixing the two readings is never silent. */
  AT(105, M "let u8=2 let x:u8=1u8 ", "0", "}");
  AT(105, M "let u8=1u8 ", "let", " x=0 x}");
}
static void diagnostics(void) {
  /* Literals. */
  AT(203, M "let x=", "256u8", " 0}");
  AT(203, M "let x=", "128i8", " 0}");
  AT(203, M "let x=", "-129i8", " 0}");
  AT(203, M "let x=", "- 32769i16", " 0}");
  AT(203, M "let x=", "0x10000000000000000", " 0}");
  AT(203, M "let x=", "18446744073709551616u64", " 0}");
  AT(203, M "let x=", "9223372036854775808i64", " 0}");
  AT(218, M "let x=", "0x1g", " 0}");
  AT(218, M "let x=", "0b12", " 0}");
  AT(218, M "let x=", "0x1u", "9 0}");
  AT(208, M "let x=", "-", "1u8 0}");
  AT(224, M "let x=", "-5", " 0}");
  AT(208, M "let x=1u8 let y=", "-", "x 0}");
  AT(208, M "let x=", "~", "true 0}");
  AT(208, M "let x=", "!", "1u8 0}");
  /* No implicit conversion anywhere. */
  AT(208, M "let x=1u8", "+", "1u16 0}");
  AT(208, M "let x=1u8", "+", "1u64 0}");
  AT(208, M "let x=1u64", "==", "1u32 0}");
  AT(208, M "let x=1i8", "<", "1u8 0}");
  AT(208, M "let x=1u8", "&", "1i8 0}");
  AT(208, M "let x=true", "|", "true 0}");
  AT(208, M "let x=true", "==", "true 0}");
  AT(208, M "let x=1u8", "<<", "1u8 0}");
  AT(208, M "let x=true", ">>", "1 0}");
  AT(208, M "let x=", "wrapping_add", "(1u8,1u16) 0}");
  AT(208, M "let x=", "wrapping_mul", "(true,true) 0}");
  AT(208, M "if ", "1u8", "{return 1} 0}");
}
static void diagnostics_types(void) {
  AT(208, T M "let x=C::R", "+", "C::R 0}");
  AT(208, T M "let x=C::R", "<", "C::G 0}");
  AT(208, T M "let x=C::R", "==", "W::Z 0}");
  AT(208, T M "let x=C::R", "==", "1u8 0}");
  AT(208, T M "let x=", "cast", "(bool,1) 0}");
  AT(208, T M "let x=", "cast", "(u8,true) 0}");
  AT(208, T M "let x=", "cast", "(C,1u16) 0}");
  AT(208, T M "let x=", "cast", "(u16,C::R) 0}");
  AT(208, T M "let x=", "cast", "(C,C::R) 0}");
  AT(208, T M "let x=", "cast", "(P,1) 0}");
  AT(202, T M "let x=cast(", "foo", ",1) 0}");
  AT(202, T M "let x=sizeof(", "foo", ") 0}");
  /* Construction and members. */
  AT(220, T M "let p=", "P", "{x:1u8} 0}");
  AT(207, T M "let p=P{x:1u8,", "x", ":1u8,y:1i32} 0}");
  AT(219, T M "let p=P{", "z", ":1u8} 0}");
  AT(208, T M "let p=P{x:", "1u64", ",y:1i32} 0}");
  AT(208, T M "let p=", "C", "{x:1u8} 0}");
  AT(208, T M "let p=", "P", "::x 0}");
  AT(219, T M "let p=C::", "B", " 0}");
  AT(208, T M "let x=1u8 let y=x", ".", "f 0}");
  AT(219, T M "let p=P{x:1u8,y:1i32} let y=p.", "z", " 0}");
  AT(219, T M "let mut p=P{x:1u8,y:1i32} p.", "z", "=1 0}");
  AT(209, T M "let p=P{x:1u8,y:1i32} ", "p", ".x=1u8 0}");
  AT(210, T M "let mut p:P ", "p", ".x=1u8 0}");
  AT(210, T M "let mut p:P let y=", "p", ".x 0}");
  AT(208, T M "let mut p=P{x:1u8,y:1i32} p.x=", "1u64", " 0}");
  AT(208, T M "let p=P{x:1u8,y:1i32} let q=p", "==", "p 0}");
  AT(208, T M "let p=P{x:1u8,y:1i32} let mut q=1 q=", "p", " 0}");
  AT(208, T "fn f(p:P)->u64{0}" M "f(", "1", ")}");
  AT(208, T M "return ", "P", "{x:1u8,y:1i32}}");
  AT(204, T M "let x=", "P", " 0}");
  AT(102, T M "let mut p=P{x:1u8,y:1i32} if true{", "p", ".x 0} 0}");
  AT(208, T M "let mut p=P{x:1u8,y:1i32} ", "p", ".x}");
  /* Declarations. */
  AT(207, "struct A{x:u8}struct ", "A", "{x:u8}" M "0}");
  AT(207, "struct ", "u8", "{x:u8}" M "0}");
  AT(207, "enum ", "bool", ":u8{A=0}" M "0}");
  AT(207, "fn f()->u64{0}struct ", "f", "{x:u8}" M "0}");
  AT(207, "struct A{x:u8}fn ", "A", "()->u64{0}" M "0}");
  AT(207, "struct A{x:u8}" M "let ", "A", "=1 0}");
  AT(207, "struct A{x:u8}fn f(", "A", ":u64)->u64{0}" M "0}");
  AT(207, "struct A{x:u8,", "x", ":u8}" M "0}");
  AT(207, "enum E:u8{A=0,", "A", "=1}" M "0}");
  AT(222, "enum E:u8{A=1,B=", "0x1", "}" M "0}");
  AT(203, "enum E:u8{A=", "256", "}" M "0}");
  AT(208, "enum E:u8{A=", "1u16", "}" M "0}");
  AT(104, "enum E:u8{A=", "-", "1}" M "0}");
  AT(221, "enum E:", "i8", "{A=0}" M "0}");
  AT(221, "enum E:", "bool", "{A=0}" M "0}");
  AT(202, "enum E:", "F", "{A=0}" M "0}");
  AT(221, "enum ", "E", ":u8{}" M "0}");
  AT(221, "struct ", "S", "{}" M "0}");
  AT(221, "struct S{x:", "S", "}" M "0}");
  AT(202, "struct S{x:", "T", "}struct T{x:u8}" M "0}");
  AT(221, "struct S{x:u64", "[", "]}" M "0}");
  AT(201, "struct ", "S", "{x:u8}");
  /* Elements are integers or bools. */
  AT(221, T M "let a=[", "P", "{x:1u8,y:1i32}] 0}");
  AT(221, T M "let a=[", "C", "::R] 0}");
  AT(221, T M "let a=array(", "P", ",1) 0}");
  AT(221, T M "region{let a=alloc(", "C", ",1)} 0}");
  AT(221, T "fn f(x:", "P", "[])->u64{0}" M "0}");
  AT(208, M "let a=[1u8,", "1u16", "] 0}");
  AT(208, M "let mut a=[1u8] a[0]=", "1u64", " 0}");
  AT(208, M "let a=array(u8,", "2u8", ") 0}");
  AT(208, "fn f(x:u16[])->u64{0}" M "let a=[1u8] f(", "a", "[..])}");
  AT(208, "fn f(x:u64[])->u64{0}" M "let a=[1u8] f(", "a", "[..])}");
  AT(208, M "region{let a=alloc(u8,", "1u8", ")} 0}");
  AT(208, "fn f()->u8{", "0u64", "}" M "0}");
  AT(201, "fn ", "f", "()->u8{0u8}");
}
static void semantics(void) {
  VALUE(M "cast(u64,0xffu8)+0x10+0b101}", 276);
  VALUE(M "if -128i8==-127i8-1i8{return 1}0}", 1);
  VALUE(M "if -9223372036854775808i64<0i64&&- 1i8<1i8{return 1}0}", 1);
  VALUE(M "if 255u8>1u8&&-1i8<1i8&&!(128u8<127u8){return 1}0}", 1);
  VALUE(M "cast(u64,7i32/-2i32+10i32)*100+cast(u64,-7i32%2i32+10i32)}", 709);
  /* Precedence: unary, * , +, shifts, &, ^, |, comparison. */
  VALUE(M "1+2*3<<1&15^5|32}", 43);
  VALUE(M "if 1|2==3&&6&3==2&&1<<2+1==8{return 1}0}", 1);
  VALUE(M "20-3-2+100>>1>>1}", 28);
  VALUE(M "let a=5 a -1}", 4);
  VALUE(M "cast(u64,~5u8&0x0fu8)}", 10);
  VALUE(M "cast(u64,-(-5i8)*2i8)}", 10);
  VALUE(M "cast(u64,cast(u8,8i8>>1)+1u8)}", 5);
}
static void semantics_types(void) {
  VALUE(T M "let q=Q{p:P{x:1u8,y:-2i32},c:C::G,on:true} let mut r=q "
            "r.p.x=200u8 r.p.y=r.p.y*3i32 r.c=C::R "
            "if q.p.x==1u8&&q.c==C::G&&r.c==C::R&&r.p.y==-6i32&&r.on"
            "{return cast(u64,r.p.x)+cast(u64,cast(u8,q.c))}0}",
        202);
  /* Constructors evaluate in written order, whatever the declared order. */
  VALUE("struct S{a:u64,b:u64}fn f()->S{S{b:1,a:2}}" M
        "let s=f() s.a*10+s.b+f().a*100}",
        221);
  AT(402, "struct S{a:u64,b:u64}" M "let s=S{b:1", "/", "0,a:2-3} 0}");
  AT(401, "struct S{a:u64,b:u64}" M "let s=S{a:2", "-", "3,b:1/0} 0}");
  VALUE(T "fn g(p:P)->P{let mut q=p q.x=9u8 q}" M
          "let mut p=P{x:1u8,y:2i32} let r=g(p) "
          "cast(u64,p.x)*100+cast(u64,r.x)*10+cast(u64,g(p).y)}",
        192);
  VALUE(T M "let mut a=P{x:1u8,y:1i32} let b=a a.x=7u8 "
            "a=P{x:a.x+1u8,y:a.y} cast(u64,a.x)*10+cast(u64,b.x)}",
        81);
  VALUE(T M "let mut i=0 let mut p=P{x:0u8,y:0i32} while i<10{let q=p "
            "p.y=q.y+1i32 p.x=wrapping_add(p.x,100u8) i=i+1} "
            "cast(u64,p.y)*1000+cast(u64,p.x)}",
        10232);
  VALUE(T M "let c=cast(C,2u8) if c==C::G{return cast(u64,cast(u32,W::H))}0}",
        4294967295u);
  VALUE(T M "sizeof(P)*10000+alignof(P)*1000+sizeof(Q)*10+alignof(Q)}", 84124);
  VALUE(T M "sizeof(u8)+sizeof(u16)*10+sizeof(u32)*100+sizeof(u64)*1000+"
            "sizeof(bool)*10000+sizeof(C)*100000+sizeof(W)*1000000+"
            "alignof(i64)*10000000}",
        84118421);
  /* Arrays and buffers of each element type keep their own width. */
  VALUE(M "let mut a=array(u8,4) a[1]=255u8 let mut b=copy(a) a[1]=1u8 "
          "cast(u64,b[1])*10+cast(u64,a[1])+len(a)}",
        2555);
  VALUE(M "let mut a=array(i8,3) a[2]=-128i8 let b=[-1i16,-32768i16] "
          "let c=[0xffffffffu32] let d=[-9223372036854775808i64] "
          "let e=[true,false] if a[2]==-128i8&&a[1]==0i8&&b[1]<b[0]&&"
          "c[0]==4294967295u32&&d[0]<0i64&&e[0]&&!e[1]{return 1}0}",
        1);
  VALUE("fn f(x:u16[],y:bool[])->u64{let s=x[1..] if y[0]{return "
        "cast(u64,s[0])+len(s)}0}" M
        "region{let mut a=alloc(u16,5) a[1]=65535u16 let mut b=alloc(bool,1) "
        "b[0]=true return f(a[..],b[..])}}",
        65539);
  VALUE(M "region{let z=alloc(u8,0) return len(z[0..0])+len(z)}}", 0);
  /* Contextual names remain ordinary names. */
  VALUE("fn cast(a:u64)->u64{a+1}fn sizeof()->u64{2}" M "cast(sizeof())}", 3);
  VALUE(M "let u8=3 let struct=4 let enum=5 let wrapping_add=1 region{"
          "let a=alloc(u8) return len(a)+struct+enum+wrapping_add}}",
        13);
  VALUE("fn u8()->u64{5}fn wrapping_sub(a:u64,b:u64)->u64{a*b}" M
        "wrapping_sub(u8(),3)}",
        15);
}
static void traps(void) {
  AT(401, M "let x=255u8", "+", "1u8 0}");
  AT(401, M "let x=0u16", "-", "1u16 0}");
  AT(401, M "let x=65536u32", "*", "65536u32 0}");
  AT(401, M "let x=127i8", "+", "1i8 0}");
  AT(401, M "let x=-9223372036854775808i64", "-", "1i64 0}");
  AT(401, M "let x=-9223372036854775808i64", "*", "-1i64 0}");
  AT(401, M "let x=-128i8", "/", "-1i8 0}");
  AT(401, M "let x=-128i8", "%", "-1i8 0}");
  AT(401, M "let x=-9223372036854775808i64", "/", "-1i64 0}");
  AT(401, M "let x=-9223372036854775808i64", "%", "-1i64 0}");
  AT(401, M "let x=", "-", "(-128i8) 0}");
  AT(401, M "let m=-2147483648i32 let x=", "-", "m 0}");
  AT(401, M "let x=128u8", "<<", "1 0}");
  AT(401, M "let x=64i8", "<<", "1 0}");
  AT(401, M "let x=-65i8", "<<", "1 0}");
  AT(402, M "let x=1i32", "/", "0i32 0}");
  AT(402, M "let x=1u8", "%", "0u8 0}");
  AT(407, M "let x=", "cast", "(u8,256) 0}");
  AT(407, M "let x=", "cast", "(u64,-1i8) 0}");
  AT(407, M "let x=", "cast", "(u8,-1i64) 0}");
  AT(407, M "let x=", "cast", "(i8,128u8) 0}");
  AT(407, M "let x=", "cast", "(i64,9223372036854775808) 0}");
  AT(407, M "let x=", "cast", "(i16,-32769i32) 0}");
  AT(408, M "let x=1u8", "<<", "8 0}");
  AT(408, M "let x=1u64", ">>", "64 0}");
  AT(408, M "let x=0i32", "<<", "18446744073709551615 0}");
  AT(409, T M "let x=", "cast", "(C,3u8) 0}");
  AT(409, T M "let x=", "cast", "(W,1u32) 0}");
  VALUE(M "if -64i8<<1==-128i8&&1u8<<7==128u8&&-1i8>>7==-1i8&&"
          "128u8>>7==1u8&&0i64<<63==0i64{return 1}0}",
        1);
  /* Skipped operands cannot trap. */
  VALUE(M "if false&&cast(u8,300)==0u8{return 1}0}", 0);
}
/* Each declaration limit, at the bound and one past it. */
static void limit_types(void) {
  static char s[BYTES + 1];
  Error e;
  size_t n;
  /* Declarations per file. */
  for (unsigned extra = 0; extra < 2; extra++) {
    n = 0;
    for (unsigned k = 0; k < TYPES + extra; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "enum E%u:u8{A=0}", k);
    snprintf(s + n, sizeof s - n, M "0}");
    Program *p = build(s, &e);
    REQUIRE(extra ? !p && e.code == 2 : !!p);
    release(p);
  }
  /* Fields per struct. */
  for (unsigned extra = 0; extra < 2; extra++) {
    n = (size_t)snprintf(s, sizeof s, "struct S{");
    for (unsigned k = 0; k < MEMBERS + extra; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "f%u:u8,", k);
    snprintf(s + n, sizeof s - n, "}" M "0}");
    Program *p = build(s, &e);
    REQUIRE(extra ? !p && e.code == 2 : !!p);
    release(p);
  }
  /* Fields and variants per file. */
  for (unsigned extra = 0; extra < 2; extra++) {
    n = 0;
    for (unsigned t = 0; t < FIELDS / MEMBERS; t++) {
      n += (size_t)snprintf(s + n, sizeof s - n, "struct S%u{", t);
      for (unsigned k = 0; k < MEMBERS; k++)
        n += (size_t)snprintf(s + n, sizeof s - n, "f%u:u8,", k);
      n += (size_t)snprintf(s + n, sizeof s - n, "}");
    }
    snprintf(s + n, sizeof s - n, "%s" M "0}", extra ? "struct X{a:u8}" : "");
    Program *p = build(s, &e);
    REQUIRE(extra ? !p && e.code == 2 : !!p);
    release(p);
    n = (size_t)snprintf(s, sizeof s, "enum E:u16{");
    for (unsigned k = 0; k < VARIANTS + extra; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "v%u=%u,", k, k);
    snprintf(s + n, sizeof s - n, "}" M "if E::v255==E::v0{return 1}0}");
    p = build(s, &e);
    REQUIRE(extra ? !p && e.code == 2 : !!p);
    release(p);
  }
  /* Nesting: a chain of structs each holding the one before. */
  for (unsigned extra = 0; extra < 2; extra++) {
    n = (size_t)snprintf(s, sizeof s, "struct S1{a:u8}");
    for (unsigned k = 2; k <= TYPE_NEST + extra; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "struct S%u{a:S%u}", k, k - 1);
    snprintf(s + n, sizeof s - n, M "sizeof(S%u)}", TYPE_NEST + extra);
    Program *p = build(s, &e);
    REQUIRE(extra ? !p && e.code == 2 : !!p);
    release(p);
  }
  /* The longest path reaches the leaf of the deepest nesting. */
  n = (size_t)snprintf(s, sizeof s, "struct S1{a:u8}");
  for (unsigned k = 2; k <= TYPE_NEST; k++)
    n += (size_t)snprintf(s + n, sizeof s - n, "struct S%u{a:S%u}", k, k - 1);
  n += (size_t)snprintf(s + n, sizeof s - n, M "let x1=S1{a:5u8}");
  for (unsigned k = 2; k <= TYPE_NEST; k++)
    n += (size_t)snprintf(s + n, sizeof s - n, "let x%u=S%u{a:x%u}", k, k,
                          k - 1);
  snprintf(s + n, sizeof s - n,
           "let mut y=x8 y.a.a.a.a.a.a.a.a=9u8 "
           "cast(u64,y.a.a.a.a.a.a.a.a)*10+cast(u64,x8.a.a.a.a.a.a.a.a)}");
  VALUE(s, 95);
  /* Aggregate size: 32 eight-byte fields are exactly the limit. */
  for (unsigned extra = 0; extra < 2; extra++) {
    n = (size_t)snprintf(s, sizeof s, "struct S{");
    for (unsigned k = 0; k < MEMBERS; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "f%u:u64,", k);
    snprintf(s + n, sizeof s - n, "}%s" M "sizeof(%s)}",
             extra ? "struct B{a:S,b:u8}" : "", extra ? "B" : "S");
    Program *p = build(s, &e);
    uint64_t v;
    REQUIRE(extra ? !p && e.code == 2
                  : p && evaluate(p, &v, &e) && v == AGG_BYTES);
    release(p);
  }
}
/* Every struct register and slot counts its scalar members. */
static void limit_members(void) {
  static char s[BYTES + 1];
  Error e;
  for (unsigned extra = 0; extra < 2; extra++) {
    size_t n = (size_t)snprintf(s, sizeof s, "struct S{");
    for (unsigned k = 0; k < MEMBERS; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "f%u:u8,", k);
    n += (size_t)snprintf(s + n, sizeof s - n, "}struct O{a:u8}");
    /* One value, then loads of it: AGG_CELLS / MEMBERS struct values fit. */
    n += (size_t)snprintf(s + n, sizeof s - n,
                          "fn f(x:S)->u64{0}" M "let v=0u8 "
                          "let mut x=S{");
    for (unsigned k = 0; k < MEMBERS; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "f%u:v,", k);
    n += (size_t)snprintf(s + n, sizeof s - n, "} ");
    /* The parameter, the construction and the slot are three values. */
    for (unsigned k = 3; k < AGG_CELLS / MEMBERS; k++)
      n += (size_t)snprintf(s + n, sizeof s - n, "let a%u=x ", k);
    snprintf(s + n, sizeof s - n, "%s0}", extra ? "let o=O{a:v} " : "");
    Program *p = build(s, &e);
    uint64_t v;
    REQUIRE(extra ? !p && e.code == 2 && !memcmp(s + e.at.start, "O", 1)
                  : p && balanced(p, 0, &v, &e, NULL));
    release(p);
  }
  /* Element budgets count elements, not bytes. */
  VALUE(M "region{let a=alloc(u8,1048576) return len(a)}}", HEAP_CELLS);
  AT(405, M "region{let a=", "alloc", "(u8,1048577) return len(a)}}");
  AT(405, M "region{let a=alloc(u8,1048576) let b=", "alloc", "(u8,1)} 0}");
  VALUE(M "let a=array(u8,4096) len(a)}", ARRAY_CELLS);
  AT(2, M "let a=array(u8,", "4097", ") 0}");
  AT(2, M "let a=array(u8,4096) let b=", "[", "1u8] 0}");
}
/* Offsets written out by hand, and the same declarations as C structs. */
static void layout(void) {
  Error e;
  Program *p = build("enum K:u16{A=0}"
                     "struct A{a:u8,b:u64,c:u16,d:bool,e:u32,f:u8}"
                     "struct B{x:u8,a:A,k:K,y:i8}"
                     "struct D{p:u8,q:u8,r:u8}" M "0}",
                     &e);
  REQUIRE(p);
  Layout l;
  layout_all(&p->ir, &l);
  REQUIRE(l.type[1].size == 32 && l.type[1].align == 8 && l.type[1].depth == 1);
  static const unsigned a[] = {0, 8, 16, 18, 20, 24}, b[] = {0, 8, 40, 42};
  for (unsigned k = 0; k < 6; k++)
    REQUIRE(l.offset[p->ir.types[1].first + k] == a[k]);
  REQUIRE(l.type[2].size == 48 && l.type[2].align == 8 &&
          l.type[2].leaves == 9 && l.type[2].depth == 2);
  for (unsigned k = 0; k < 4; k++)
    REQUIRE(l.offset[p->ir.types[2].first + k] == b[k]);
  REQUIRE(l.type[3].size == 3 && l.type[3].align == 1);
  /* The host's C layout of the matching declarations, on a 64-bit host. */
  struct A {
    uint8_t a;
    _Alignas(8) uint64_t b;
    uint16_t c;
    uint8_t d;
    uint32_t e;
    uint8_t f;
  };
  struct B {
    uint8_t x;
    struct A a;
    uint16_t k;
    uint8_t y;
  };
  REQUIRE(sizeof(struct A) == 32 && offsetof(struct A, e) == 20 &&
          sizeof(struct B) == 48 && offsetof(struct B, k) == 40);
  release(p);
}
/* One operation over two operands, patched into the constants of main. */
typedef struct {
  Program *p;
  unsigned x, y;
} Subject;
static unsigned constant_in_main(const Program *p, unsigned nth) {
  const Function *f = &p->ir.f[p->ir.main_id];
  unsigned j = f->first;
  while (j < f->end && (p->ir.ins[j].op != CONSTANT || nth--))
    j++;
  REQUIRE(j < f->end);
  return j;
}
static const char *const spelled[] = {"a+b",
                                      "a-b",
                                      "a*b",
                                      "a/b",
                                      "a%b",
                                      "a&b",
                                      "a|b",
                                      "a^b",
                                      "a<<b",
                                      "a>>b",
                                      "wrapping_add(a,b)",
                                      "wrapping_sub(a,b)",
                                      "wrapping_mul(a,b)",
                                      "a==b",
                                      "a!=b",
                                      "a<b",
                                      "a<=b",
                                      "a>b",
                                      "a>=b",
                                      "~a",
                                      "-a"};
/* main returns the result's 64-bit pattern. A negative one cannot be cast to
   u64, so it is rebuilt by addition. */
static Subject subject(Operation op, const Kind *k) {
  static char s[1024];
  bool shift = op == W_SHL || op == W_SHR, compare = op >= W_EQ && op <= W_GE;
  const char *count = shift ? "u64" : k->name;
  if (compare || !k->sign)
    snprintf(s, sizeof s, "fn f(a:%s,b:%s)->%s{%s}" M "let r=f(0%s,0%s) %s}",
             k->name, count, compare ? "bool" : k->name, spelled[op], k->name,
             count, compare ? "if r{return 1}0" : "cast(u64,r)");
  else
    snprintf(s, sizeof s,
             "fn f(a:%s,b:%s)->%s{%s}" M "let r=f(0%s,0%s) let m=cast(i64,r) "
             "if m<0i64{return 9223372036854775808+cast(u64,"
             "m+9223372036854775807i64+1i64)} cast(u64,m)}",
             k->name, count, k->name, spelled[op], k->name, count);
  Error e;
  Subject t = {build(s, &e), 0, 0};
  if (!t.p) {
    fprintf(stderr, "E%03u %u\n%s\n", e.code, e.at.start, s);
    exit(1);
  }
  t.x = constant_in_main(t.p, 0);
  t.y = constant_in_main(t.p, 1);
  return t;
}
static void operands(const Subject *t, Operation op, const Kind *k, uint64_t x,
                     uint64_t y) {
  t->p->ir.ins[t->x].value = x;
  t->p->ir.ins[t->y].value = y;
  uint64_t got = 0, want = 0;
  Error e = {0};
  unsigned code = oracle_apply(op, k, x, y, &want);
  bool ok = evaluate(t->p, &got, &e);
  if (ok ? code || got != want : e.code != code) {
    fprintf(stderr,
            "%s %s %" PRIu64 " %" PRIu64 ": got %d E%03u %" PRIu64
            ", want E%03u %" PRIu64 "\n",
            k->name, spelled[op], x, y, ok, e.code, got, code, want);
    exit(1);
  }
}
/* Every operand pair of the 8-bit types, for every operation, including the
   pairs that trap. This sweep runs in the interpreter only. */
static void exhaustive(void) {
  for (unsigned t = 0; t < KINDS; t += 4)
    for (Operation op = W_ADD; op <= W_NEG; op++) {
      const Kind *k = &kinds[t];
      if (op == W_NOT || (op == W_NEG && !k->sign))
        continue;
      Subject s = subject(op, k);
      bool shift = op == W_SHL || op == W_SHR, one = op == W_NEG;
      for (unsigned i = 0; i < 256; i++)
        for (unsigned j = 0; j < (one ? 1u : shift ? 12u : 256u); j++) {
          uint64_t x = k->sign ? (uint64_t)i - (i < 128 ? 0u : 256u) : i;
          uint64_t y =
              shift || !k->sign ? j : (uint64_t)j - (j < 128 ? 0u : 256u);
          operands(&s, op, k, x, y);
        }
      release(s.p);
    }
  /* NOT has one operand. */
  for (unsigned t = 0; t < KINDS; t += 4) {
    Subject s = subject(W_NOT, &kinds[t]);
    for (unsigned i = 0; i < 256; i++)
      operands(&s, W_NOT, &kinds[t],
               kinds[t].sign ? (uint64_t)i - (i < 128 ? 0u : 256u) : i, 0);
    release(s.p);
  }
}
/* Interesting values of a type, as canonical patterns. */
static unsigned edges(const Kind *k, uint64_t *out) {
  uint64_t top = k->bits == 64 ? UINT64_MAX : (UINT64_C(1) << k->bits) - 1;
  unsigned n = 0;
  if (k->sign) {
    uint64_t max = top >> 1, min = ~max;
    uint64_t half = UINT64_C(1) << (k->bits / 2);
    const uint64_t v[] = {
        min, min + 1, ~(max / 2), 0 - half, UINT64_MAX - 1, UINT64_MAX, 0,  1,
        2,   3,       half - 1,   half,     max / 2,        max - 1,    max};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++)
      out[n++] = v[i];
  } else {
    uint64_t half = UINT64_C(1) << (k->bits / 2);
    const uint64_t v[] = {0,       1,        2,       3,       half - 1,
                          half,    half + 1, top / 3, top / 2, top / 2 + 1,
                          top - 2, top - 1,  top};
    for (unsigned i = 0; i < sizeof v / sizeof *v; i++)
      out[n++] = v[i];
  }
  return n;
}
static void boundaries(void) {
  for (unsigned t = 0; t < KINDS; t++) {
    const Kind *k = &kinds[t];
    uint64_t v[32];
    unsigned n = edges(k, v);
    for (Operation op = W_ADD; op <= W_NEG; op++) {
      if (op == W_NEG && !k->sign)
        continue;
      Subject s = subject(op, k);
      if (op == W_SHL || op == W_SHR) {
        const uint64_t counts[] = {0,           1,           k->bits / 2,
                                   k->bits - 2, k->bits - 1, k->bits,
                                   k->bits + 1, UINT64_MAX};
        for (unsigned i = 0; i < n; i++)
          for (unsigned j = 0; j < 8; j++)
            operands(&s, op, k, v[i], counts[j]);
      } else
        for (unsigned i = 0; i < n; i++)
          for (unsigned j = 0; j < (op == W_NOT || op == W_NEG ? 1u : n); j++)
            operands(&s, op, k, v[i], v[j]);
      release(s.p);
    }
  }
}
/* Every conversion between integer types at every edge of the source. */
static void conversions(void) {
  for (unsigned from = 0; from < KINDS; from++)
    for (unsigned to = 0; to < KINDS; to++) {
      char s[512];
      snprintf(s, sizeof s,
               "fn f(a:%s)->u64{let r=cast(%s,a) let m=cast(%s,r) if m==a{"
               "return 1} 0}" M "f(0%s)}",
               kinds[from].name, kinds[to].name, kinds[from].name,
               kinds[from].name);
      Error e;
      Program *p = build(s, &e);
      REQUIRE(p);
      unsigned x = constant_in_main(p, 0);
      uint64_t v[32];
      unsigned n = edges(&kinds[from], v);
      uint64_t w[32];
      unsigned m = edges(&kinds[to], w);
      for (unsigned i = 0; i < n + m; i++) {
        uint64_t input = i < n ? v[i] : w[i - n], want = 0, got = 0;
        /* A destination edge is tried when the source can express it. */
        if (oracle_cast(&kinds[to], &kinds[from], input, &want) && i >= n)
          continue;
        p->ir.ins[x].value = input;
        unsigned code = oracle_cast(&kinds[from], &kinds[to], input, &want);
        bool ok = evaluate(p, &got, &e);
        REQUIRE(ok ? !code && got == 1 : e.code == code);
      }
      release(p);
    }
}
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fprintf(stderr, "missing instruction %u\n", op);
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
static const char *const shape =
    "enum C:u8{R=1,G=2}enum W:u32{Z=0}struct P{x:u8,y:i32}"
    "struct Q{p:P,c:C,on:bool}"
    "fn f(x:u8[],q:Q)->Q{q}" M
    "let a=[1u8,2u8] let q=Q{p:P{x:1u8,y:-1i32},c:C::G,on:true} "
    "let mut m=f(a[..],q) m.p.x=cast(u8,7) let k=cast(C,cast(u8,m.c)) "
    "let s=1u16<<3 let n=-(1i32) let z=sizeof(Q)+alignof(P) "
    "let w=wrapping_add(2u32,~3u32) let v=a[1]^1u8 "
    "region{let mut b=alloc(i16,2) b[0]=-2i16 let t=b[..1] if t[0]<0i16&&"
    "k==C::G{return z+cast(u64,m.p.x)}} 0}";
static void malformed_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  REQUIRE(p);
  clear_unused(&p->ir);
  const IR *good = &p->ir;
  IR *bad = calloc(1, sizeof *bad);
  REQUIRE(bad && validate(good) && good->nt == 4);
  /* The type table. */
  BAD(nt, 3);
  BAD(nt, 5);
  BAD(nt, TYPES + 1);
  BAD(nfields, good->nfields + 1);
  BAD(nfields, good->nfields - 1);
  BAD(nfields, FIELDS + 1);
  BAD(nvariants, good->nvariants + 1);
  BAD(nvariants, VARIANTS + 1);
  BAD(types[0].kind, 0);
  BAD(types[0].kind, 3);
  BAD(types[0].kind, STRUCT);
  BAD(types[2].kind, ENUM);
  BAD(types[0].backing, I8);
  BAD(types[0].backing, BOOL);
  BAD(types[0].backing, 0);
  BAD(types[2].backing, U8);
  BAD(types[0].count, 0);
  BAD(types[0].count, 3);
  BAD(types[0].first, 1);
  BAD(types[2].count, 0);
  BAD(types[2].count, MEMBERS + 1);
  BAD(types[2].first, 1);
  BAD(types[1].symbol, good->types[0].symbol);
  BAD(types[1].symbol, (uint16_t)good->f[0].symbol);
  BAD(types[1].name.end, BYTES + 1);
  /* Cyclic and forward layouts, and storage inside a struct. */
  BAD(field_type[0], TYPE_FIRST + 2);
  BAD(field_type[0], TYPE_FIRST + 3);
  BAD(field_type[2], TYPE_FIRST + 3);
  BAD(field_type[0], VIEW);
  BAD(field_type[0], OWN);
  BAD(field_type[0], 0);
  BAD(field_type[0], PRIMITIVES);
  BAD(field_type[0], 255);
  BAD(field_type[0], U16); /* the construction no longer matches */
  BAD(field_name[1], good->field_name[0]);
  BAD(variant_name[1], good->variant_name[0]);
  BAD(variant_value[1], 1);
  BAD(variant_value[1], 256);
  BAD(variant_value[1], 3); /* the constant C::G is no longer a member */
  /* Values, aggregates and conversions. */
  unsigned enumerator = find(good, CONSTANT, 0);
  for (unsigned n = 1; good->ins[enumerator].type < TYPE_FIRST; n++)
    enumerator = find(good, CONSTANT, n);
  unsigned make = find(good, MAKE, 1), inner = find(good, MAKE, 0),
           field = find(good, FIELD, 0), insert = find(good, INSERT, 0),
           to_enum = find(good, CAST, 0), shift = find(good, SHL, 0),
           neg = find(good, NEG, 0), size = find(good, SIZE_OF, 0),
           not_ = find(good, BNOT, 0), wrap = find(good, WADD, 0),
           set = find(good, SET, 2), slice = find(good, SLICE, 1),
           lt = find(good, LT, 0), eq = find(good, EQ, 0),
           call = find(good, CALL, 0), store = find(good, STORE, 0),
           load = find(good, LOAD, 0), index = find(good, INDEX, 1),
           array = find(good, ARRAY, 0), alloc = find(good, ALLOC, 0);
  for (unsigned n = 1; good->ins[to_enum].type < TYPE_FIRST; n++)
    to_enum = find(good, CAST, n);
  BAD(ins[enumerator].value, 3);
  BAD(ins[enumerator].type, TYPE_FIRST + 2); /* a struct constant */
  BAD(ins[enumerator].type, TYPE_FIRST + 4);
  unsigned byte = find(good, CONSTANT, 0);
  for (unsigned n = 1; good->ins[byte].type != U8; n++)
    byte = find(good, CONSTANT, n);
  BAD(ins[byte].value, 256);
  BAD(ins[byte].type, 255);
  BAD(ins[byte].elem, U8);
  BAD(noperands, good->noperands + 1);
  BAD(noperands, good->noperands - 1);
  BAD(noperands, OPERANDS + 1);
  BAD(ins[make].arg[0], 0);
  BAD(ins[make].n, 2);
  BAD(ins[make].n, 4);
  BAD(ins[make].n, 200);
  BAD(ins[make].type, TYPE_FIRST + 2);
  BAD(ins[make].type, TYPE_FIRST);
  BAD(ins[make].type, U64);
  BAD(operands[good->ins[inner].arg[0]], (uint16_t)enumerator);
  BAD(operands[good->ins[inner].arg[0]], 0);
  BAD(operands[good->ins[inner].arg[0]], OPS - 1);
  BAD(operands[good->ins[inner].arg[0]], (uint16_t)make); /* later */
  BAD(ins[field].target, 3);
  BAD(ins[field].target, 65535);
  BAD(ins[field].type, U64);
  BAD(ins[field].n, 2);
  BAD(ins[field].arg[0], (uint16_t)enumerator);
  BAD(ins[insert].target, 2);
  BAD(ins[insert].arg[0], (uint16_t)enumerator);
  BAD(ins[insert].arg[1], (uint16_t)make);
  BAD(ins[insert].type, TYPE_FIRST + 3);
  BAD(ins[to_enum].elem, U16);
  BAD(ins[to_enum].elem, TYPE_FIRST);
  BAD(ins[to_enum].type, TYPE_FIRST + 1);
  BAD(ins[to_enum].type, TYPE_FIRST + 2);
  BAD(ins[to_enum].type, BOOL);
  BAD(ins[shift].arg[1], (uint16_t)enumerator);
  BAD(ins[shift].type, BOOL);
  BAD(ins[shift].type, U32);
  BAD(ins[neg].type, U32);
  BAD(ins[not_].type, BOOL);
  BAD(ins[not_].type, TYPE_FIRST);
  BAD(ins[wrap].type, U64);
  BAD(ins[size].target, VIEW);
  BAD(ins[size].target, 0);
  BAD(ins[size].target, TYPE_FIRST + 4);
  BAD(ins[size].type, U8);
  BAD(ins[lt].elem, TYPE_FIRST);
  BAD(ins[lt].elem, U16);
  BAD(ins[eq].elem, BOOL);
  BAD(ins[eq].elem, TYPE_FIRST + 2);
  /* Typed storage and the references to it. */
  BAD(ins[array].elem, TYPE_FIRST);
  BAD(ins[array].elem, OWN);
  BAD(ins[array].elem, U16);
  BAD(ins[alloc].elem, 0);
  BAD(ins[alloc].elem, U64);
  BAD(ins[set].elem, U8);
  BAD(ins[slice].elem, U64);
  BAD(ins[index].type, U16);
  BAD(ins[call].arg[1], (uint16_t)enumerator);
  BAD(ins[good->f[0].first].elem, U16); /* the parameter's elements */
  BAD(ins[good->f[0].first + 1].type, TYPE_FIRST + 2);
  BAD(f[0].returns, TYPE_FIRST + 2);
  BAD(ins[store].elem, U64);
  BAD(ins[load].type, U64);
  BAD(slots[good->ins[store].target], TYPE_FIRST + 2);
  BAD(slots[good->ins[store].target], VIEW);
  ir_discard(bad);
  free(bad);
  release(p);
}
/* The pool and member bounds, which source cannot reach directly. */
static void limit_ir(void) {
  static IR r;
  ir_blank(&r, OPS, 1, 1, 1, OPERANDS + 1);
  Span span = {0, 1};
  r.bytes = 4;
  r.terms = 1;
  r.nf = 1;
  r.nb = 1;
  r.nt = 1;
  r.types[0] =
      (Type){.name = span, .count = MEMBERS, .symbol = 1, .kind = STRUCT};
  r.nfields = MEMBERS;
  for (unsigned k = 0; k < MEMBERS; k++) {
    r.field_type[k] = U8;
    r.field_name[k] = (uint16_t)k;
  }
  r.ins[r.count++] = (Inst){.op = CONSTANT, .type = U8, .at = span};
  r.ins[r.count++] = (Inst){.op = CONSTANT, .type = U64, .at = span};
  /* OPERANDS / MEMBERS constructions fill the pool exactly. */
  for (unsigned n = 0; n < OPERANDS / MEMBERS; n++) {
    Inst i = {.op = MAKE, .type = TYPE_FIRST, .at = span, .n = MEMBERS};
    i.arg[0] = (uint16_t)r.noperands;
    r.ins[r.count++] = i;
    for (unsigned k = 0; k < MEMBERS; k++)
      r.operands[r.noperands++] = 0;
  }
  r.blocks[0] = (Block){.at = span, .end = r.count, .term = RETURN, .value = 1};
  r.f[0] =
      (Function){.name = span, .end = r.count, .block_end = 1, .returns = U64};
  REQUIRE(OPERANDS % MEMBERS == 0 && validate(&r));
  r.noperands = OPERANDS + 1;
  REQUIRE(!validate(&r));
  r.noperands = OPERANDS;
  /* Member budget: copies of one value up to it, then one more. */
  unsigned values = OPERANDS / MEMBERS;
  while (values < AGG_CELLS / MEMBERS) {
    Inst i = {.op = INSERT, .type = TYPE_FIRST, .at = span, .n = 2};
    i.arg[0] = 2;
    i.arg[1] = 0;
    r.ins[r.count++] = i;
    values++;
  }
  r.blocks[0].end = r.f[0].end = r.count;
  REQUIRE(validate(&r));
  r.ins[r.count] = r.ins[r.count - 1];
  r.blocks[0].end = r.f[0].end = ++r.count;
  REQUIRE(!validate(&r));
}
/* A host failure at each allocation of typed buffers releases the rest. */
static void host_failure(void) {
  const char *s =
      "fn f(n:u64)->u64{region{let a=alloc(u8,n) region{let b=alloc(i16,n) "
      "if n>1{return n}} let c=alloc(bool,n)} 0}" M
      "region{let z=alloc(u32,0) let k=alloc(u64,4) let x=f(1) let y=f(9)} 0}";
  Error e;
  uint64_t v;
  unsigned made = 0;
  Program *p = build(s, &e);
  REQUIRE(p && balanced(p, 0, &v, &e, &made) && made == 6);
  for (unsigned k = 1; k <= made; k++) {
    unsigned before = 0;
    REQUIRE(!balanced(p, k, &v, &e, &before));
    REQUIRE(e.code == 406 && before == k - 1);
    REQUIRE(!memcmp(s + e.at.start, "alloc", 5));
  }
  release(p);
}
int main(void) {
  legacy_numbers();
  diagnostics();
  diagnostics_types();
  semantics();
  semantics_types();
  traps();
  limit_types();
  limit_members();
  layout();
  exhaustive();
  boundaries();
  conversions();
  malformed_ir();
  limit_ir();
  host_failure();
  return 0;
}
