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
static void reject(const char *s, unsigned code, unsigned a, unsigned b) {
  Error e;
  REQUIRE(!build(s, &e));
  REQUIRE(e.code == code && e.at.start == a && e.at.end == b);
}
static void check(const char *s, unsigned code, uint64_t value) {
  Error e;
  Program *p = build(s, &e);
  if (p) {
    uint64_t got = 0;
    if (evaluate(p, &got, &e))
      REQUIRE(!code && got == value);
    release(p);
  }
  REQUIRE(e.code == code);
}
static void malformed(void) {
  reject("fn other()->u64{0}", 201, 3, 8);
  reject("fn main()->i64{0}", 202, 11, 14);
  reject("fn main()->u64{18446744073709551616}", 203, 15, 35);
  reject("fn main()->u64{1*2}", 101, 16, 17);
  reject("fn main()->u64{\xf0\x9f\x92\xa1}", 101, 15, 19);
  reject("fn main()->u64{1", 105, 16, 16);
  reject("fn main()->u64{1} fn", 102, 18, 20);
  reject("fn main()->u64{1+}", 104, 17, 18);
  reject("", 102, 0, 0);
  reject("\xff", 11, 0, 1);
  reject("\xf1\x80", 11, 0, 2);
  check("fn main()->u64{let x=x x}", 204, 0);
  check("fn main()->u64{let x=y let y=1 x}", 204, 0);
  check("fn main()->u64{let x=1 let x=2 x}", 207, 0);
  check("fn main()->u64{main()}", 205, 0);
  check("fn a(x:u64)->u64{x} fn main()->u64{a()}", 206, 0);
  check("fn main(x:u64)->u64{x}", 206, 0);
  check("fn main()->u64{18446744073709551615+0}", 0, UINT64_MAX);
  Error e;
  Program *p = build("fn main()->u64{18446744073709551615+0+1+2}", &e);
  uint64_t v;
  REQUIRE(p && !evaluate(p, &v, &e) && e.code == 401 && e.at.start == 37 &&
          e.at.end == 38);
  release(p);
}
static void limits(void) {
  static char s[BYTES + 2];
  strcpy(s, "fn main()->u64{0}");
  memset(s + 17, ' ', BYTES - 17);
  check(s, 0, 0);
  s[BYTES] = ' ';
  check(s, 1, 0);
  memset(s, '(', BYTES);
  s[BYTES] = 0;
  check(s, 102, 0);
  strcpy(s, "fn main()->u64{");
  for (unsigned j = 1; j < TERMS; j++)
    strcat(s, "1+");
  strcat(s, "1}");
  check(s, 0, TERMS);
  strcpy(s + strlen(s) - 1, "+1}");
  check(s, 2, 0);
  strcpy(s, "fn f0()->u64{0}");
  for (unsigned j = 1; j <= 17; j++)
    snprintf(s + strlen(s), sizeof s - strlen(s), "fn f%u()->u64{f%u()+f%u()}",
             j, j - 1, j - 1);
  strcat(s, "fn main()->u64{f17()}");
  check(s, 301, 0);
}
static void deterministic(void) {
  Error e;
  const char *s = "fn main()->u64{1+2}";
  Program *a = build(s, &e), *b = build(s, &e);
  FILE *x = tmpfile(), *y = tmpfile();
  REQUIRE(a && b && x && y && emit_c(a, x) && emit_c(b, y));
  rewind(x);
  rewind(y);
  int c;
  do {
    c = fgetc(x);
    REQUIRE(c == fgetc(y));
  } while (c != EOF);
  REQUIRE(!ferror(x) && !ferror(y));
  fclose(x);
  fclose(y);
  release(a);
  release(b);
}
static void invalid_ir(void) {
  Error e;
  Program *p = build("fn id(x:u64)->u64{x}fn main()->u64{id(1)+2}", &e);
  REQUIRE(p && validate(&p->ir));
  IR *r = &p->ir;
#define BAD(field, val)                                                        \
  do {                                                                         \
    r->field = val;                                                            \
    REQUIRE(!validate(r));                                                     \
  } while (0)
  BAD(ins[2].target, 1);
  r->ins[2].target = 0;
  BAD(ins[2].n, 255);
  r->ins[2].n = 1;
  BAD(ins[4].arg[0], 0);
  BAD(ins[4].arg[0], 4);
  r->ins[4].arg[0] = 2;
  BAD(ins[4].type, 0);
  r->ins[4].type = U64;
  BAD(ins[4].at.end, BYTES + 1);
  r->ins[4].at.end = r->ins[4].at.start + 1;
  REQUIRE(validate(r));
  BAD(count, OPS + 1);
  release(p);
}
// Two base-2^32 limbs, with an untruncated high limb.
static void oracle(void) {
  uint64_t seed = 13;
  for (unsigned n = 0; n < 512; n++) {
    char s[1024] = "fn main()->u64{";
    uint64_t hi = 0, lo = 0;
    for (unsigned j = 0; j <= n % 31; j++) {
      seed = seed * UINT64_C(6364136223846793005) + 1;
      uint64_t x = n % 2 ? seed : seed >> 32;
      lo += x & UINT32_MAX;
      hi += (x >> 32) + (lo >> 32);
      lo &= UINT32_MAX;
      snprintf(s + strlen(s), sizeof s - strlen(s), "%s%" PRIu64, j ? "+" : "",
               x);
    }
    strcat(s, "}");
    check(s, hi > UINT32_MAX ? 401 : 0, (hi << 32) | lo);
  }
}
int main(void) {
  malformed();
  limits();
  invalid_ir();
  deterministic();
  oracle();
  return 0;
}
