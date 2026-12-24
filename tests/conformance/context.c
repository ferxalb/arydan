/* Numbers without a suffix: every width at its limits in every place that
   decides a type, what decides and what does not, generic instances and
   imported signatures, how often a source is read, and random programs that
   spell their numbers and whole slices both ways. */
#include "spelled.h"
/* A name for each integer type with its limits, written out. */
typedef struct {
  const char *name, *most, *above, *least, *below;
} Width;
static const Width widths[] = {
    {"u8", "255", "256", NULL, NULL},
    {"u16", "65535", "65536", NULL, NULL},
    {"u32", "4294967295", "4294967296", NULL, NULL},
    {"u64", "18446744073709551615", "18446744073709551616", NULL, NULL},
    {"i8", "127", "128", "-128", "-129"},
    {"i16", "32767", "32768", "-32768", "-32769"},
    {"i32", "2147483647", "2147483648", "-2147483648", "-2147483649"},
    {"i64", "9223372036854775807", "9223372036854775808",
     "-9223372036854775808", "-9223372036854775809"}};
enum { WIDTHS = sizeof widths / sizeof *widths };
/* Places that decide the type of a number. %1 is the type and %2 the number,
   which may be marked. */
static const char *const places[] = {
    "fn main()->u64{let x:%1=%2 0}",
    "fn main()->u64{let mut x:%1 x=%2 0}",
    "fn f(a:%1){}fn main()->u64{f(%2) 0}",
    "fn f(a:u64,b:bool,c:%1){}fn main()->u64{f(1,true,%2) 0}",
    "fn f()->%1{%2}fn main()->u64{let b=f() 0}",
    ("fn f(a:bool)->%1{if a{return %2} cast(%1,1)}"
     "fn main()->u64{let b=f(true) 0}"),
    "fn f(a:%1)->bool{a<%2}fn main()->u64{0}",
    "fn f(a:%1)->bool{%2==a}fn main()->u64{0}",
    "fn f(a:%1)->%1{a&%2}fn main()->u64{0}",
    "fn f(a:%1)->%1{wrapping_add(%2,a)}fn main()->u64{0}",
    "fn main()->u64{let mut a=array(%1,2) a[1]=%2 0}",
    "fn main()->u64{let a=[cast(%1,0),%2] 0}",
    "fn f(a:mut %1[]){a[0]=%2}fn main()->u64{0}",
    "struct S{a:u8,b:%1}fn main()->u64{let s=S{a:1u8,b:%2} 0}",
    "struct S{a:u8,b:%1}fn f(s:S)->u64{let mut t=s t.b=%2 0}fn main()->u64{0}",
    /* By way of a name, of an operator and of a result without a type. */
    "fn main()->u64{let a=%2 let b:%1=a 0}",
    "fn f(a){a}fn main()->u64{let b:%1=f(%2) 0}",
    "fn f(){%2}fn main()->u64{let b:%1=f() 0}",
    "fn f(a:%1)->bool{(%2|0)>=a}fn main()->u64{0}",
};
enum { PLACES = sizeof places / sizeof *places };
static const char *filled(const char *place, const char *type,
                          const char *number, const char *mark,
                          const char *suffix) {
  static char out[1024];
  size_t n = 0;
  for (const char *s = place; *s; s++)
    if (*s != '%')
      out[n++] = *s;
    else if (*++s == '1')
      n += (size_t)snprintf(out + n, sizeof out - n, "%s", type);
    else
      n += (size_t)snprintf(out + n, sizeof out - n, "%s%s%s%s", mark, number,
                            suffix, mark);
  out[n] = 0;
  return out;
}
static void boundaries(void) {
  for (unsigned w = 0; w < WIDTHS; w++)
    for (unsigned k = 0; k < PLACES; k++) {
      const Width *t = &widths[w];
      const char *fine[] = {"0", "1", t->most, t->least ? "-1" : "0x7f",
                            t->least ? t->least : "0b1"};
      for (unsigned n = 0; n < sizeof fine / sizeof *fine; n++) {
        length = 0;
        char number[64];
        snprintf(number, sizeof number, "\001%s%s\002%s\003", fine[n], t->name,
                 fine[n]);
        say("%s", filled(places[k], t->name, number, "", ""));
        pair(k < 3);
      }
      REJECTS(203, filled(places[k], t->name, t->above, "$", ""));
      if (t->below)
        REJECTS(203, filled(places[k], t->name, t->below, "$", ""));
      /* A suffix is never overruled, not even by one of the same width. */
      const Width *other = &widths[(w + 4) % WIDTHS];
      Error e;
      const char *s = filled(places[k], t->name, "1", "", other->name);
      Program *p = compile((const unsigned char *)s, strlen(s), &e);
      REQUIRE(!p && e.code == 208);
    }
  /* 0 has no sign, and a number that no type holds is found first. */
  GIVES(1, "fn main()->u64{let a:i8=-0 if a==0{return 1} 2}");
  REJECTS(203, "fn main()->u64{let a:u8=$18446744073709551616$ 0}");
  REJECTS(203,
          "fn f(a:u8){}fn main()->u64{f(1) let b=$-9223372036854775809$ 0}");
}
/* What decides and what does not. */
static void contexts(void) {
  /* Two uses that disagree, at the later one. */
  REJECTS(208, "fn main()->u64{let a=1 let b:u8=a let c:u16=$a$ 0}");
  REJECTS(208, "fn f(a:u8,b:u16)->bool{(a+1)$==$b}fn main()->u64{0}");
  REJECTS(208, "fn f(a:bool){}fn main()->u64{f($1$) 0}");
  REJECTS(208, "fn main()->u64{let a:bool=$1$ 0}");
  REJECTS(208, "fn main()->u64{let a:u8=1 $a$}");
  REJECTS(208, "fn main()->u64{true$+$1}");
  REJECTS(208, "fn main()->u64{if $1${} 0}");
  /* An already typed value is never converted. */
  REJECTS(208, "fn main()->u64{let a=1u8 let b:u16=$a$ 0}");
  REJECTS(208, "fn main()->u64{let a:u8=1 let b=a$+$1u16 0}");
  /* A count of a shift is a u64, whatever is shifted. */
  GIVES(1, "fn main()->u64{let a:u8=1 let b:u8=a<<3 if b==8{return 1} 0}");
  REJECTS(208, "fn main()->u64{let n:u8=1 let b:u8=1$<<$n 0}");
  /* So are an index, a bound and a length. */
  GIVES(7, "fn main()->u64{let a:u8=1 let b=[5u64,7] let i=1 b[i]}");
  REJECTS(208, "fn main()->u64{let b=[5u64] let i=0 let c:u8=i b[$i$]}");
  /* Nothing decides: a u64, unless a minus rules that out. */
  GIVES(8, "fn main()->u64{let a:u8=1 let b=3 let c=sizeof(u64) b+5}");
  GIVES(1, "fn main()->u64{let a:u8=1 let b=18446744073709551615 "
           "if b==18446744073709551615{return 1} 0}");
  REJECTS(224, "fn main()->u64{let a=$-5$ 0}");
  REJECTS(224, "fn main()->u64{let a=$-5$ if a<-1{return 1} 0}");
  REJECTS(208, "fn main()->u64{let a:u64=$-$5 0}");
  REJECTS(208, "fn f(a:u8){}fn main()->u64{f($-$5) 0}");
  /* A minus that is an operator, on a number in parentheses. */
  GIVES(1, "fn main()->u64{let a:i8=-(5) if a==-5{return 1} 0}");
  TRAPS(401, "fn main()->u64{let a:i8=$-$(-128) 0}");
  /* No type is widened and no trap moves to check time. */
  TRAPS(401, "fn main()->u64{let a:u8=200$+$100 0}");
  TRAPS(402, "fn main()->u64{let a:i16=1$/$0 0}");
  TRAPS(408, "fn main()->u64{let a:u8=1$<<$8 0}");
  TRAPS(407, "fn main()->u64{let a:u8=1 let b=$cast$(u8,300) 0}");
  TRAPS(401, "fn f(a:u8)->u8{a$+$1}fn main()->u64{cast(u64,f(255))}");
  /* The result of main is a u64, and a bool is not a number. */
  REJECTS(208, "fn main()->u64{let a:u8=1 $a$}");
  REJECTS(208, "fn main()->u64{$1$==1}");
  /* An error that no number causes ends the first reading. */
  REJECTS(208, "fn main()->u64{let a:bool=$2u8$ 0}");
  REJECTS(204, "fn main()->u64{let a=1 $b$}");
  REJECTS(210, "fn main()->u64{let mut a:u8 let b=1 let c=$a$ 0}");
  /* Enums and structs stay apart from numbers. */
  REJECTS(208, "enum E:u8{A=1}fn f(a:E){}fn main()->u64{f($1$) 0}");
  GIVES(1, "enum E:u8{A=1}fn main()->u64{let e=cast(E,1) if e==E::A{return 1} "
           "0}");
}

/* Generic functions and modules. */
static Program *linked(const char *library, const char *root, Error *e) {
  Source s[2] = {{"root", (const unsigned char *)root, strlen(root)},
                 {"lib", (const unsigned char *)library, strlen(library)}};
  return compile_modules(s, 2, e);
}
static void across(int line, unsigned code, uint64_t want, const char *library,
                   const char *root) {
  Error e = {0};
  Span at;
  uint64_t value = 0;
  marked(root, &at);
  Program *p = linked(library, text[0], &e);
  if (p && !run(p, FUEL, &value, &e))
    REQUIRE(e.code);
  if (e.code != code || value != want ||
      (code && (e.source || e.at.start != at.start || e.at.end != at.end))) {
    fprintf(stderr, "line %d: E%u %u %u, value %" PRIu64 "\n%s\n", line, e.code,
            e.at.start, e.at.end, value, text[0]);
    exit(1);
  }
  release(p);
}
#define ACROSS(code, want, library, root)                                      \
  across(__LINE__, code, want, library, root)
static void units(void) {
  /* An argument that nothing decided is a u64 when an instance needs it, so an
     instance is what it was before numbers had contexts. */
  GIVES(9, "generic fn same(x){x}fn main()->u64{let a:u8=1 same(9)}");
  REJECTS(208, "generic fn same(x){x}fn main()->u64{let a:u8=$same$(9) 0}");
  GIVES(9, "generic fn same(x){x}fn main()->u64{let a:u8=same(9u8) "
           "cast(u64,a)}");
  REJECTS(232, "generic fn same(x){x}fn main()->u64{let a:u8=1 "
               "let b=same($-$5) 0}");
  /* Each instance decides for itself: here one needs contexts and one not. */
  GIVES(43, "generic fn next(x){x+1}fn main()->u64{next(1)+"
            "cast(u64,next(40u8))}");
  REJECTS(203, "generic fn next(x){x+$256$}fn main()->u64{next(1)+"
               "cast(u64,next(40u8))}");
  /* A generic function may call an earlier one whose types a number would
     decide in the end. */
  GIVES(11, "fn f(x){x+1}generic fn g(y){f(9)+1}fn main()->u64{let a:u8=1 "
            "g(a)}");
  GIVES(7, "fn f(){7}generic fn g(y){f()}fn main()->u64{let a:u8=1 g(a)}");
  /* The same instance from both kinds of module reading is made once. */
  Error e;
  const char *two = "generic fn next(x){x+1}generic fn twice(x){next(next(x))}"
                    "fn f()->u64{cast(u64,twice(1u8))+cast(u64,next(1u8))}"
                    "fn main()->u64{let a:u16=7 f()+cast(u64,twice(a))}";
  Program *p = compile((const unsigned char *)two, strlen(two), &e);
  REQUIRE(p && p->ir.nf == 6);
  release(p);
  /* Signatures of another module are as rigid as those of this one. */
  static const char library[] =
      "pub struct P{a:u8,b:i16}pub enum K:u8{A=1,B=2}"
      "pub fn wide(a:u8,b:i64)->u64{if b<0{return cast(u64,a)} 0}"
      "pub fn sum(d:u8[])->u64{let mut t=0 let mut i=0 while i<len(d){"
      "t=t+cast(u64,d[i]) i=i+1} t}"
      "pub fn put(d:mut u8[]){d[0]=9}"
      "pub generic fn more(x){x+1}"
      "pub fn kept(d:own u8[]){}";
  ACROSS(0, 255, library, "import lib fn main()->u64{lib::wide(255,-1)}");
  ACROSS(203, 0, library, "import lib fn main()->u64{lib::wide($256$,-1)}");
  ACROSS(203, 0, library,
         "import lib fn main()->u64{lib::wide(1,-9223372036854775808)+"
         "lib::wide(1,$9223372036854775808$)}");
  ACROSS(0, 3, library,
         "import lib fn main()->u64{let p=lib::P{a:3,b:-1} cast(u64,p.a)}");
  ACROSS(0, 8, library,
         "import lib fn main()->u64{let a:u8=7 cast(u64,lib::more(a))}");
  ACROSS(0, 6, library,
         "import lib fn main()->u64{let d=[1u8,2,3] "
         "lib::sum(d)}");
  ACROSS(0, 11, library,
         "import lib fn main()->u64{let mut d=[1u8,2] "
         "lib::put(d) lib::sum(d)}");
  ACROSS(0, 131, library, "import lib fn main()->u64{lib::sum(b\"AB\")}");
  ACROSS(225, 0, library, "import lib fn main()->u64{lib::put($b\"AB\"$) 0}");
  ACROSS(225, 0, library,
         "import lib fn main()->u64{let d=b\"AB\" "
         "lib::put($d$) 0}");
  ACROSS(213, 0, library,
         "import lib fn main()->u64{let d=own(u8,1) "
         "lib::kept($d$) 0}");
  /* A library that needs contexts itself, below a root that does not. */
  ACROSS(0, 5, "pub fn f()->u8{5}",
         "import lib fn main()->u64{"
         "cast(u64,lib::f())}");
}
/* Reading twice is all there is, however units lie inside one another. The
   interpreter's cost cannot show that, but a doubling at each of these levels
   would not end. */
static void bounded(void) {
  length = 0;
  say("generic fn g0(x){x+\001cast(u8,1)\002cast(u8,1)\003}");
  for (unsigned k = 1; k < 31; k++)
    say("generic fn g%u(x){let y=g%u(x) y+\0011u8\0021\003}", k, k - 1);
  say("fn main()->u64{let z:u8=\0011u8\0021\003 cast(u64,g30(z))}");
  pair(true);
  length = 0;
  for (unsigned k = 0; k < 60; k++)
    say("fn f%u(a:u8)->u8{a&\0011u8\0021\003}", k);
  say("fn main()->u64{let mut t:u8=\0010u8\0020\003 ");
  for (unsigned k = 0; k < 900; k++)
    say("t=\001%uu8\002%u\003 ", k % 256, k % 256);
  say("cast(u64,t)}");
  pair(true);
  /* As many numbers as a source has room for, each with a variable. */
  length = 0;
  say("fn main()->u64{let z:u8=\0011u8\0021\003 0}");
  for (unsigned k = 0; k < 40; k++) {
    say("fn h%u()->u64{0", k);
    for (unsigned n = 0; n < 700; n++)
      say("|1");
    say("}");
  }
  pair(false);
}

/* Random programs in both spellings. */
static uint64_t state = 7;
static unsigned pick(unsigned n) {
  state = state * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(state >> 33) % n;
}
enum { NAMED = 24, MADE = 8 };
typedef struct {
  unsigned char type, taken[2], element;
  bool writes;
} Made;
static struct {
  unsigned char type[NAMED]; /* of v0, v1 ..; the first two are parameters */
  unsigned names, made;
  bool scalar; /* no function takes a slice */
  Made function[MADE];
} g;
/* The last argument of a call, which is storage unless all is scalar. */
static void lend(unsigned k) {
  if (g.scalar)
    say(")");
  else
    say(",a%u" ALL ")", k);
}
static void number(unsigned t) {
  uint64_t v = pick(4) ? pick(9) : state * UINT64_C(0x9e3779b97f4a7c15);
  const Width *w = &widths[t];
  unsigned bits = 8u << t % 4;
  v &= UINT64_MAX >> (64 - bits);
  bool negative = w->least && v >> (bits - 1);
  if (negative)
    v = (UINT64_C(1) << (bits - 1)) - (v & (UINT64_MAX >> (65 - bits)));
  char s[32];
  snprintf(s, sizeof s, pick(3) ? "%s%" PRIu64 : "%s0x%" PRIx64,
           negative ? "-" : "", v);
  say("\001%s%s\002%s\003", s, w->name, s);
}
static bool variable_of(unsigned t) {
  for (unsigned tries = 0, k = pick(g.names); tries < g.names;
       tries++, k = (k + 1) % g.names)
    if (g.type[k] == t) {
      say("v%u", k);
      return true;
    }
  return false;
}
static void expression(unsigned t, unsigned depth) {
  static const char *const operators[] = {"&", "|", "^", "+",
                                          "-", "*", "/", "%"};
  if (!depth || !pick(4)) {
    if (pick(3) || !variable_of(t))
      number(t);
    return;
  }
  unsigned k;
  switch (pick(8)) {
  case 0:
  case 1:
    say("(");
    expression(t, depth - 1);
    say("%s", operators[pick(pick(3) ? 3 : 8)]);
    expression(t, depth - 1);
    say(")");
    return;
  case 2:
    say("(");
    expression(t, depth - 1);
    say(">>%u)", pick(9));
    return;
  case 3:
    /* What is converted has a type of its own. */
    k = pick(g.names);
    say("cast(%s,v%u&", widths[t].name, k);
    number(g.type[k]);
    say(")");
    return;
  case 4:
    if (g.made) {
      k = pick(g.made);
      if (g.function[k].type == t) {
        say("f%u(", k);
        expression(g.function[k].taken[0], depth - 1);
        say(",");
        expression(g.function[k].taken[1], depth - 1);
        lend(k);
        return;
      }
    }
    break;
  default:
    break;
  }
  k = pick(3);
  say("wrapping_%s(", k == 0 ? "add" : k == 1 ? "sub" : "mul");
  expression(t, depth - 1);
  say(",");
  expression(t, depth - 1);
  say(")");
}
static void bind(unsigned depth) {
  unsigned t = pick(WIDTHS), at = g.names;
  if (at == NAMED)
    return;
  say("let v%u:%s=", at, widths[t].name);
  expression(t, depth);
  say(" ");
  g.type[g.names++] = (unsigned char)t;
}
/* Storage for the slices of the functions made so far. Where it may stay unused
   its first element says what it holds. */
static void storages(bool used) {
  for (unsigned k = 0; k < g.made && !g.scalar; k++) {
    say("let mut a%u=[", k);
    unsigned t = g.function[k].element;
    if (used)
      number(t);
    else
      say("%u%s", pick(100), widths[t].name);
    for (unsigned n = pick(4); n; n--) {
      say(",");
      number(t);
    }
    say("] ");
  }
}
static void function(void) {
  Made f = {(unsigned char)pick(WIDTHS),
            {(unsigned char)pick(WIDTHS), (unsigned char)pick(WIDTHS)},
            (unsigned char)pick(WIDTHS),
            !g.scalar && pick(2)};
  say("fn f%u(v0:%s,v1:%s", g.made, widths[f.taken[0]].name,
      widths[f.taken[1]].name);
  if (!g.scalar)
    say(",d:%s%s[]", f.writes ? "mut " : "", widths[f.element].name);
  say(")->%s{", widths[f.type].name);
  g.names = 2;
  g.type[0] = f.taken[0];
  g.type[1] = f.taken[1];
  storages(false);
  for (unsigned k = 1 + pick(3); k; k--)
    bind(3);
  if (f.writes) {
    say("d[%u]=", pick(2));
    expression(f.element, 2);
    say(" ");
  }
  unsigned k = pick(g.names);
  say("if v%u<", k);
  expression(g.type[k], 1);
  say("{return ");
  expression(f.type, 2);
  say("}else{if ");
  number(g.type[k]);
  say("==v%u{return ", k);
  expression(f.type, 1);
  say("}} let mut r:%s=", widths[f.type].name);
  expression(f.type, 2);
  say(" r=");
  expression(f.type, 2);
  say(" return r}");
  g.function[g.made++] = f;
}
static void generated(unsigned long programs) {
  for (unsigned long n = 0; n < programs; n++) {
    length = 0;
    g.made = 0;
    g.scalar = n % 2;
    for (unsigned k = 1 + pick(4); k; k--)
      function();
    say("fn main()->u64{");
    g.names = 0;
    storages(true);
    g.names = 1;
    g.type[0] = 3;
    say("let v0=%u ", pick(1000));
    say("let mut s=0 ");
    for (unsigned k = 0; k < g.made; k++) {
      const Made *f = &g.function[k];
      say("let r%u=f%u(", k, k);
      expression(f->taken[0], 1);
      say(",");
      expression(f->taken[1], 1);
      lend(k);
      say(" if r%u!=", k);
      number(f->type);
      say("{s=s*2+1}");
      if (g.scalar)
        say(" ");
      else
        say(" s=s+cast(u64,a%u[0]&\0011%s\0021\003) ", k,
            widths[f->element].name);
    }
    say("s}");
    pair(n % 8 < 2);
  }
}
int main(int argc, char **argv) {
  boundaries();
  contexts();
  units();
  bounded();
  generated(argc > 1 ? strtoul(argv[1], NULL, 10) : 20000);
  printf("pairs of spellings: %lu, of them trapped %lu, native %lu\n", pairs,
         trapped, scalar);
  return 0;
}
