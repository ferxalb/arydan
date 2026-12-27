/* Storage passed whole by its name, and byte literals: every kind of storage
   lent both ways, loans that must stay refused, each byte and escape, malformed
   literals to the byte, what cannot keep a literal, and the budgets. */
#include "spelled.h"
#define LENDS                                                                  \
  "struct S{a:u8,l:own u8[],r:own u8[]}struct T{s:S}"                          \
  "fn r(d:u8[])->u64{let mut t=len(d) let mut i=0 while i<len(d){"             \
  "t=t*3+cast(u64,d[i]) i=i+1} t}"                                             \
  "fn w(d:mut u8[],v:u8)->u64{let mut i=0 while i<len(d){d[i]=v^d[i] i=i+1} "  \
  "i}fn two(a:mut u8[],b:mut u8[])->u64{len(a)*10+len(b)}"                     \
  "fn mix(a:mut u8[],b:u8[])->u64{len(a)*10+len(b)}"                           \
  "fn both(a:u8[],b:u8[])->u64{len(a)*10+len(b)}"                              \
  "fn also(a:u8[],n:u64)->u64{len(a)*10+n}"                                    \
  "fn takes(a:own u8[])->u64{len(a)}fn n(a:u8)->u64{cast(u64,a)}"              \
  "generic fn g(d){len(d)}generic fn gw(d,x){d[0]=x len(d)}"                   \
  "fn s()->S{S{a:1u8,l:own(u8,2),r:own(u8,3)}}"
static void say_main(const char *body) {
  length = 0;
  say(LENDS "fn main()->u64{");
  say("%s", body);
  say("}");
}
static void loans(void) {
  static const char *const fine[] = {
      /* Every kind of storage, shared and exclusively. */
      "let a=[1u8,2u8,3u8] r(a" ALL ")",
      "let mut a=array(u8,5) w(a" ALL ",7u8)+r(a" ALL ")",
      "let mut t=0 region{let mut a=alloc(u8,4) t=w(a" ALL ",7u8)+r(a" ALL
      ")} t",
      "let mut a=own(u8,4) w(a" ALL ",7u8)+r(a" ALL ")",
      "let a=own(u8,0) r(a" ALL ")",
      "let mut a=s() w(a.l" ALL ",7u8)+r(a.r" ALL ")",
      "let mut a=T{s:s()} w(a . s\n.l" ALL " ,7u8)+r(a.s.r" ALL "\n)",
      /* Two buffers of one struct, and one storage shared twice. */
      "let mut a=s() two(a.l" ALL ",a.r" ALL ")",
      "let a=[1u8] both(a" ALL ",a" ALL ")",
      /* Generic parameters that are slices. */
      "let a=[1u8,2u8] g(a" ALL ")",
      "let mut a=[1u8,2u8] gw(a" ALL ",9u8)+r(a" ALL ")",
      /* In the order written: a read after the slice, a call before it. */
      "let mut a=[1u8,2u8] w(a" ALL ",a[1])+r(a" ALL ")",
      "let a=[1u8,2u8] also(a" ALL ",r(a" ALL "))",
      /* A whole storage beside an empty rest of it, which is disjoint. */
      "let mut a=[1u8,2u8] let k=2 two(a[..k],a[k..])+r(a" ALL ")",
      /* An owner is not moved by a loan. */
      "let a=own(u8,3) let b=r(a" ALL ") takes(move(a))+b",
      /* What was a slice already is passed as it was. */
      "let a=[1u8,2u8] let v=a[1..] r(v)+r(a" ALL ")",
  };
  for (unsigned k = 0; k < sizeof fine / sizeof *fine; k++) {
    say_main(fine[k]);
    pair(true);
  }
  static const struct {
    unsigned code;
    const char *body;
  } bad[] = {
      {225, "let a=[1u8] w(a" ALL ",1u8)"},
      {225, "let a=own(u8,1) w(a" ALL ",1u8)"},
      {225, "let a=s() w(a.l" ALL ",1u8)"},
      {223, "let mut a=[1u8] two(a" ALL ",a" ALL ")"},
      {223, "let mut a=[1u8] mix(a" ALL ",a" ALL ")"},
      {223, "let mut a=[1u8] two(a[..1],a" ALL ")"},
      {223, "let mut a=[1u8] mix(a" ALL ",a[1..])"},
      {223, "let mut a=s() two(a.l" ALL ",a.l" ALL ")"},
      /* A named view, and a slice that waits for its call. */
      {223, "let mut a=[1u8] let v=a[..] let b=w(a" ALL ",1u8) b"},
      {223, "let mut a=[1u8] also(a" ALL ",w(a" ALL ",1u8))"},
      {223, "let mut a=s() also(a.l" ALL ",w(a.l" ALL ",1u8))"},
      /* Storage that is not there any more. */
      {226, "let a=own(u8,1) let b=move(a) r(a" ALL ")"},
      {226, "let a=s() let b=move(a) r(a.l" ALL ")"},
      {226, "let a=own(u8,1) if r(a" ALL ")<9{let b=move(a)} r(a" ALL ")"},
      {228,
       "let a=own(u8,1) both(a" ALL ",a" ALL ")+also(a" ALL ",takes(move(a)))"},
      /* The wrong element. */
      {208, "let a=[1u16] r(a" ALL ")"},
      {208, "let mut a=[1u8] gw(a" ALL ",9u16)"},
  };
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
    say_main(bad[k].body);
    refused((int)k, bad[k].code);
  }
  /* Where nothing asks for a slice a name of storage stands for no value. */
  static const char *const never[] = {
      "let a=own(u8,1) takes($a$)",
      "let a=[1u8] n($a$)",
      "let a=[1u8] r(($a$))",
      "let a=[1u8] let b=$a$ 0",
      "let mut a=own(u8,1) a=$a$ 0",
      "let a=[1u8] $a$==a",
      "let a=[1u8] let b=len(a)+$a$",
      "let a=[1u8] also(a,$a$)",
      "let a=s() r($a$)",
      "let a=[1u8] both(a[..],($a$))",
      "let a=s() takes($a$.l)",
      "let a=s() let b=$a$.l 0",
  };
  for (unsigned k = 0; k < sizeof never / sizeof *never; k++) {
    static char source[4096];
    snprintf(source, sizeof source, LENDS "fn main()->u64{%s}", never[k]);
    REJECTS(213, source);
  }
  REJECTS(213, "generic fn f(a:own u8[],x){}fn main()->u64{let a=own(u8,1) "
               "f($a$,1) 0}");
  GIVES(1, "generic fn f(a:u8[],x){len(a)}fn main()->u64{let a=own(u8,1) "
           "f(a,true)}");
  REJECTS(213, "fn f(a:u8[]){}fn main()->u64{let a=[1u8] f($a$+1) 0}");
  REJECTS(213, "fn f(a:u8[],b:bool){}fn main()->u64{let a=[1u8] "
               "f(a,$a$==a) 0}");
  REJECTS(213, "fn f(a:u8[]){}fn main()->u64{let a=[1u8] f(a) let b=$a$ 0}");
  /* A parameter without a type is a slice if storage is passed to it. */
  GIVES(2, "fn f(x){len(x)}fn main()->u64{let a=[1u8,2] f(a)}");
  GIVES(7, "fn f(x){x[0]=7}fn main()->u64{let mut a=[1u8,2] f(a) "
           "cast(u64,a[0])}");
  REJECTS(208, "fn f(x){x[0]=0}fn main()->u64{let mut a=[1u8] f(a) "
               "let mut b=[1u16] f($b$) 0}");
  REJECTS(213, "fn f(x){x+1}fn main()->u64{let a=[1] f($a$)}");
}

static void escape(const char *body, unsigned code, unsigned start,
                   unsigned end) {
  static char source[256];
  size_t n = (size_t)snprintf(source, sizeof source, "fn main()->u64{let a=");
  unsigned from = (unsigned)n;
  /* A NUL is written as `@`, as the text ends at one. */
  for (const char *s = body; *s; s++)
    source[n++] = *s == '@' ? 0 : *s;
  /* What lies behind the end would complete an escape and close the literal. */
  memcpy(source + n, "41\"", 3);
  Error e = {0};
  Program *p = compile((const unsigned char *)source, n, &e);
  if (p || e.code != code || e.at.start != from + start ||
      e.at.end != from + end) {
    fprintf(stderr, "%s: E%u %u %u, want E%u %u %u\n", body, e.code,
            e.at.start - from, e.at.end - from, code, start, end);
    exit(1);
  }
}
/* A literal of `n` bytes, bound or passed, after `before` instructions that an
   addition of numbers makes. */
static unsigned sized(unsigned n, bool passed, unsigned before) {
  length = 0;
  say("fn r(d:u8[])->u64{len(d)}fn main()->u64{let c:u8=1 let z=0");
  for (unsigned k = 0; k < before; k++)
    say("+0");
  say(passed ? " r(b\"" : " let a=b\"");
  for (unsigned k = 0; k < n; k++)
    say("x");
  say(passed ? "\")}" : "\" len(a)}");
  Error e = {0};
  uint64_t value;
  Program *p = compile((const unsigned char *)text[1], length, &e);
  if (p)
    REQUIRE(run(p, FUEL, &value, &e) && value == n);
  release(p);
  return e.code;
}
static void byte_literals(void) {
  /* Every byte by its number, in both cases of a digit, and every character
     that stands for itself. */
  static char full[4096], brief[2048], body[8192];
  for (unsigned plain = 0; plain < 2; plain++) {
    size_t f = 0, b = 0;
    for (unsigned k = plain ? ' ' : 0; k <= (plain ? '~' : 255u); k++) {
      f += (size_t)snprintf(full + f, sizeof full - f, "%s%uu8", f ? "," : "[",
                            k);
      if (plain)
        b += (size_t)snprintf(brief + b, sizeof brief - b, "%s%c",
                              k == '"' || k == '\\' ? "\\" : "", (char)k);
      else
        b += (size_t)snprintf(brief + b, sizeof brief - b,
                              k % 3 ? "\\x%02x" : "\\x%02X", k);
    }
    snprintf(body, sizeof body, "let a=\001%s]\002b\"%s\"\003 r(a[..])", full,
             brief);
    say_main("");
    length--;
    say("%s}", body);
    pair(true);
  }
  GIVES(124 * 65536 + 60 * 256 + 62,
        "fn main()->u64{let a=b\"|<>\" (cast(u64,a[0])<<16)+"
        "(cast(u64,a[1])<<8)+cast(u64,a[2])}");
  static const char *const fine[] = {
      "let a=\001[10u8,13u8,9u8,92u8,34u8]\002b\"\\n\\r\\t\\\\\\\"\"\003 "
      "r(a" ALL ")",
      /* No terminator, and a NUL is a byte like any other. */
      "let a=\001array(u8,0)\002b\"\"\003 r(a" ALL ")",
      "let a=\001[0u8,65u8,0u8]\002b\"\\x00A\\x00\"\003 r(a" ALL ")",
      "let a=\001[0u8,49u8]\002b\"\\01\"\003 r(a" ALL ")",
      /* What a name in front of a quote would be. */
      "let b=\001[98u8]\002b\"b\"\003 let c=\001[32u8]\002b\" \"\003 both(b" ALL
      ",c" ALL ")",
      "let a=\001[47u8,47u8]\002b\"//\"\003 let v=a[1..] let c=copy(a) "
      "r(v)+r(c" ALL ")+cast(u64,a[0])",
      /* An argument: an array that no name holds, made where it is written. */
      "\001let t=[65u8,66u8] \002\003let z=r(\001t[..]\002b\"AB\"\003) z",
      "\001let t=array(u8,0) \002\003let z=g(\001t[..]\002b\"\"\003) z",
      ("let mut n=0 let mut s=0 while n<3{\001let t=[7u8] \002\003let z=r("
       "\001t[..]\002b\"\\x07\"\003) s=s+z n=n+1} s"),
  };
  for (unsigned k = 0; k < sizeof fine / sizeof *fine; k++) {
    say_main(fine[k]);
    pair(true);
  }
  GIVES(2, "fn w(d:mut u8[]){d[0]=2}fn main()->u64{let a=b\"A\" "
           "let mut c=copy(a) w(c) cast(u64,c[0])+cast(u64,a[0]-65)}");
  /* Several, nested, and beside other arguments, in the order written. */
  GIVES(2 + 100 * 3, "fn f(a:u8[],n:u64,b:u8[])->u64{len(a)+n*len(b)}"
                     "fn main()->u64{f(b\"ab\",f(b\"\",50,b\"xy\"),b\"xyz\")}");
  GIVES(66, "fn at(d:u8[],i:u64)->u8{d[i]}"
            "fn main()->u64{cast(u64,at(b\"ABC\",1))}");
  TRAPS(403, "fn main()->u64{let a=b\"ABC\" cast(u64,a$[$3])}");
  /* No allocation, in the interpreter or in the emitted C. */
  Error e;
  const char *s = "fn r(d:u8[])->u64{len(d)}fn main()->u64{let a=b\"AB\" "
                  "r(a)+r(b\"CD\")}";
  Program *p = compile((const unsigned char *)s, strlen(s), &e);
  Run r = {.fuel = FUEL};
  uint64_t value;
  REQUIRE(p && evaluate_run(p, &r, &value, &e) && value == 4 && !r.allocations);
  /* Native code takes it. */
  Object o;
  REQUIRE(emit_once(p, find_target("x86_64-linux"), &o, &e) && o.size);
  free_object(&o);
  release(p);

  /* Malformed: the escape as far as it was read, or all of an open literal. */
  static const struct {
    const char *body;
    unsigned code, start, end;
  } bad[] = {
      {"b\"\\q\" 0}", 239, 2, 4},
      {"b\"a\\x\" 0}", 239, 3, 6},
      {"b\"\\x4\" 0}", 239, 2, 6},
      {"b\"\\x4g\" 0}", 239, 2, 6},
      {"b\"\\xg4\" 0}", 239, 2, 5},
      {"b\"\\X41\" 0}", 239, 2, 4},
      {"b\"\\'\" 0}", 239, 2, 4},
      {"b\"\\u{41}\" 0}", 239, 2, 4},
      {"b\"\\\xc3\xa9\" 0}", 239, 2, 5},
      {"b\"\\x4\xc3\xa9\" 0}", 239, 2, 7},
      {"b\"\\@\" 0}", 239, 2, 4},
      {"b\"", 239, 0, 2},
      {"b\"abc 0}", 239, 0, 8},
      {"b\"abc\n\" 0}", 239, 0, 5},
      {"b\"abc\r\n\" 0}", 239, 0, 5},
      {"b\"a\\", 239, 3, 4},
      {"b\"a\\x", 239, 3, 5},
      {"b\"a\\x4", 239, 3, 6},
      {"b\"a\\\nb\" 0}", 239, 3, 4},
      {"b\"a\\x\n\" 0}", 239, 3, 5},
      {"b\"a\\\"", 239, 0, 5},
      {"b\"\t\" 0}", 101, 2, 3},
      {"b\"a@b\" 0}", 101, 3, 4},
      {"b\"\x7f\" 0}", 101, 2, 3},
      {"b\"a\x1b\" 0}", 101, 3, 4},
      {"b\"a\xc3\xa9\" 0}", 101, 3, 5},
      {"b\"\xe2\x82\xac\" 0}", 101, 2, 5},
      {"b\"\xf0\x9f\x98\x80\" 0}", 101, 2, 6},
      /* Only this spelling is one. */
      {"\"a\" 0}", 101, 0, 1},
      {"B\"a\" 0}", 101, 1, 2},
      {"br\"a\" 0}", 101, 2, 3},
      {"b \"a\" 0}", 101, 2, 3},
      /* A name and then a character literal. */
      {"b'a' 0}", 204, 0, 1},
  };
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++)
    escape(bad[k].body, bad[k].code, bad[k].start, bad[k].end);
  /* Text that is no UTF-8 is refused as a whole, in a literal too. */
  static const char *const broken[] = {
      "b\"\xff\" 0}", "b\"\xc3\" 0}", "b\"\xc0\xaf\" 0}",
      "b\"\xed\xa0\x80\" 0}", "b\"\\\xff\" 0}"};
  for (unsigned k = 0; k < sizeof broken / sizeof *broken; k++) {
    char source[64];
    size_t n = (size_t)snprintf(source, sizeof source,
                                "fn main()->u64{let a=%s", broken[k]);
    REQUIRE(!compile((const unsigned char *)source, n, &e) && e.code == 11);
  }

  /* It is storage: it is bound by an immutable let or passed as a read-only
     slice, and nothing can keep it. */
  REJECTS(240, "fn main()->u64{let mut $a$=b\"A\" 0}");
  REJECTS(209, "fn main()->u64{let a=b\"A\" $a$[0]=1u8 0}");
  REJECTS(213, "fn main()->u64{let a=b\"A\" let c=$a$ 0}");
  REJECTS(227, "fn main()->u64{let a=b\"A\" let c=move($a$) 0}");
  REJECTS(213, "fn main()->u64{let a=b\"A\"$[$0] 0}");
  REJECTS(103, "fn main()->u64{len($b\"A\"$)}");
  REJECTS(213, "fn main()->u64{$b\"A\"$}");
  REJECTS(213, "fn main()->u64{return $b\"A\"$}");
  REJECTS(213, "fn f(){$b\"A\"$}fn main()->u64{f() 0}");
  REJECTS(213, "fn main()->u64{let a=1+$b\"A\"$ 0}");
  REJECTS(213, "fn main()->u64{let mut a=own(u8,1) a=$b\"A\"$ 0}");
  REJECTS(213, "struct S{l:own u8[]}fn main()->u64{let s=S{l:$b\"A\"$} 0}");
  REJECTS(213, "fn f(a:own u8[]){}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(213, "fn f(a:u8){}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(213, "fn f(a:u8[]){}fn main()->u64{f(($b\"A\"$)) 0}");
  REJECTS(225, "fn f(a:mut u8[]){}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(225, "fn f(a){a[0]=1u8}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(208, "fn f(a:u16[]){}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(208, "fn f(a:bool[]){}fn main()->u64{f($b\"A\"$) 0}");
  REJECTS(213, "fn f(a:u8[]){}fn main()->u64{f(b\"A\",$b\"A\"$) 0}");
  REJECTS(102, "fn f(a:u8[]){}fn main()->u64{f(b\"A\"$[$..]) 0}");

  /* Three instructions for each byte, as for each number of an array, and the
     budget of a function decides. */
  unsigned most[2];
  for (unsigned passed = 0; passed < 2; passed++) {
    unsigned n = 900;
    while (!sized(n + 1, passed, 0))
      n++;
    REQUIRE(n < OPS / 3 && n > OPS / 3 - 8 && sized(n + 1, passed, 0) == 2);
    most[passed] = n;
  }
  REQUIRE(most[1] <= most[0]);
  /* The budget of fixed elements in a program, to the last one, in a reading
     that is made twice as well. */
  for (unsigned twice = 0; twice < 2; twice++)
    for (unsigned over = 0; over < 2; over++) {
      length = 0;
      say("fn r(d:u8[])->u64{len(d)}");
      for (unsigned k = 0; k < 8; k++) {
        say("fn f%u()->u64{r(b\"", k);
        for (unsigned n = 0; n < ARRAY_CELLS / 8u + (over && k == 7); n++)
          say("x");
        say("\")}");
      }
      say("fn main()->u64{%s0}", twice ? "let a:u8=1 " : "");
      p = compile((const unsigned char *)text[1], length, &e);
      REQUIRE(over ? !p && e.code == 2 : p != NULL);
      release(p);
    }
}

int main(void) {
  loans();
  byte_literals();
  printf("pairs of spellings: %lu\n", pairs);
  return 0;
}
