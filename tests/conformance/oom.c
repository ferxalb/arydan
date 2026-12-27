/* Fails each host allocation of the compiler, the interpreter and the native
   backend in turn. Every failure must be reported as such and release what was
   already taken. Needs a linker with --wrap. */
#include "backend/native/native.h"
#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t, size_t);
void *__wrap_realloc(void *, size_t);
void __wrap_free(void *);
static unsigned countdown, made;
static int outstanding;
/* The bytes of the largest calloc since it was last cleared. */
static size_t largest;
static void *count(void *p) {
  outstanding += p != NULL;
  return p;
}
static bool fails(void) {
  made++;
  return countdown && !--countdown;
}
void *__wrap_malloc(size_t n) {
  return fails() ? NULL : count(__real_malloc(n));
}
void *__wrap_calloc(size_t n, size_t m) {
  if (n * m > largest)
    largest = n * m;
  return fails() ? NULL : count(__real_calloc(n, m));
}
void *__wrap_realloc(void *p, size_t n) {
  if (fails())
    return NULL;
  void *grown = __real_realloc(p, n);
  outstanding += !p && grown;
  return grown;
}
void __wrap_free(void *p) {
  outstanding -= p != NULL;
  __real_free(p);
}

/* The native backend: every allocation fails once, those that grow the text
   among them, and no object is left. The interpreter is not run here. */
static unsigned emitted(const Program *p) {
  Error e;
  int before = outstanding;
  unsigned failures = 0;
  for (unsigned k = 1;; k++) {
    Object o;
    countdown = k;
    Observer watch = {0};
    bool ok = emit_observed(p, find_target("x86_64-linux"), &o, &e, &watch);
    REQUIRE(k < 64 && !watch.repeated);
    if (ok) {
      REQUIRE(countdown); /* nothing failed that was tried again */
      REQUIRE(outstanding == before + 1);
      free_object(&o);
      break;
    }
    REQUIRE(e.code == 4 && !o.bytes && !o.size && outstanding == before);
    failures++;
  }
  /* With the executable too: one more, and neither is left. */
  for (unsigned k = 1;; k++) {
    Object o, image;
    countdown = k;
    if (emit_program(p, find_target("x86_64-linux"), MODE_RESULT, &o, &image,
                     &e)) {
      REQUIRE(k == failures + 2 && outstanding == before + 2);
      free_object(&o);
      free_object(&image);
      break;
    }
    REQUIRE(e.code == 4 && !o.bytes && !image.bytes && !image.size &&
            outstanding == before);
  }
  countdown = 0;
  return failures;
}
/* Typed storage and aggregates: the compiler's and the interpreter's host
   failures, then the bytes one buffer of each width asks for. */
static void typed(void) {
  const char *s = "enum E:u8{A=1,B=2}struct P{x:u8,e:E}struct Q{p:P,n:u32}"
                  "fn f(x:u8[],q:Q)->Q{let mut r=q r.p.x=x[0] r}"
                  "fn w(x,v){x[4]=v 0}"
                  "fn main()->u64{let mut a=array(u8,3) a[0]=7u8 let b=copy(a) "
                  "region{let mut c=alloc(u16,5) let n=w(c[..],1u16) "
                  "let q=f(a[..],Q{p:P{x:b[0],e:E::B},n:9u32}) "
                  "return cast(u64,q.p.x)+cast(u64,c[4])+cast(u64,q.n)}}";
  Error e;
  Program *p = NULL;
  for (unsigned k = 1; !p; k++) {
    countdown = k;
    made = 0;
    p = compile((const unsigned char *)s, strlen(s), &e);
    if (!p)
      REQUIRE(made >= k && e.code == 4 && !outstanding);
    REQUIRE(k < 64);
  }
  unsigned region = 0;
  for (unsigned k = 1;; k++) {
    countdown = k;
    uint64_t value = 0;
    bool ok = evaluate(p, &value, &e);
    REQUIRE(outstanding == 1 && k < 64);
    if (ok) {
      REQUIRE(value == 17);
      break;
    }
    REQUIRE(e.code == 4 || e.code == 406);
    region += e.code == 406;
  }
  REQUIRE(region == 1);
  countdown = 0;
  REQUIRE(emitted(p) >= 5);
  release(p);
  REQUIRE(!outstanding);
  static const struct {
    const char *type;
    size_t bytes;
  } widths[] = {{"u8", 1}, {"bool", 1}, {"i16", 2}, {"u32", 4}, {"u64", 8}};
  for (unsigned i = 0; i < sizeof widths / sizeof *widths; i++) {
    char source[128];
    snprintf(source, sizeof source,
             "fn main()->u64{region{let a=alloc(%s,1048576) return len(a)}}",
             widths[i].type);
    p = compile((const unsigned char *)source, strlen(source), &e);
    REQUIRE(p);
    largest = 0;
    uint64_t value = 0;
    REQUIRE(evaluate(p, &value, &e) && value == 1048576);
    /* Elements are stored at their own width, so the buffer is the largest
       request and exceeds the element bytes by less than one word. */
    REQUIRE(largest >= value * widths[i].bytes);
    REQUIRE(largest < value * widths[i].bytes + 8);
    release(p);
  }
}
/* Owned buffers wherever they can be when an allocation fails: held by a
   caller, moved into a call, about to be replaced, returned. */
static void owned(void) {
  const char *s =
      "fn wider(b){let mut c=own(u16,len(b)+1) let old=move(b) move(c)}"
      "fn end(b:own u16[]){let c=own(1)}"
      "fn main(){let mut a=own(u16,1) let mut n=0 while n<3{a=wider(move(a)) "
      "region{let r=alloc(2) end(own(u16,2))} n=n+1} a=own(u16,9) len(a)}";
  Error e;
  Program *p = NULL;
  for (unsigned k = 1; !p; k++) {
    countdown = k;
    p = compile((const unsigned char *)s, strlen(s), &e);
    REQUIRE(p || (e.code == 4 && !outstanding));
    REQUIRE(k < 64);
  }
  unsigned failures = 0;
  for (unsigned k = 1;; k++) {
    countdown = k;
    uint64_t value = 0;
    bool ok = evaluate(p, &value, &e);
    REQUIRE(outstanding == 1 && k < 64);
    if (ok) {
      REQUIRE(value == 9);
      break;
    }
    REQUIRE(e.code == 4 || e.code == 406);
    failures += e.code == 406;
  }
  /* One to start, four in each round and one to finish. */
  REQUIRE(failures == 14);
  countdown = 0;
  REQUIRE(emitted(p) >= 5);
  release(p);
  REQUIRE(!outstanding);
}
/* Structs of owned buffers: half made, moved into a call, with a member about
   to be replaced. */
static void composed(void) {
  const char *s =
      "struct P{n:u64,b:own u8[]}struct Q{p:P,a:own u64[]}"
      "fn mk(n){Q{p:P{n:n,b:own(u8,n)},a:own(n+1)}}"
      "fn two(x,y){let mut z=move(x) z.p=move(y) z.a=own(3) move(z)}"
      "fn main(){let mut q=mk(2) let mut n=0 while n<2{region{let r=alloc(2) "
      "q=two(move(q),P{n:n,b:own(u8,4)})} n=n+1} q=mk(5) len(q.a)+q.p.n}";
  Error e;
  Program *p = NULL;
  for (unsigned k = 1; !p; k++) {
    countdown = k;
    p = compile((const unsigned char *)s, strlen(s), &e);
    REQUIRE(p || (e.code == 4 && !outstanding));
    REQUIRE(k < 64);
  }
  unsigned failures = 0;
  for (unsigned k = 1;; k++) {
    countdown = k;
    uint64_t value = 0;
    bool ok = evaluate(p, &value, &e);
    REQUIRE(outstanding == 1 && k < 64);
    if (ok) {
      REQUIRE(value == 11);
      break;
    }
    REQUIRE(e.code == 4 || e.code == 406);
    failures += e.code == 406;
  }
  /* Two for each value made, three in each round. */
  REQUIRE(failures == 10);
  countdown = 0;
  REQUIRE(emitted(p) >= 5);
  release(p);
  REQUIRE(!outstanding);
}
/* A module and an instance that are both read twice, because their numbers take
   their types from their uses, with a byte literal and storage lent whole. */
static void contextual(void) {
  const char *s = "generic fn low(x){x&15}"
                  "fn at(x:u8[],n:u64)->u8{let y:u8=200 x[n]^(y&low(1u8))}"
                  "fn main()->u64{let a=b\"\\x02A\" let n:u8=3 "
                  "cast(u64,low(n)+at(a,0)+at(b\"\\x05\",0))}";
  Error e;
  Program *p = NULL;
  unsigned failures = 0;
  for (unsigned k = 1; !p; k++) {
    countdown = k;
    made = 0;
    p = compile((const unsigned char *)s, strlen(s), &e);
    if (!p) {
      REQUIRE(made >= k && e.code == 4 && !outstanding);
      failures++;
    }
    REQUIRE(k < 64);
  }
  countdown = 0;
  uint64_t value = 0;
  /* One parser for each of the two readings of the module and of the two of
     its instance, beside the tables. */
  REQUIRE(failures >= 6 && evaluate(p, &value, &e) && value == 10);
  release(p);
  REQUIRE(!outstanding);
}
static void direct(void) {
  static char s[60000];
  size_t n = 0;
  /* Enough code for the text and the list of calls to grow more than once. Each
     function leaves out the second check of a division by 0. */
  for (unsigned k = 0; k < 60; k++)
    n += (size_t)snprintf(s + n, sizeof s - n,
                          "fn f%u(a:u64,b:u8)->u64{let c=a+3 let d=c*a "
                          "let e=b/7u8 d/c+d%%c+cast(u64,e)+(a<<2)+(d%%9)}\n",
                          k);
  n += (size_t)snprintf(s + n, sizeof s - n, "fn main()->u64{let mut t=0 ");
  for (unsigned k = 0; k < 60; k++)
    n += (size_t)snprintf(s + n, sizeof s - n,
                          "t=f%u(1,2u8) t=f%u(t%%5,9u8) "
                          "t=f%u(2,2u8) t=f%u(t%%7,9u8) ",
                          k, k, k, k);
  n += (size_t)snprintf(s + n, sizeof s - n, "t}");
  REQUIRE(n < sizeof s);
  Error e;
  countdown = 0;
  Program *p = compile((const unsigned char *)s, n, &e);
  REQUIRE(p);
  /* Four workspaces, the object, and at least two steps of each list. */
  REQUIRE(emitted(p) >= 9);
  release(p);
  REQUIRE(!outstanding);
}
int main(void) {
  typed();
  owned();
  composed();
  direct();
  contextual();
  const char *s = "fn f(x:u64[])->u64{x[0]} fn w(x,n){x[0]=n f(x)}"
                  "fn main()->u64{let a=[3] let mut n=0 while n<2{region{"
                  "let mut b=alloc(4) b[n]=a[0] n=n+w(b[n..],3)-2}} n}";
  Error e;
  unsigned failures = 0;
  Program *p = NULL;
  for (unsigned k = 1; !p; k++) {
    countdown = k;
    made = 0;
    p = compile((const unsigned char *)s, strlen(s), &e);
    if (!p) {
      REQUIRE(made >= k && e.code == 4 && !outstanding);
      failures++;
    }
    REQUIRE(k < 64);
  }
  countdown = 0;
  REQUIRE(failures >= 3 && outstanding == 1);
  /* validate reports a host failure as a rejection, never as success. */
  for (unsigned k = 1;; k++) {
    countdown = k;
    bool ok = validate(&p->ir);
    REQUIRE(outstanding == 1 && k < 64);
    if (ok) {
      REQUIRE(k > 1);
      break;
    }
  }
  unsigned frame = 0, region = 0;
  for (unsigned k = 1;; k++) {
    countdown = k;
    uint64_t value = 0;
    bool ok = evaluate(p, &value, &e);
    REQUIRE(outstanding == 1 && k < 64);
    if (ok) {
      REQUIRE(value == 2);
      break;
    }
    REQUIRE(e.code == 4 || e.code == 406);
    frame += e.code == 4;
    region += e.code == 406;
  }
  REQUIRE(frame >= 1 && region == 2);
  countdown = 0;
  release(p);
  REQUIRE(!outstanding);
  return 0;
}
