/* Resource Composition Core: structs that own buffers, loans of disjoint
   ranges, their diagnostics, limits and host failure. */
#include "compose.h"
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
    if (balanced(p, &(Run){.fuel = FUEL}, &v, &e))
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
  uint64_t v = 0;
  if (!p || !balanced(p, &(Run){.fuel = FUEL}, &v, &e) || v != want) {
    fprintf(stderr,
            "line %d: got E%03u %u %u value %" PRIu64 ", want %" PRIu64
            "\n%s\n",
            line, e.code, e.at.start, e.at.end, v, want, s);
    exit(1);
  }
  release(p);
}
#define VALUE(s, want) value(__LINE__, s, want)
static void semantics(void) {
  /* Construction in any written order, reads, stores, lengths and windows. */
  VALUE(P M "let p=" NEWP " p.n*10+len(p.b)}", 73);
  VALUE(P M "let p=P{b:own(u8,3),n:7} p.n*10+len(p.b)}", 73);
  VALUE(P M "let mut p=" NEWP " p.b[1]=5u8 p.n=cast(u64,p.b[1])+1 "
            "p.n*10+len(p.b[1..])}",
        62);
  VALUE(P M "let b=own(u8,4) let p=P{n:1,b:move(b)} len(p.b)}", 4);
  /* Whole moves: bindings, arguments, results and assignment. */
  VALUE(P END M "let p=" NEWP " let q=move(p) q.n+len(q.b)}", 10);
  VALUE(P "fn f(p:P)->P{let mut q=move(p) q.n=q.n+1 move(q)}" M "let q=f(" NEWP
          ") q.n}",
        8);
  VALUE(P M "let mut p=" NEWP " let q=move(p) p=P{n:1,b:own(u8,9)} "
            "len(p.b)*10+len(q.b)}",
        93);
  VALUE(P M "let mut p=" NEWP " p=move(p) p.n}", 7);
  VALUE(P "fn f(p,k){let mut q=move(p) q.n=q.n+k move(q)}" M "let mut p=" NEWP
          " let mut k=0 while k<4{p=f(move(p),k) k=k+1} p.n}",
        13);
  /* Values are computed in written order, then the struct is made. */
  VALUE("fn g(log,x){log[0]=log[0]*10+x x}" P M
        "let mut l=[0] let p=P{b:own(u8,g(l[..],2)),n:g(l[..],1)} "
        "l[0]*100+len(p.b)*10+p.n}",
        2121);
  /* Nested owners, to any depth of path. */
  VALUE(Q M "let mut q=Q{p:" NEWP ",t:" NEWT ",k:true} q.t.c[3]=6 q.p.n=5 "
            "q.p.b[2]=1u8 if q.k{return q.t.c[3]*100+q.p.n*10+cast(u64,q.p.b[2]"
            ")} 0}",
        651);
  VALUE(Q M "let t=" NEWT " let q=Q{k:false,t:move(t),p:" NEWP "} "
            "len(q.t.a)*100+len(q.t.c)*10+len(q.p.b)}",
        243);
  /* A member that owns nothing is copied out, a struct as well. */
  VALUE("struct H{x:u8,y:u32}struct P{h:H,b:own u8[]}" M
        "let mut p=P{h:H{x:1u8,y:2u32},b:own(u8,1)} let h=p.h p.h.y=9u32 "
        "p.h=H{x:p.h.x+1u8,y:p.h.y} "
        "cast(u64,h.y)*100+cast(u64,p.h.y)*10+cast(u64,p.h.x)}",
        292);
  /* Replacing an owner in place keeps every other member. */
  VALUE(Q M "let mut q=Q{p:" NEWP ",t:" NEWT ",k:true} q.t.c[1]=8 q.t.a=own(9) "
            "q.p=P{n:1,b:own(u8,6)} "
            "len(q.t.a)*1000+q.t.c[1]*100+len(q.p.b)*10+q.p.n}",
        9861);
  VALUE(Q "fn f(t:T){move(t)}" M "let mut q=Q{p:" NEWP ",t:" NEWT
          ",k:true} let t=" NEWT " q.t=f(move(t)) len(q.t.c)}",
        4);
  /* Members are separate storage, so one call may be lent several. */
  VALUE(T "fn f(x,y){x[0]=y[0]+1 y[1]=x[0]+1}" M "let mut t=" NEWT
          " t.c[0]=4 f(t.a[..],t.c[..]) t.a[0]*10+t.c[1]}",
        56);
  VALUE(Q "fn f(x,y,z){x[0]=1 y[0]=2 z[0]=3u8}" M "let mut q=Q{p:" NEWP
          ",t:" NEWT ",k:true} f(q.t.a[..],q.t.c[..],q.p.b[..]) "
          "q.t.a[0]*100+q.t.c[0]*10+cast(u64,q.p.b[0])}",
        123);
  /* A named slice freezes one buffer. The others can be written. */
  VALUE(T M "let mut t=" NEWT " t.a[0]=3 let s=t.a[..] t.c[0]=4 t.c=own(1) "
            "s[0]*10+len(t.c)}",
        31);
  /* A parameter that owns its struct may be written, lent and given away. */
  VALUE(P "fn w(b){b[0]=4u8} fn f(p:P)->P{p.b[1]=5u8 w(p.b[..]) move(p)}" M
          "let p=f(" NEWP ") cast(u64,p.b[0]*10u8+p.b[1])}",
        45);
  /* Branches and loops keep one state, as for a buffer. */
  VALUE(P END "fn f(c){let p=" NEWP " if c{end(move(p)) return 1} p.n}" M
              "f(true)*10+f(false)}",
        17);
  VALUE(P END "fn f(c){let mut p=" NEWP " if c{end(move(p))}else{p.n=2} "
              "p=P{n:4,b:own(u8,1)} p.n}" M "f(true)*10+f(false)}",
        44);
  VALUE(P "fn t(p){let q=move(p) q.n==7}fn f(c){let p=" NEWP
          " if c&&t(move(p)){return 1} 0}" M "f(true)*10+f(false)}",
        10);
  VALUE(P M "let mut n=0 let mut i=0 while i<5{let p=P{n:i,b:own(u8,i)} "
            "n=n+p.n+len(p.b) i=i+1} n}",
        20);
  /* Every element width, and `own` as an ordinary field name. */
  VALUE("struct W{a:own bool[],b:own i16[],c:own i64[],own:u8}" M
        "let mut w=W{a:own(bool,1),b:own(i16,2),c:own(i64,3),own:4u8} "
        "w.a[0]=true w.b[1]=-3i16 w.c[2]=-4i64 "
        "if w.a[0]&&w.b[1]==-3i16&&w.c[2]==-4i64{return cast(u64,w.own)} 0}",
        4);
  /* Structs and enums that own nothing are what they were. */
  VALUE(P "struct V{x:u64}" M "let v=V{x:3} let w=v v.x+w.x}", 6);
}
static void layout(void) {
  VALUE(Q M "sizeof(P)*10000+sizeof(T)*100+sizeof(Q)}", 243264);
  VALUE("struct A{k:u8,b:own u8[],e:u8}" M "sizeof(A)*10+alignof(A)}", 328);
  VALUE("struct A{b:own bool[]}" M "sizeof(A)*10+alignof(A)}", 168);
}
/* Sixteen buffers fill a struct, and one more byte does not fit. */
static void limits(void) {
  char s[4096], fields[1024] = "", values[1024] = "";
  for (unsigned k = 0; k < HANDLES; k++) {
    snprintf(fields + strlen(fields), sizeof fields - strlen(fields),
             "b%u:own u8[],", k);
    snprintf(values + strlen(values), sizeof values - strlen(values),
             "b%u:own(u8,%u),", k, k + 1);
  }
  snprintf(s, sizeof s,
           "struct A{%s}" M "let mut a=A{%s} let c=move(a) a=A{%s} "
           "len(c.b0)+len(c.b15)*10+len(a.b7)}",
           fields, values, values);
  VALUE(s, 169);
  char head[2048];
  strcpy(head, "struct ");
  snprintf(s, sizeof s, "{%sx:u8}" M "0}", fields);
  AT(2, head, "A", s);
  /* Nested to the limit, with a buffer in the innermost struct. */
  strcpy(s, "struct S0{b:own u8[]}");
  for (unsigned k = 1; k < TYPE_NEST; k++)
    snprintf(s + strlen(s), sizeof s - strlen(s), "struct S%u{s:S%u}", k,
             k - 1);
  strcat(s, M "let mut x=");
  for (unsigned k = TYPE_NEST - 1; k > 0; k--)
    snprintf(s + strlen(s), sizeof s - strlen(s), "S%u{s:", k);
  strcat(s, "S0{b:own(u8,3)}");
  for (unsigned k = 1; k < TYPE_NEST; k++)
    strcat(s, "}");
  strcat(s, " x.s.s.s.s.s.s.s.b[2]=5u8 let y=move(x) "
            "cast(u64,y.s.s.s.s.s.s.s.b[2])}");
  VALUE(s, 5);
}
static void disjoint(void) {
#define W "fn w(a,b){a[0]=b[0]+1 b[0]=9}"
#define A M "let mut a=[1,2,3,4,5,6] let mut n=2 "
#define SUM " a[0]+a[1]*2+a[2]*4+a[3]*8+a[4]*16+a[5]*32}"
  /* 1 2 3 4 5 6 with weights gives 321. */
  VALUE(W A "w(a[..1],a[1..])" SUM, 321 + (3 - 1) * 1 + (9 - 2) * 2);
  VALUE(W A "w(a[1..],a[..1])" SUM, 321 + (2 - 2) * 2 + (9 - 1) * 1);
  VALUE(W A "w(a[..n],a[n..])" SUM, 321 + (4 - 1) + (9 - 3) * 4);
  VALUE(W A "w(a[n..n+2],a[n+2..])" SUM, 321 + (6 - 3) * 4 + (9 - 5) * 16);
  VALUE(W A "w(a[n..n+1],a[n+2..])" SUM, 321 + (6 - 3) * 4 + (9 - 5) * 16);
  VALUE(W A "w(a[..n-1],a[n..])" SUM, 321 + (4 - 1) + (9 - 3) * 4);
  VALUE(W A "w(a[n+n..],a[n..n+n])" SUM, 321 + (4 - 5) * 16 + (9 - 3) * 4);
  /* Order through a third range, which is itself only read. */
  VALUE("fn w(a,m:u64[],b){a[0]=m[0] b[0]=m[1]}" A
        "let x=n+1 let y=x w(a[..n],a[n..y+1],a[x+1..])" SUM,
        321 + (3 - 1) + (4 - 5) * 16);
  /* Any number of ranges, several of them exclusive, in any order. */
  VALUE("fn w(a,b,c){a[0]=7 b[0]=7 c[0]=7}" A "w(a[4..],a[..2],a[2..4])" SUM,
        321 + (7 - 5) * 16 + (7 - 1) + (7 - 3) * 4);
  /* A shared range may appear twice, and empty ones are ranges too. */
  VALUE("fn w(a,b:u64[],c:u64[]){a[0]=b[0]+c[0]}" A
        "w(a[..1],a[1..],a[1..])" SUM,
        321 + 3);
  VALUE("fn w(a,b){if len(a)>0{a[0]=1 b[0]=1}}" A "w(a[n..n],a[n..])" SUM, 321);
  /* Parameters, owned buffers and members of structs alike. */
  VALUE(W "fn f(x,k){w(x[..k],x[k..])}" A "f(a[..],3)" SUM,
        321 + (5 - 1) + (9 - 4) * 8);
  VALUE(W P M "let mut b=own(4) b[2]=3 w(b[..2],b[2..]) b[0]*10+b[2]}", 49);
  VALUE("fn w(a,b){a[0]=b[0]+1u8}" P M "let mut p=" NEWP
        " w(p.b[..1],p.b[1..]) cast(u64,p.b[0])}",
        1);
  /* The ranges are checked in order when the call runs, as always. */
  AT(404, W A "w(a[..n],a[n", "..", "9]) 0}");
  AT(404, W A "n=7 w(a[", "..", "n],a[n..]) 0}");
  AT(401, W A "w(a[..n", "-", "3],a[n..]) 0}");
  /* What the bounds do not show is refused, whatever the values are. */
#define OVERLAP(before, token, after) AT(223, W A before, token, after " 0}")
  OVERLAP("w(", "a", "[..2],a[1..])");
  OVERLAP("w(", "a", "[..n],a[1..])");
  OVERLAP("w(", "a", "[..n+1],a[n..])");
  OVERLAP("w(", "a", "[..n],a[n-1..])");
  OVERLAP("let k=2 w(", "a", "[..n],a[k..])");
  OVERLAP("w(", "a", "[..1*1],a[1..])");
  OVERLAP("w(", "a", "[..n*2],a[n*2..])");
  OVERLAP("w(", "a", "[..len(a)/2],a[len(a)/2..])");
  OVERLAP("w(", "a", "[n..],a[..])");
  OVERLAP("w(", "a", "[..4294967296],a[4294967296..])");
  VALUE(W A "let h=len(a)/2 w(a[..h],a[h..])" SUM, 321 + (5 - 1) + (9 - 4) * 8);
  /* An unknown number is never negative, so adding one keeps them apart. */
  VALUE(W A "let m=[0] w(a[..n],a[n+m[0]*5..])" SUM,
        321 + (4 - 1) + (9 - 3) * 4);
  /* Reads of a variable in different blocks may name different values. */
  AT(223, "fn w(a,c,b){a[0]=b[0] b[0]=1 c}" A "let k=w(", "a",
     "[..n],n==2&&n==3,a[n..]) 0}");
  /* A name for the value settles it. */
  VALUE("fn w(a,c,b){a[0]=b[0] b[0]=1 c}" A
        "let m=n let k=w(a[..m],n==2&&n==3,a[m..])" SUM,
        321 + (3 - 1) + (1 - 3) * 4);
  /* Whole parameters, windows of windows and arguments of a call around this
     one have no range of the same storage to compare. */
  AT(223, W "fn f(x){w(", "x", ",x[1..])}" M "0}");
  AT(223, "fn g(x,y){x[0]+y} fn h(x){x[0]=1 1}" A "g(a[..1],h(", "a",
     "[1..]))}");
  AT(223, "fn h(x){x[0]=1}" A "let s=a[..1] h(", "a", "[1..]) 0}");
  /* Sixteen parts to a bound, and not one more. */
  for (unsigned extra = 0; extra < 2; extra++) {
    char s[1024] =
        "fn w(a,b){a[0]=1 b[0]=1}" M "let mut a=array(40) let n=1 w(";
    char bound[256] = "n";
    for (unsigned k = 1; k < BOUND_TERMS + extra; k++)
      strcat(bound, "+n");
    size_t used = strlen(s);
    snprintf(s + used, sizeof s - used, "a[..%s],a[%s..]) a[0]}", bound, bound);
    Error e;
    Program *p = build(s, &e);
    REQUIRE((p == NULL) == extra &&
            (!extra || (e.code == 223 && e.at.start == used)));
    release(p);
  }
}
static void diagnostics(void) {
  /* An owner is not a value. */
  AT(213, P M "let p=" NEWP " let q=", "p", " 0}");
  AT(213, P END M "let p=" NEWP " end(", "p", ") 0}");
  AT(213, P "fn f(p:P)->P{", "p", "}" M "0}");
  AT(213, P M "let p=" NEWP " let b=", "p", ".b 0}");
  AT(213, Q M "let q=Q{p:" NEWP ",t:" NEWT ",k:true} let t=", "q", ".t 0}");
  AT(213, P "fn f(b:own u8[]){}" M "let p=" NEWP " f(", "p", ".b) 0}");
  AT(213, P "struct R{p:P}" M "let p=" NEWP " let r=R{p:", "p", "} 0}");
  AT(213, P M "let b=own(u8,1) let p=P{n:1,b:", "b", "} 0}");
  /* Nor can it be taken apart. */
  AT(229, P M "let p=" NEWP " let b=move(", "p", ".b) 0}");
  AT(229, Q M "let q=Q{p:" NEWP ",t:" NEWT ",k:true} let t=move(", "q",
     ".t) 0}");
  AT(229, Q M "let q=Q{p:" NEWP ",t:" NEWT ",k:true} let t=move(", "q",
     ".t.a) 0}");
  AT(229, P "fn f(p){let b=move(", "p", ".b) p.n}" M "0}");
  AT(208, P M "let p=" NEWP " let n=move(", "p", ".n) 0}");
  /* Use after a move, of the whole or of any part. */
#define GONE P M "let mut p=" NEWP " let q=move(p) "
  AT(226, GONE "len(", "p", ".b)}");
  AT(226, GONE, "p", ".n}");
  AT(226, GONE, "p", ".n=1 0}");
  AT(226, GONE, "p", ".b[0]=1u8 0}");
  AT(226, GONE, "p", ".b=own(u8,1) 0}");
  AT(226, GONE "let r=move(", "p", ") 0}");
  AT(226, GONE "len(", "p", ".b[..])}");
  AT(226, P M "let b=own(u8,1) let p=P{n:1,b:move(b)} len(", "b", ")}");
  AT(226, T M "let b=own(1) let t=T{a:move(b),c:move(", "b", ")} 0}");
  AT(226, P "fn t(p){let q=move(p) q.n}" M "let mut p=" NEWP " ", "p",
     ".n=t(move(p)) 0}");
  AT(226, P END M "let p=" NEWP " if true{end(move(p))} ", "p", ".n}");
  AT(226, P END M "let p=" NEWP " while true{end(", "move", "(p))} 0}");
  /* No move or replacement of what a slice reads. */
  AT(228, P M "let p=" NEWP " let s=p.b[..] let q=move(", "p", ") 0}");
  AT(228, P M "let mut p=" NEWP " let s=p.b[..] ", "p", "=" NEWP " 0}");
  AT(228, P M "let mut p=" NEWP " let s=p.b[..] ", "p", ".b=own(u8,1) 0}");
  AT(228, Q M "let mut q=Q{p:" NEWP ",t:" NEWT ",k:true} let s=q.t.c[..] ", "q",
     ".t=" NEWT " 0}");
  AT(228, P "fn f(s:u8[],p:P){}" M "let p=" NEWP " f(p.b[..],move(", "p",
     ")) 0}");
  AT(216, P M "let mut p=" NEWP " let s=p.b[..] ", "p", ".b[0]=1u8 0}");
  VALUE(P M "let mut p=" NEWP " let s=p.b[..] p.n=1 len(s)+p.n}", 4);
  /* Mutability and loans are those of the binding. */
  AT(209, P M "let p=" NEWP " ", "p", ".n=1 0}");
  AT(209, P M "let p=" NEWP " ", "p", ".b[0]=1u8 0}");
  AT(209, P M "let p=" NEWP " ", "p", "=" NEWP " 0}");
  AT(209, P "fn f(p:P){", "p", ".n=1}" M "0}");
  AT(209, P "fn f(p:P){", "p", ".b=own(u8,1)}" M "0}");
  AT(225, P "fn w(b){b[0]=1u8}" M "let p=" NEWP " w(", "p", ".b[..]) 0}");
  AT(223, P "fn w(a,b){a[0]=1u8 b[0]=1u8}" M "let mut p=" NEWP " w(", "p",
     ".b[..],p.b[..]) 0}");
  AT(223, P "fn w(a){a[0]=1u8}" M "let mut p=" NEWP " let s=p.b[..] w(", "p",
     ".b[..]) 0}");
  /* Types are nominal, and elements agree. */
  AT(208, P "struct R{n:u64,b:own u8[]}" END M "end(", "R",
     "{n:1,b:own(u8,1)}) 0}");
  AT(208, P M "let p=P{n:1,b:", "own", "(1)} 0}");
  AT(208, P M "let p=P{n:1,b:", "1u8", "} 0}");
  AT(208, P M "let a=[1u8] let p=P{n:1,b:", "a", "[..]} 0}");
  AT(208, P M "let mut p=" NEWP " p.b=", "own", "(1) 0}");
  AT(208, P M "let mut p=" NEWP " p.n=", "own", "(1) 0}");
  AT(208, P T M "let mut p=" NEWP " p=", "T", "{a:own(1),c:own(1)} 0}");
  AT(208, P M "return ", "P", "{n:1,b:own(u8,1)}}");
  AT(208, P "fn f(c){if c{return " NEWP "} ", "own", "(u8,1)}" M "0}");
  AT(208, P "fn f(c){if c{return " NEWP "} ", "1", "}" M "0}");
  AT(208, P M "let p=" NEWP " p.b", ".", "x}");
  AT(208, P M "let p=" NEWP " len(", "p", ".n)}");
  AT(208, P M "let p=" NEWP " len(", "p", ")}");
  AT(208, P M "let p=" NEWP " ", "p", "[0]}");
  AT(208, P M "let p=" NEWP " if move(p)", "==", "1{} 0}");
  AT(219, P M "let p=" NEWP " p.", "z", "}");
  AT(220, P M "let p=", "P", "{n:1} 0}");
  AT(207, P M "let p=P{b:own(u8,1),", "b", ":own(u8,1)} 0}");
  /* A member cannot leave a temporary, which would lose the rest. */
  AT(208, P "fn f(){" NEWP "}" M "f()", ".", "n}");
  AT(208, P M "let p=" NEWP " move(p)", ".", "n}");
  AT(102, P "fn f(){" NEWP "}" M "if true{", "f", "()} 0}");
  /* An owner needs a value from the start. */
  AT(221, P M "let mut ", "p", ":P 0}");
  VALUE(P M "let p:P=" NEWP " p.n}", 7);
  /* What a member can be. */
  AT(221, "struct A{b:u8", "[", "]}" M "0}");
  AT(221, P "struct A{b:own ", "P", "[]}" M "0}");
  AT(102, "struct A{b:own u8", "}", M "0}");
  AT(221, "struct A{n:u64,b:", "A", "}" M "0}");
  AT(221, P M "region{let a=alloc(", "P", ",1)} 0}");
  AT(221, P M "let a=[", "P", "{n:1,b:own(u8,1)}] 0}");
  AT(208, P M "", "cast", "(P,1)}");
}
/* What the uses of a parameter without a type settle. */
static void inference(void) {
  /* A field only one struct has makes it that struct, which it then owns. */
  VALUE(P "fn f(p){p.n+len(p.b)}" M "f(" NEWP ")}", 10);
  AT(213, P "fn f(p){p.n}" M "let p=" NEWP " f(", "p", ")}");
  /* Moving it says that it is an owner, and a caller says which. */
  VALUE(P "fn id(x){move(x)}fn g(x){id(move(x))}" M "let p=g(" NEWP ") p.n}",
        7);
  VALUE(P "fn id(x){move(x)}" M "let b=id(own(u8,3)) len(b)}", 3);
  AT(208, P "fn id(x){move(x)}" M "let b=id(own(u8,3)) let p=id(", "P",
     "{n:1,b:own(u8,1)}) 0}");
  VALUE(P "fn id(x){let y=move(x) move(y)}fn n(x){let y=id(move(x)) y.n}" M
          "n(" NEWP ")}",
        7);
  /* Passing it to a function that takes one says the same. */
  VALUE(P END "fn f(x){end(move(x))}" M "f(" NEWP ") 1}", 1);
  AT(213, P END "fn f(x){end(", "x", ")}" M "0}");
  /* Struct results, and several parameters found one after the other. */
  VALUE(P "fn mk(n){P{n:n,b:own(u8,n)}}"
          "fn f(a,b,c){let x=move(c) x.n*100+a.n*10+len(b.b)}" M
          "f(mk(1),mk(2),mk(3))}",
        312);
  /* The struct that owns nothing is still found by its field. */
  VALUE(P "struct V{x:u64}fn f(v){v.x+1}" M "let v=V{x:3} f(v)+v.x}", 7);
  VALUE(P "fn f(x){x[0]=x[0]+1}" M "let mut a=[1] f(a[..]) a[0]}", 2);
  VALUE(P "fn f(x){let y=x y}" M "f(3)}", 3);
  AT(224, P "struct R{n:u64,c:own u8[]}fn f(p){p", ".", "n}" M "0}");
  AT(224, P "fn f(", "x", "){let y=move(x)}" M "0}");
}
/* Releases, in order, as the digest that a run keeps of their lengths. */
static void ordered(int line, const char *s, const unsigned *lengths) {
  uint64_t want = 0, v;
  while (*lengths)
    want = want * 31 + *lengths++;
  Error e;
  Program *p = build(s, &e);
  Run run = {.fuel = FUEL};
  if (!p || !balanced(p, &run, &v, &e) || run.order != want) {
    fprintf(stderr, "line %d: another order of release\n%s\n", line, s);
    exit(1);
  }
  release(p);
}
#define ORDER(s, ...) ordered(__LINE__, s, (const unsigned[]){__VA_ARGS__, 0})
static void order(void) {
  /* The last member first, whatever order the construction had. */
  ORDER(T M "let t=T{a:own(1),c:own(2)} 0}", 2, 1);
  ORDER(T M "let t=T{c:own(2),a:own(1)} 0}", 2, 1);
  ORDER(Q M "let q=Q{p:P{n:0,b:own(u8,1)},t:T{a:own(2),c:own(3)},k:true} 0}", 3,
        2, 1);
  /* The last owner first, each whole. */
  ORDER(T M "let t=T{a:own(1),c:own(2)} let b=own(3) let u=T{a:own(4),c:own(5)}"
            " 0}",
        5, 4, 3, 2, 1);
  /* A replaced member goes once the new value exists, a struct as a whole. */
  ORDER(T M "let mut t=T{a:own(1),c:own(2)} t.a=own(3) 0}", 1, 2, 3);
  ORDER(T M "let mut t=T{a:own(1),c:own(2)} t=T{a:own(3),c:own(4)} 0}", 2, 1, 4,
        3);
  ORDER(Q M "let mut q=Q{p:P{n:0,b:own(u8,1)},t:T{a:own(2),c:own(3)},k:true} "
            "q.t=T{a:own(4),c:own(5)} 0}",
        3, 2, 5, 4, 1);
  ORDER(T M "let mut t=T{a:own(1),c:own(2)} let u=move(t) t=T{a:own(3),c:"
            "own(4)} 0}",
        2, 1, 4, 3);
  /* A callee that keeps what it takes releases it at its end. */
  ORDER(T "fn f(t:T){let b=own(3)}" M "let a=own(4) f(T{a:own(1),c:own(2)}) 0}",
        3, 2, 1, 4);
}
static void budget(void) {
  /* A struct costs nothing. Each of its buffers counts as one alone does. */
  VALUE(T M "let t=T{a:own(1048575),c:own(1)} len(t.a)}", 1048575);
  AT(405, T M "let t=T{a:own(1048575),c:", "own", "(2)} 0}");
  /* The old member still counts while the new one is made. */
  AT(405, T M "let mut t=T{a:own(1048575),c:own(1)} t.a=", "own", "(1) 0}");
  VALUE(T M "let mut t=T{a:own(1048574),c:own(1)} t.a=own(1) t.a=own(1048574) "
            "len(t.a)}",
        1048574);
  VALUE(T M "let t=T{a:own(0),c:own(0)} region{let mut i=0 "
            "while i<4094{let b=alloc(0) i=i+1} return i}}",
        4094);
  AT(405,
     T M "let t=T{a:own(0),c:own(0)} region{let mut i=0 "
         "while i<4095{let b=",
     "alloc", "(0) i=i+1} return i}}");
  /* Fuel counts what is copied: a member by member construction and move, and
     nothing for the elements. CONSTANT, NEW and its elements twice, MAKE and
     its two members, MOVE and two, CONSTANT, DROP, RETURN. */
  Error e;
  uint64_t v;
  Program *p = build(T M "let t=T{a:own(10),c:own(20)} let u=move(t) 0}", &e);
  uint64_t least = 0;
  while (p && !balanced(p, &(Run){.fuel = least}, &v, &e)) {
    REQUIRE(e.code == 3 && least < 100);
    least++;
  }
  REQUIRE(p && least == 43);
  release(p);
}
/* Fails each host allocation in turn, wherever ownership is at that point. */
static void host_failure(void) {
  const char *s =
      Q "fn mk(n){Q{p:P{n:n,b:own(u8,n)},t:T{a:own(n),c:own(n+1)},k:true}}"
        "fn two(x,y:Q){let mut z=move(x) z.t=T{a:own(2),c:own(1)} "
        "let w=own(3) move(z)}" M
        "let mut q=mk(1) q.p=P{n:3,b:own(u8,4)} region{let r=alloc(2) "
        "q=two(move(q),mk(2)) q.t.c=own(5)} q=mk(3) q.t.a[0]=len(q.t.c) "
        "q.t.a[0]}";
  Error e;
  uint64_t v;
  Program *p = build(s, &e);
  Run run = {.fuel = FUEL};
  REQUIRE(p && balanced(p, &run, &v, &e) && v == 4);
  unsigned made = run.allocations;
  /* mk makes three buffers, two makes three, and main three of its own. */
  REQUIRE(made == 15);
  for (unsigned k = 1; k <= made; k++) {
    Run failing = {.fuel = FUEL, .fail_at = k};
    REQUIRE(!balanced(p, &failing, &v, &e));
    REQUIRE(e.code == 406 && failing.allocations == k - 1);
  }
  /* And runs out of fuel at every step. */
  for (uint64_t fuel = 0; !balanced(p, &(Run){.fuel = fuel}, &v, &e); fuel++)
    REQUIRE(e.code == 3 && fuel < 1000);
  release(p);
}

int main(void) {
  semantics();
  layout();
  limits();
  disjoint();
  diagnostics();
  inference();
  order();
  budget();
  host_failure();
  return 0;
}
