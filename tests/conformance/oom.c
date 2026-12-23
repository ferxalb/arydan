/* Fails each host allocation of the compiler and the interpreter in turn. Every
   failure must be reported as such and release what was already taken. Needs a
   linker with --wrap. */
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
void __real_free(void *);
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t, size_t);
void __wrap_free(void *);
static unsigned countdown, made;
static int outstanding;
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
  return fails() ? NULL : count(__real_calloc(n, m));
}
void __wrap_free(void *p) {
  outstanding -= p != NULL;
  __real_free(p);
}

int main(void) {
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
