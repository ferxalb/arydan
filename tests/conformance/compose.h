/* Shared by the suites on structs that own buffers. */
#ifndef COMPOSE_H
#define COMPOSE_H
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
static inline Program *build(const char *s, Error *e) {
  return compile((const unsigned char *)s, strlen(s), e);
}
/* Evaluates and requires every host allocation to have been released. */
static inline bool balanced(const Program *p, Run *run, uint64_t *v, Error *e) {
  bool ok = evaluate_run(p, run, v, e);
  REQUIRE(run->allocations == run->releases);
  REQUIRE(!run->abandoned);
  return ok;
}
#define M "fn main()->u64{"
/* One buffer and a number, two buffers, and both nested. */
#define P "struct P{n:u64,b:own u8[]}"
#define T "struct T{a:own u64[],c:own u64[]}"
#define Q P T "struct Q{p:P,t:T,k:bool}"
#define NEWP "P{n:7,b:own(u8,3)}"
#define NEWT "T{a:own(2),c:own(4)}"
#define END "fn end(p:P){}"
#endif
