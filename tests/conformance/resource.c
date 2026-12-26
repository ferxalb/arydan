/* Resource Core: owned buffers, moves, functions without a result, their
   diagnostics and limits, hostile EryIR and host allocation failure. */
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
/* Evaluates and requires every host allocation to have been released. */
static bool balanced(const Program *p, uint64_t fuel, unsigned fail_at,
                     uint64_t *v, Error *e, unsigned *made) {
  Run run = {.fuel = fuel, .fail_at = fail_at};
  bool ok = evaluate_run(p, &run, v, e);
  REQUIRE(run.allocations == run.releases);
  REQUIRE(!run.abandoned);
  if (made)
    *made = run.allocations;
  return ok;
}
/* before + token + after must report code exactly at token. */
static void at(int line, unsigned code, const char *before, const char *token,
               const char *after) {
  char s[2048];
  REQUIRE((size_t)snprintf(s, sizeof s, "%s%s%s", before, token, after) <
          sizeof s);
  unsigned a = (unsigned)strlen(before), b = a + (unsigned)strlen(token);
  Error e;
  Program *p = build(s, &e);
  uint64_t v;
  if (p) {
    if (balanced(p, FUEL, 0, &v, &e, NULL))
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
  if (!p || !balanced(p, FUEL, 0, &got, &e, NULL) || got != want) {
    fprintf(stderr, "line %d: E%03u %u %u value %" PRIu64 "\n%s\n", line,
            e.code, e.at.start, e.at.end, got, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
#define M "fn main()->u64{"
#define FILL "fn fill(b,x){let mut k=0 while k<len(b){b[k]=x+k k=k+1}}"
#define SUM                                                                    \
  "fn sum(b){let mut t=0 let mut k=0 while k<len(b){t=t+b[k] k=k+1} t}"
#define MAKE                                                                   \
  "fn make(n,x){let mut b=own(n) let mut k=0 while k<n{b[k]=x k=k+1} move(b)}"
#define END "fn end(b:own u64[]){}"

static void semantics(void) {
  VALUE(M "let b=own(3) b[0]+b[2]+len(b)}", 3);
  VALUE(M "let b=own(0) len(b)+len(b[..])}", 0);
  VALUE(M "let mut b=own(u8,3) b[1]=255u8 cast(u64,b[1])+len(b[1..])}", 257);
  VALUE(M "let mut b=own(bool,2) b[1]=true if b[1]{return 4} 5}", 4);
  VALUE(M "let mut a=own(2) a[1]=8 let b=move(a) b[1]}", 8);
  VALUE(MAKE SUM M "let b=make(4,5) sum(b[..])}", 20);
  /* Ownership in and out, and back into the same name. */
  VALUE(
      "fn twice(b){let mut k=0 while k<len(b){b[k]=b[k]*2 k=k+1} move(b)}" MAKE
          SUM M "let mut b=make(3,5) b=twice(move(b)) b=twice(move(b)) "
      "sum(b[..])}",
      60);
  VALUE(MAKE SUM "fn eat(b){let c=move(b) sum(c[..])}" M
                 "eat(make(2,3))+eat(own(5))}",
        6);
  /* The new value is complete before the old buffer goes. */
  VALUE("fn grow(b:u64[]){let mut c=own(len(b)+1) let mut k=0 while "
        "k<len(b){c[k]=b[k] k=k+1} c[k]=k return move(c)}" M
        "let mut b=own(0) let mut n=0 while n<5{b=grow(b[..]) n=n+1} "
        "b[4]*10+len(b)}",
        45);
  VALUE(M "let mut b=own(1) b[0]=7 b=move(b) b[0]}", 7);
  /* A binding that gave its buffer away can hold another. */
  VALUE(END M "let mut b=own(2) end(move(b)) b=own(5) len(b)}", 5);
  VALUE(END M "let mut b=own(2) let mut n=0 while n<4{end(move(b)) b=own(n) "
              "n=n+1} len(b)}",
        3);
  /* Loops make and release a buffer each time round. */
  VALUE(M "let mut n=0 let mut t=0 while n<5000{let mut b=own(1000) "
          "t=t+b[999] b[999]=1 n=n+1} n+t}",
        5000);
  /* Branches that disagree: the one that kept the buffer releases it. */
  VALUE(END "fn f(c){let b=own(3) if c{end(move(b))} 1}" M
            "f(true)*2+f(false)}",
        3);
  VALUE(END "fn f(c){let b=own(3) if c{let n=len(b)}else{end(move(b))} 1}" M
            "f(true)*2+f(false)}",
        3);
  VALUE(END "fn f(c){let b=own(3) if c{return len(b)}else{end(move(b))} 1}" M
            "f(true)*2+f(false)}",
        7);
  VALUE(END "fn f(c,d){let mut b=own(3) if c{end(move(b)) if d{b=own(4)}} 1}" M
            "f(true,true)+f(true,false)+f(false,true)}",
        3);
  VALUE(END "fn f(c,d){let mut b=own(3) if c{end(move(b)) if d{b=own(4)}else{"
            "b=own(9)}} len(b)}" M
            "f(true,true)*100+f(true,false)*10+f(false,true)}",
        493);
  /* So does the side of && and || that did not run. */
  VALUE("fn t(b){let c=move(b) len(c)==3}"
        "fn f(c){let b=own(3) if c&&t(move(b)){return 1} 0}"
        "fn g(c){let b=own(3) if c||t(move(b)){return 1} 0}" M
        "f(true)*1000+f(false)*100+g(true)*10+g(false)}",
        1011);
  VALUE("fn t(b){let c=move(b) len(c)==3}"
        "fn f(c){let mut n=0 let mut b=own(3) while c&&n<3&&t(move(b)){n=n+1 "
        "b=own(3)} n}" M "f(true)*10+f(false)}",
        30);
  /* Early return from nested regions with buffers inside and outside. */
  VALUE("fn f(c){let a=own(1) region{let mut r=alloc(2) let b=own(3) "
        "if c{return len(a)+len(b)} r[0]=5 region{let d=own(4) "
        "if r[0]==5{return len(d)+r[0]}}} 0}" M "f(true)*10+f(false)}",
        49);
  VALUE("fn f(c){region{let mut b=own(2) b[1]=6 if c{return move(b)}} own(1)}" M
        "let a=f(true) let b=f(false) a[1]*100+len(a)*10+len(b)}",
        621);
  /* A slice of an owned buffer is a slice like any other. */
  VALUE(FILL SUM M "let mut b=own(6) fill(b[1..4],10) fill(b[..1],5) "
                   "let s=b[2..] sum(s)*100+sum(b[..])}",
        2338);
  /* Owned parameters may be written, lent and filled again. */
  VALUE(FILL SUM "fn f(b:own u64[]){fill(b[..],1) b[0]=9 sum(b[..])}" M
                 "f(own(3))}",
        14);
  /* Arguments run in order, and later ones see what earlier ones moved. */
  VALUE("fn f(a,b,n){let x=move(a) let y=move(b) len(x)*100+len(y)*10+n}" M
        "let a=own(1) let b=own(2) let n=len(a) f(move(b),move(a),n)}",
        211);
  VALUE("fn f(n,a){let x=move(a) n+len(x)}" M "let a=own(4) f(len(a),move(a))}",
        8);
  /* A temporary stays owned while a later argument branches. */
  VALUE("fn t(b){let c=move(b) len(c)==2}"
        "fn f(a,c){let x=move(a) if c{return len(x)} 0}" M
        "let y=true f(own(6),y&&t(own(2)))*10+f(own(6),!y||t(own(1)))}",
        60);
  /* Contextual names stay ordinary names. */
  VALUE("fn own(x){x+1} fn move(x){x*2} fn main(){own(3)+move(5)}", 14);
  VALUE("struct own{x:u64} fn f(v:own)->own{v}"
        "fn main(){let move=f(own{x:4}) move.x}",
        4);
  VALUE("fn f(own,move){own*10+move} fn main(){f(1,2)}", 12);
  VALUE("fn f(own:own u8[])->own u8[]{move(own)} fn main(){let a=f(own(u8,7)) "
        "len(a)}",
        7);
}
static void units(void) {
  VALUE("fn f(){} fn main(){f() 3}", 3);
  VALUE("fn f(){return} fn main(){f() f() 3}", 3);
  VALUE("fn f(b,x){if x==0{return} b[0]=x} fn main(){let mut a=[1] f(a[..],0) "
        "let y=a[0] f(a[..],7) y*10+a[0]}",
        17);
  VALUE("fn f(b){while b[0]<9{if b[0]==5{return} b[0]=b[0]+1}} fn main(){"
        "let mut a=[1] f(a[..]) a[0]}",
        5);
  /* As a statement in any block, and the last thing a body does. */
  VALUE("fn f(b){b[0]=b[0]+1} fn g(b){f(b) if b[0]<5{f(b)}else{f(b) f(b)} "
        "region{f(b)} f(b)} fn main(){let mut a=[1] g(a[..]) a[0]}",
        5);
  VALUE("fn f(){} fn g(){f() return} fn main(){g() 1}", 1);
  /* A result that some path gives is needed on every path. */
  AT(104, "fn f(c){if c{return 1}", "}", " fn main(){0}");
  AT(104, "fn f(c){if c{return 1} return ", "}", " fn main(){0}");
  AT(208, "fn f(c){if c{return} return ", "1", "} fn main(){0}");
  AT(208, "fn f(c){if c{return} ", "1", "} fn main(){0}");
  /* An annotated function and main return what they say. */
  AT(104, "fn f()->u64{", "}", " fn main(){0}");
  AT(104, "fn f()->u64{return ", "}", " fn main(){0}");
  AT(104, "fn f()->own u64[]{", "}", " fn main(){0}");
  AT(104, "fn main(){", "}", "");
  AT(104, "fn main(){return ", "}", "");
  AT(104, "fn f(){} fn main(){f()", "}", "");
  /* Nothing is not a value. */
  AT(208, "fn f(){} fn main(){let x=", "f", "() 1}");
  AT(208, "fn f(){} fn main(){let mut x=1 x=", "f", "() 1}");
  AT(208, "fn f(){} fn main(){let a=[", "f", "()] 1}");
  AT(208, "fn f(){} fn g(x){x+1} fn main(){g(", "f", "())}");
  AT(208, "fn f(){} fn main(){return ", "f", "()}");
  /* Values are not dropped silently. */
  AT(105, "fn f(){1} fn main(){f() ", "2", "}");
  AT(102, "fn f(){1} fn main(){if true{", "f", "()} 2}");
  AT(102, "fn main(){if true{", "g", "()} 2}");
  AT(208, "fn f(){own(1)} fn main(){", "f", "() 2}");
  AT(102, "fn f(){own(1)} fn main(){if true{", "f", "()} 2}");
}
static void diagnostics(void) {
  /* Use after move, of every kind. */
  AT(226, M "let a=own(1) let b=move(a) len(", "a", ")}");
  AT(226, M "let a=own(1) let b=move(a) ", "a", "[0]}");
  AT(226, M "let mut a=own(1) let b=move(a) ", "a", "[0]=1 0}");
  AT(226, M "let a=own(1) let b=move(a) len(", "a", "[..])}");
  AT(226, M "let a=own(1) let b=move(a) let c=move(", "a", ") 0}");
  AT(226, END M "let a=own(1) end(move(a)) end(move(", "a", ")) 0}");
  AT(226,
     "fn f(a,b){let x=move(a) let y=move(b)}" M "let a=own(1) f(move(a),move(",
     "a", ")) 0}");
  AT(226, "fn f(a,n){let x=move(a)}" M "let a=own(1) f(move(a),len(", "a",
     ")) 0}");
  AT(226, END "fn f(b){end(move(b)) ", "b", "[0]}" M "0}");
  /* The value of an element write may move the buffer it writes to. */
  AT(226, "fn t(b){let c=move(b) len(c)}" M "let mut a=own(1) ", "a",
     "[0]=t(move(a)) 0}");
  AT(226, "fn t(b){let c=move(b) len(c)}" M "let mut a=own(1) ", "a",
     "[t(move(a))]=0 0}");
  AT(226, "fn t(b){let c=move(b) len(c)}" M "let mut a=own(1) ", "a",
     "[t(move(a))]}");
  AT(226, "fn t(b){let c=move(b) len(c)}" M "let mut a=own(1) len(", "a",
     "[0..t(move(a))])}");
  /* Moved on one path is moved after the join. */
  AT(226, END M "let a=own(1) if true{end(move(a))} len(", "a", ")}");
  AT(226, END M "let a=own(1) if true{}else{end(move(a))} len(", "a", ")}");
  AT(226,
     "fn t(b){let c=move(b) true}" M "let a=own(1) if true&&t(move(a)){} len(",
     "a", ")}");
  AT(226,
     "fn t(b){let c=move(b) true}" M
     "let a=own(1) while t(own(1))&&len(a)==2{} let c=move(a) len(",
     "a", ")}");
  /* A loop must own what it owned when it began. */
  AT(226, END M "let a=own(1) while true{end(", "move", "(a))} 0}");
  AT(226, "fn t(b){let c=move(b) true}" M "let a=own(1) while t(", "move",
     "(a)){} 0}");
  AT(226, END M "let mut a=own(1) while true{if len(a)==1{end(", "move",
     "(a))}} 0}");
  /* The name alone is neither a copy nor a move. */
  AT(213, M "let a=own(1) let b=", "a", " 0}");
  AT(213, END M "let a=own(1) end(", "a", ") 0}");
  AT(213, "fn f(){let a=own(1) return ", "a", "}" M "0}");
  AT(213, "fn f(){let a=own(1) ", "a", "}" M "0}");
  AT(213, "fn f(b){let c=", "b", " let d=move(b)}" M "0}");
  /* Storage that has no owner of its own to move. */
  AT(227, M "let a=[1] let b=move(", "a", ") 0}");
  AT(227, M "region{let a=alloc(1) let b=move(", "a", ")} 0}");
  AT(227, M "let a=own(1) let s=a[..] let b=move(", "s", ") 0}");
  AT(227, "fn f(b:u64[]){let c=move(", "b", ")}" M "0}");
  AT(227, "fn f(b:mut u64[]){let c=move(", "b", ")}" M "0}");
  AT(227, "fn f()->own u64[]{region{let a=alloc(1) return move(", "a",
     ")}}" M "0}");
  AT(208, M "let a=1 let b=move(", "a", ") 0}");
  AT(208, "fn f(a){let x=a+1 let b=move(", "a", ")}" M "0}");
  AT(204, M "let b=move(", "a", ") 0}");
  AT(103, M "let b=move(", "1", ") 0}");
  /* No move or replacement while a window is in use. */
  AT(228, M "let a=own(1) let s=a[..] let b=move(", "a", ") 0}");
  AT(228, END M "let a=own(1) if true{let s=a[..] end(move(", "a", "))} 0}");
  AT(228, M "let mut a=own(1) let s=a[..] ", "a", "=own(2) 0}");
  AT(228, "fn f(s,b){let c=move(b) s[0]}" M "let a=own(1) f(a[..],move(", "a",
     "))}");
  AT(216, M "let mut a=own(1) let s=a[..] ", "a", "[0]=1 0}");
  VALUE(M "let mut a=own(1) if true{let s=a[..]} let b=move(a) len(b)}", 1);
  /* Mutability is that of the binding. */
  AT(209, M "let a=own(1) ", "a", "[0]=1 0}");
  AT(209, M "let a=own(1) ", "a", "=own(2) 0}");
  AT(209, END M "let a=own(1) end(move(a)) ", "a", "=own(2) 0}");
  AT(209, "fn f(b:own u64[]){", "b", "=own(2)}" M "0}");
  /* Types. */
  AT(208, M "let a:u64=", "own", "(1) 0}");
  AT(208, M "let mut a=own(1) a=", "own", "(u8,1) 0}");
  AT(208, M "let mut a=own(1) a=", "3", " 0}");
  AT(208, M "let mut a=1 a=", "own", "(3) 0}");
  AT(208, M "let a=own(", "true", ") 0}");
  AT(208, "fn f(b){b[0]}" M "f(", "own", "(1))}");
  AT(208, "fn f(b){b[0]}" M "let a=own(1) f(", "move", "(a))}");
  AT(208, END M "let a=[1] end(", "a", "[..]) 0}");
  AT(208, END M "end(", "own", "(u8,1)) 0}");
  AT(208, END M "end(", "1", ") 0}");
  AT(208, "fn f(b){}" M "f(", "own", "(1)) 0}");
  AT(208, M "return ", "own", "(1)}");
  AT(208, "fn f()->u8{", "own", "(1)}" M "0}");
  AT(208, "fn f()->own u8[]{", "own", "(1)}" M "0}");
  AT(208, "fn f()->own u8[]{", "1u8", "}" M "0}");
  AT(208, "fn f(c){if c{return own(1)} ", "1", "}" M "0}");
  AT(208, "fn f(c){if c{return 1} ", "own", "(1)}" M "0}");
  AT(208, "fn f(c){if c{return own(1)} ", "own", "(u8,1)}" M "0}");
  AT(208, "fn f(c){if c{return} ", "own", "(1)}" M "0}");
  AT(208, M "let a=own(1) let b=copy(", "a", ") 0}");
  AT(221, "struct P{x:u64}" M "let a=own(", "P", ",1) 0}");
  AT(221, "struct P{x:u64}fn f(b:own ", "P", "[]){}" M "0}");
  AT(102, "fn f(b:own u64", ")", "{}" M "0}");
  AT(202, "fn main()->", "own", " u64[]{own(1)}");
  AT(213, M "let a=own(1) ", "a", "==a}");
  AT(224, "fn f(", "b", "){let c=move(b)}" M "0}");
  AT(224, "fn f(", "b", "){move(b)}" M "0}");
}
static void annotated(void) {
  /* Inferred ownership settles element types across functions both ways. */
  VALUE("fn id(b){move(b)}" M "let a=id(own(u8,3)) len(a)+cast(u64,a[0])}", 3);
  VALUE("fn id(b){move(b)} fn g(b){b[0]=5i32 id(move(b))}" M
        "let a=g(own(i32,1)) cast(u64,a[0])}",
        5);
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
static void budget(void) {
  /* One budget for all buffers, on both sides of the edge. */
  VALUE(M "let a=own(1048576) len(a)}", 1048576);
  AT(405, M "let a=", "own", "(1048577) 0}");
  AT(405, M "let a=", "own", "(18446744073709551615) 0}");
  VALUE(M "let a=own(u8,1048575) let b=own(1) len(b)}", 1);
  AT(405, M "let a=own(u8,1048575) let b=", "own", "(2) 0}");
  VALUE(M "let a=own(1048575) region{let b=alloc(1) return len(b)}}", 1);
  AT(405, M "let a=own(1048575) region{let b=", "alloc", "(2)} 0}");
  AT(405, M "region{let b=alloc(1048575) let a=", "own", "(2)} 0}");
  /* Released elements can be had again, but not before their release. */
  VALUE(END M "let a=own(1048576) end(move(a)) let b=own(1048576) len(b)}",
        1048576);
  VALUE(M "let mut a=own(1048575) a=own(1) a=own(1048575) 1}", 1);
  AT(405, M "let mut a=own(1048576) a=", "own", "(1) 0}");
  /* Live allocations, empty ones included. */
#define MANY(n)                                                                \
  M "let a=own(0) region{let mut i=0 while i<" n "{let b=alloc(0) i=i+1} "
  VALUE(MANY("4094") "let c=own(0) return i}}", 4094);
  AT(405, MANY("4095") "let c=", "own", "(0) return i}}");
  AT(405, MANY("4095") "let c=", "alloc", "(0) return i}}");
  VALUE(MANY("4095") "return i}}", 4095);
  VALUE(END MANY("4095") "end(move(a)) let c=own(0) return i}}", 4095);
  /* Zeroing costs fuel by element, like alloc. Moves and releases do not. */
  Error e;
  uint64_t v;
  Program *p = build(M "let a=own(100) let b=move(a) 0}", &e);
  /* CONSTANT, NEW and its elements, MOVE, CONSTANT, DROP, RETURN. */
  REQUIRE(p && balanced(p, 106, 0, &v, &e, NULL));
  REQUIRE(!balanced(p, 105, 0, &v, &e, NULL) && e.code == 3);
  release(p);
  p = build(M "let a=own(1000) 0}", &e);
  REQUIRE(p && !balanced(p, 1000, 0, &v, &e, NULL) && e.code == 3);
  release(p);
  /* A program that never ends still releases what it holds. */
  p = build("fn f(b:own u64[]){while true{b[0]=1}}" M
            "let a=own(5) f(own(6)) 0}",
            &e);
  REQUIRE(p && !balanced(p, 5000, 0, &v, &e, NULL) && e.code == 3);
  release(p);
}
static void limits(void) {
  static char s[BYTES + 1];
  /* As many owners as there can be atoms, all live at once and released in one
     go. An atom for each buffer, one for its length and one for the result. */
  for (unsigned extra = 0; extra < 2; extra++) {
    unsigned n = (TERMS - 1) / 2 + extra;
    size_t used = (size_t)snprintf(s, sizeof s, M);
    for (unsigned j = 0; j < n; j++)
      used += (size_t)snprintf(s + used, sizeof s - used, "let a%u=own(1) ", j);
    snprintf(s + used, sizeof s - used, "0}");
    compiles(__LINE__, s, extra ? 2 : 0);
    if (!extra)
      VALUE(s, 0);
  }
  /* Every parameter of a function found to be an owner, the last one first. */
  VALUE("fn f(a,b,c,d,e,g,h,i){let p=move(i) let q=move(h) let r=move(g) "
        "let s=move(e) let t=move(d) let u=move(c) let v=move(b) let w=move(a) "
        "len(w)+len(p)*10+p[0]}" M
        "f(own(1),own(2),own(3),own(4),own(5),own(6),own(7),own(8))}",
        81);
  /* A function read again leaves no trace: arrays, regions, structs, names. */
  VALUE("struct P{x:u64} fn g(x){x[0]} fn h(x,y){x==y}"
        "fn f(a,b){let k=array(2000) let q=P{x:1} let mut m=q m.x=2 region{"
        "let r=alloc(3) let z=g(r[..])} let t=h(a[0],1u64) let c=move(b) "
        "let d=move(a) len(c)+len(d)+len(k)+m.x}" M
        "let k=array(2096) f(own(1),own(2))+len(k)}",
        4101);
  /* Nested blocks and joins to the nesting limit, each with an owner. */
  strcpy(s, END M "let b=own(1) ");
  for (unsigned j = 0; j < NEST; j++)
    snprintf(s + strlen(s), sizeof s - strlen(s),
             "if len(b)==1{let c%u=own(%u) ", j, j);
  strcat(s, "end(move(b))");
  for (unsigned j = 0; j < NEST; j++)
    strcat(s, "}");
  strcat(s, " 5}");
  VALUE(s, 5);
}
/* Fails each host allocation in turn, wherever ownership is at that point. */
static void host_failure(void) {
  const char *s =
      "fn pass(b){move(b)} fn two(a,b){let x=move(a) let y=pass(move(b)) "
      "let z=own(len(x)) move(y)}" M
      "let mut a=own(3) let e=own(0) a=two(move(a),own(4)) region{"
      "let r=alloc(2) let mut n=0 while n<2{let t=own(2) a=pass(own(1)) n=n+1}}"
      "a=two(own(1),own(2)) len(a)}";
  Error e;
  uint64_t v;
  unsigned made = 0;
  Program *p = build(s, &e);
  REQUIRE(p && balanced(p, FUEL, 0, &v, &e, &made) && v == 2 && made == 11);
  for (unsigned k = 1; k <= made; k++) {
    unsigned before = 0;
    REQUIRE(!balanced(p, FUEL, k, &v, &e, &before));
    REQUIRE(e.code == 406 && before == k - 1);
    REQUIRE(!memcmp(s + e.at.start,
                    e.at.end - e.at.start == 3 ? "own" : "alloc",
                    e.at.end - e.at.start));
  }
  /* And runs out of fuel at every step. */
  for (uint64_t fuel = 0; !balanced(p, fuel, 0, &v, &e, NULL); fuel++)
    REQUIRE(e.code == 3 && fuel < 1000);
  release(p);
}

/* Hostile EryIR. */
static const char *const shape =
    "fn use(b,x){b[0]=x} fn end(b:own u64[]){} fn pass(b){move(b)}"
    "fn gone(b:own u64[]){true}" M
    "let mut a=own(4) let n=own(u8,2) use(a[..],5) let d=move(a) a=own(3) "
    "let c=pass(move(d)) let mut t=0 while t<3{let k=own(t) "
    "if t==1{end(move(k))} t=t+1} if t==3{end(move(a))} let s=c[1..] "
    "region{let r=alloc(2) t=t+s[0]+len(r)} t+c[0]+cast(u64,n[1])}";
static unsigned find(const IR *r, unsigned op, unsigned nth) {
  for (unsigned j = 0; j < r->count; j++)
    if (r->ins[j].op == op && !nth--)
      return j;
  fputs("missing instruction\n", stderr);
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
  uint64_t v;
  Program *p = build(shape, &e), *q = calloc(1, sizeof *q);
  REQUIRE(p && q && balanced(p, FUEL, 0, &v, &e, NULL) && v == 10);
  const IR *good = &p->ir;
  IR *bad = &q->ir;
  unsigned make = find(good, NEW, 0), narrow = find(good, NEW, 1),
           moved = find(good, MOVE, 0), filled = find(good, REFILL, 0),
           gone = find(good, DROP, 0), use = find(good, CALL, 0),
           pass = find(good, CALL, 1), cut = find(good, SLICE, 0);
  const Function *f = &good->f[good->main_id];
  REQUIRE(good->ins[use].type == UNIT && good->ins[pass].type == HEAP);
  /* The shape of each instruction. */
  BAD(ins[make].type, OWN);
  BAD(ins[make].type, VIEW);
  BAD(ins[make].type, UNIT);
  BAD(ins[make].elem, 0);
  BAD(ins[make].elem, HEAP);
  BAD(ins[make].elem, TYPE_FIRST);
  BAD(ins[make].n, 0);
  BAD(ins[make].n, 2);
  BAD(ins[make].arg[0], (uint16_t)make);
  BAD(ins[moved].type, OWN);
  BAD(ins[moved].type, 0);
  BAD(ins[moved].elem, U8);
  BAD(ins[moved].n, 0);
  BAD(ins[moved].arg[0], (uint16_t)moved);
  BAD(ins[moved].arg[0], (uint16_t)(moved + 1));
  BAD(ins[moved].arg[0], (uint16_t)narrow);
  BAD(ins[moved].arg[0], UINT16_MAX);
  BAD(ins[moved].op, COPY);
  BAD(ins[filled].type, HEAP);
  BAD(ins[filled].elem, U8);
  BAD(ins[filled].elem, 0);
  BAD(ins[filled].n, 1);
  BAD(ins[filled].arg[0], good->ins[filled].arg[1]);
  BAD(ins[filled].arg[1], good->ins[filled].arg[0]);
  BAD(ins[filled].arg[0], (uint16_t)narrow);
  BAD(ins[gone].type, HEAP);
  BAD(ins[gone].elem, U64);
  BAD(ins[gone].n, 0);
  BAD(ins[gone].arg[0], (uint16_t)(good->ins[gone].arg[0] - 1));
  BAD(ins[gone].arg[0], UINT16_MAX);
  BAD(ins[cut].arg[0], (uint16_t)gone);
  /* Signatures. */
  BAD(ins[use].type, U64);
  BAD(ins[use].type, 0);
  BAD(ins[use].elem, U64);
  BAD(ins[pass].elem, U8);
  BAD(ins[pass].elem, 0);
  BAD(ins[pass].type, OWN);
  BAD(ins[good->f[1].first].type, VIEW);
  BAD(ins[good->f[1].first].elem, U8);
  BAD(ins[good->f[1].first].elem, 0);
  BAD(ins[good->f[1].first].elem, HEAP);
  BAD(f[0].returns, U64);
  BAD(f[0].returns, HEAP);
  BAD(f[0].elem, U64);
  BAD(f[2].returns, UNIT);
  BAD(f[2].returns, OWN);
  BAD(f[2].elem, 0);
  BAD(f[2].elem, U8);
  BAD(f[2].elem, HEAP);
  BAD(f[good->main_id].returns, UNIT);
  BAD(f[good->main_id].returns, HEAP);
  BAD(f[good->main_id].elem, U64);
  BAD(blocks[good->f[0].block].value, 1);
  /* Neither type is one a slot, a field or an operand can have. */
  BAD(slots[0], HEAP);
  BAD(slots[0], UNIT);
  /* Ownership. Every release and transfer is needed, exactly where it is. */
  Inst idle = {.op = CONSTANT, .type = U64, .at = good->ins[make].at};
  for (unsigned j = 0; j < good->count; j++) {
    unsigned op = good->ins[j].op;
    if (op != DROP && op != REFILL)
      continue;
    BAD(ins[j], idle);
    /* Twice in a row, in place of a neighbour that owns nothing. */
    if (j + 1 < good->count && good->ins[j + 1].op == CONSTANT)
      BAD(ins[j + 1], good->ins[j]);
  }
  /* A window outlives no buffer. */
  Inst late = good->ins[find(good, INDEX, 0)];
  REQUIRE(good->ins[late.arg[0]].op == SLICE);
  BAD(ins[find(good, INDEX, 0)].arg[0], (uint16_t)find(good, BORROW, 0));
  /* The register that gave its buffer to d no longer has one. */
  BAD(ins[pass].arg[0], good->ins[moved].arg[0]);
  BAD(blocks[f->block_end - 1].value, (uint16_t)make);
  ir_discard(&q->ir);
  free(q);
  release(p);
}
/* Element types where nothing later would notice, and a buffer that arrives in
   a register before the instruction that makes one there. */
static void isolated_ir(void) {
  Error e;
  Program *p = build("fn f(){own(1)}" M
                     "let mut a=own(1) let b=move(a) a=own(2) let c=f() 0}",
                     &e);
  Program *q = calloc(1, sizeof *q);
  REQUIRE(p && q && validate(&p->ir));
  const IR *good = &p->ir;
  IR *bad = &q->ir;
  unsigned moved = find(good, MOVE, 0), filled = find(good, REFILL, 0);
  BAD(ins[moved].elem, U8);
  BAD(ins[find(good, NEW, 1)].elem, U8);
  BAD(ins[find(good, NEW, 2)].elem, U8);
  ir_copy(bad, good);
  bad->ins[find(good, NEW, 1)].elem = U8;
  bad->ins[moved].elem = U8;
  REQUIRE(!validate(bad));
  bad->ins[find(good, NEW, 2)].elem = U8;
  REQUIRE(!validate(bad));
  bad->ins[filled].elem = U8;
  REQUIRE(validate(bad));
  /* The callee's buffer and the call agree, and its RETURN does not. */
  ir_copy(bad, good);
  bad->f[0].elem = bad->ins[find(good, CALL, 0)].elem = U8;
  REQUIRE(!validate(bad));
  bad->ins[find(good, NEW, 0)].elem = U8;
  REQUIRE(validate(bad));
  release(p);
  /* b0: n = 1, a = new; jump b2. b1: x = new; drop x; return n.
     b2: refill x from a; jump b1. The first NEW in b1 would lose a. */
  Span at = {0, 1};
  ir_blank(bad, 6, 1, 3, 1, 1);
  bad->bytes = 4;
  bad->terms = bad->nf = 1;
  bad->nb = 3;
  bad->count = 6;
  bad->ins[0] = (Inst){.op = CONSTANT, .type = U64, .at = at, .value = 1};
  bad->ins[1] = bad->ins[2] =
      (Inst){.op = NEW, .type = HEAP, .elem = U64, .at = at, .n = 1};
  bad->ins[3] = (Inst){.op = DROP, .at = at, .n = 1, .arg = {2}};
  bad->ins[4] =
      (Inst){.op = REFILL, .elem = U64, .at = at, .n = 2, .arg = {2, 1}};
  bad->ins[5] = (Inst){.op = CONSTANT, .type = U64, .at = at};
  bad->blocks[0] = (Block){.at = at, .end = 2, .term = JUMP, .to = 2};
  bad->blocks[1] = (Block){.at = at, .first = 2, .end = 4, .term = RETURN};
  bad->blocks[2] =
      (Block){.at = at, .first = 4, .end = 6, .term = JUMP, .to = 1};
  bad->f[0] = (Function){.name = at, .end = 6, .block_end = 3, .returns = U64};
  REQUIRE(!validate(bad));
  /* Released before the jump, nothing is lost. */
  bad->ins[5] = (Inst){.op = DROP, .at = at, .n = 1, .arg = {2}};
  REQUIRE(validate(bad));
  uint64_t v;
  REQUIRE(balanced(q, FUEL, 0, &v, &e, NULL) && v == 1);
  ir_discard(&q->ir);
  free(q);
}
static uint64_t seed = 71;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static bool expected(unsigned code) {
  return code == 3 || (code >= 401 && code <= 405);
}
/* Whatever the validator accepts must run and emit without memory errors,
   which the sanitizer build observes. */
static void random_ir(void) {
  Error e;
  Program *p = build(shape, &e);
  Program *q = calloc(1, sizeof *q);
  FILE *sink = tmpfile();
  REQUIRE(p && q && sink);
  unsigned accepted = 0;
  for (unsigned n = 0; n < 40000; n++) {
    ir_copy(&q->ir, &p->ir);
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(r->count + 4) : pick(70000);
      switch (pick(12)) {
      case 0:
        i->op = (unsigned char)pick(OPCODES + 2);
        break;
      case 1:
        i->type = (unsigned char)pick(TYPE_FIRST + 1);
        break;
      case 2:
        i->n = (unsigned char)pick(5);
        break;
      case 3:
        i->target = (uint16_t)pick(6);
        break;
      case 4:
      case 5:
        i->arg[pick(3)] = (uint16_t)x;
        break;
      case 6:
        b->to = (uint16_t)pick(r->nb + 1);
        break;
      case 7:
        b->value = (uint16_t)x;
        break;
      case 8:
        i->elem = (unsigned char)pick(TYPE_FIRST + 1);
        break;
      case 9: {
        /* Ownership changes hands somewhere else, or not at all. */
        static const unsigned char op[] = {NEW, MOVE, REFILL, DROP};
        i->op = op[pick(4)];
        i->type = i->op < REFILL ? HEAP : 0;
        i->elem = i->op < DROP ? U64 : 0;
        i->n = i->op == REFILL ? 2 : 1;
        i->arg[0] = (uint16_t)pick(r->count);
        i->arg[1] = (uint16_t)pick(r->count);
        break;
      }
      default: {
        /* Swapping instructions disturbs region order and dominance. */
        unsigned j = pick(r->count), k = pick(r->count);
        Inst t = r->ins[j];
        r->ins[j] = r->ins[k];
        r->ins[k] = t;
      }
      }
    }
    if (validate(r)) {
      uint64_t v;
      accepted++;
      if (!balanced(q, 5000, 0, &v, &e, NULL))
        REQUIRE(expected(e.code) || lacks_arguments(q, &e));
      rewind(sink);
      REQUIRE(emit_c(q, sink));
    }
  }
  REQUIRE(accepted > 100 && accepted < 40000);
  REQUIRE(!fclose(sink));
  ir_discard(&q->ir);
  free(q);
  release(p);
}
static void random_source(void) {
  static const char *const pieces[] = {
      " ",    "[",   "]",     "..",     "region",  "alloc",   "array",
      "len",  "own", "move",  "own(2)", "move(a)", "move(d)", "a=",
      "let",  "mut", "a",     "b",      "s",       "c",       "(",
      ")",    "{",   "}",     "=",      ",",       "0",       "1",
      "5000", "if",  "while", "<",      "return",  "u64",     "own u64[]",
      "end(", "{}",  ".",     "+"};
  /* Whole statements, which mostly parse, so ownership decides. */
  static const char *const statements[] = {
      "end(move(a)) ",
      "end(move(c)) ",
      "a=own(2) ",
      "a=move(c) ",
      "a=pass(move(a)) ",
      "let q=move(a) ",
      "let w=own(1) ",
      "return t ",
      "t=t+len(a) ",
      "use(a[..],t) ",
      "if t==1{end(move(a))} ",
      "if t==2{return 7}else{a=own(1)} ",
      "if t==0&&gone(move(c)){} ",
      "while t<9{t=t+1 a=own(t)} ",
      "let v=a[..] ",
      "region{let o=own(3) return len(o)} "};
  unsigned accepted = 0;
  for (unsigned n = 0; n < 40000; n++) {
    char s[1024];
    strcpy(s, shape);
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      size_t length = strlen(s), from = pick((unsigned)length + 1),
             gone = pick(2) ? 0 : pick(6),
             rest = from + gone < length ? from + gone : length;
      const char *add = pieces[pick(sizeof pieces / sizeof *pieces)];
      if (pick(2)) {
        while (from < length && s[from] != ' ')
          from++;
        from += from < length;
        rest = from;
        add = statements[pick(sizeof statements / sizeof *statements)];
      }
      size_t added = strlen(add);
      REQUIRE(length + added < sizeof s);
      memmove(s + from + added, s + rest, length - rest + 1);
      memcpy(s + from, add, added);
    }
    Error e;
    Program *p = build(s, &e);
    if (p) {
      uint64_t v;
      accepted++;
      if (!balanced(p, 5000, 0, &v, &e, NULL))
        REQUIRE(expected(e.code));
      release(p);
    } else
      /* E301 would mean the frontend produced EryIR the validator refuses. */
      REQUIRE(e.code && e.code != 301 && e.at.start <= e.at.end &&
              e.at.end <= strlen(s));
  }
  REQUIRE(accepted > 500);
}
int main(void) {
  semantics();
  units();
  diagnostics();
  annotated();
  budget();
  limits();
  host_failure();
  malformed_ir();
  isolated_ir();
  random_ir();
  random_source();
  return 0;
}
