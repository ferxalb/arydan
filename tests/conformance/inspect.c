/* The records that the driver has from Erydan, byte for byte against text that
   is written out here: diagnostics of each form and width, every version of the
   inspection of one program, refusals, all effects, and names as long as a file
   lets them be. */
#include "../../driver/inspect.h"
#include "../../driver/sha256.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static const char path[] = "inspect_test.out";
static char got[1 << 21], want[1 << 21];
static size_t seen;
/* What was printed since the last time. */
static void expect(const char *text) {
  REQUIRE(!fflush(stdout));
  FILE *in = fopen(path, "rb");
  REQUIRE(in && !fseek(in, (long)seen, SEEK_SET));
  const size_t n = fread(got, 1, sizeof got - 1, in);
  fclose(in);
  got[n] = 0;
  seen += n;
  if (strcmp(got, text)) {
    fprintf(stderr, "got  %.2000s\nwant %.2000s\n", got, text);
    exit(1);
  }
}
static void diagnostics(void) {
  const Source sources[] = {{.name = NULL}, {.name = "geometry"},
                            {.name = "std::text"}, {.name = "std"}};
  REQUIRE(report((Error){1, {0, 0}, "m", 0}, NULL) == 1);
  expect("{\"code\":\"E001\",\"kind\":\"diagnostic\",\"message\":\"m\",\"ok\":"
         "false,\"repairs\":[],\"span\":{\"end\":0,\"start\":0},\"version\":1}\n");
  REQUIRE(report((Error){99, {7, UINT32_MAX}, "two words", 1}, sources) == 1);
  expect("{\"code\":\"E099\",\"kind\":\"diagnostic\",\"message\":\"two words\","
         "\"module\":\"geometry\",\"ok\":false,\"repairs\":[],\"span\":{\"end\":"
         "4294967295,\"start\":7},\"version\":2}\n");
  REQUIRE(report((Error){100, {1, 2}, "", 2}, sources) == 1);
  expect("{\"code\":\"E100\",\"kind\":\"diagnostic\",\"message\":\"\",\"module\""
         ":\"std::text\",\"ok\":false,\"repairs\":[],\"span\":{\"end\":2,"
         "\"start\":1},\"version\":3}\n");
  REQUIRE(report((Error){9, {1, 2}, "m", 3}, sources) == 1);
  expect("{\"code\":\"E009\",\"kind\":\"diagnostic\",\"message\":\"m\","
         "\"module\":\"std\",\"ok\":false,\"repairs\":[],\"span\":{\"end\":2,"
         "\"start\":1},\"version\":2}\n");
  for (unsigned code = 1; code < 600; code++) {
    const bool two = code == 10 || code == 12 || code == 13 || code == 15 ||
                     code == 16 || code == 17;
    REQUIRE(report((Error){code, {0, 0}, "m", 0}, NULL) == (two ? 2 : 1));
    snprintf(want, sizeof want,
             "{\"code\":\"E%03u\",\"kind\":\"diagnostic\",\"message\":\"m\","
             "\"ok\":false,\"repairs\":[],\"span\":{\"end\":0,\"start\":0},"
             "\"version\":1}\n", code);
    expect(want);
  }
}
/* Compiles `count` sources and has the library behind them. */
static Program *made(Source *sources, unsigned count) {
  for (unsigned k = 0; k < count; k++)
    sources[k].bytes = strlen((const char *)sources[k].text);
  for (unsigned k = 0; k < STANDARD_MODULES; k++)
    sources[count + k] = *standard_source(k);
  Error e;
  Program *p = compile_modules(sources, count, &e);
  if (!p)
    fprintf(stderr, "E%u %u %u %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
#define TEXT(s) (const unsigned char *)(s)
static void refused(const Program *p, const Source *s, unsigned version,
                    const char *what, unsigned needed, Span at) {
  REQUIRE(inspect(p, s, version) == 2);
  snprintf(want, sizeof want,
           "{\"code\":\"E013\",\"kind\":\"diagnostic\",\"message\":\"%s needs "
           "inspection version %u\",\"ok\":false,\"repairs\":[],\"span\":{"
           "\"end\":%u,\"start\":%u},\"version\":1}\n",
           what, needed, at.end, at.start);
  expect(want);
}
static void one_file(void) {
  /* One function for each version from 2 to 4, in this order. */
  Source s[1 + STANDARD_MODULES] = {{.text = TEXT("fn a(x:i8,mut_:mut u8[]){x} "
                                                  "fn b(){own(1)} "
                                                  "struct S{o:own u8[]} "
                                                  "fn c(s:S){} "
                                                  "fn main(){0}")}};
  Program *p = made(s, 1);
  REQUIRE(least_version(p, s) == 1);
  REQUIRE(!inspect(p, s, 1));
  snprintf(want, sizeof want,
           "{\"effects\":[],\"kind\":\"inspect\",\"ok\":true,\"returns\":"
           "\"u64\",\"span\":{\"end\":83,\"start\":79},\"symbol\":\"root::main\","
           "\"terms\":%u,\"version\":1}\n", terms(p));
  expect(want);
  refused(p, s, 2, "signature", 3, (Span){31, 32});
  refused(p, s, 3, "signature", 4, (Span){67, 68});
  REQUIRE(!inspect(p, s, 4));
  snprintf(want, sizeof want,
           "{\"effects\":[],\"entry\":\"root::main\",\"functions\":["
           "{\"parameters\":[{\"access\":\"copy\",\"inferred\":false,\"name\":"
           "\"x\",\"span\":{\"end\":6,\"start\":5},\"type\":\"i8\"},{\"access\":"
           "\"exclusive\",\"inferred\":false,\"name\":\"mut_\",\"span\":{\"end\":"
           "14,\"start\":10},\"type\":\"u8[]\"}],\"returns\":{\"inferred\":true,"
           "\"owned\":false,\"type\":\"i8\"},\"span\":{\"end\":4,\"start\":3},"
           "\"symbol\":\"root::a\"},"
           "{\"parameters\":[],\"returns\":{\"inferred\":true,\"owned\":true,"
           "\"type\":\"u64[]\"},\"span\":{\"end\":32,\"start\":31},\"symbol\":"
           "\"root::b\"},"
           "{\"parameters\":[{\"access\":\"move\",\"inferred\":false,\"name\":"
           "\"s\",\"span\":{\"end\":70,\"start\":69},\"type\":\"S\"}],"
           "\"returns\":{\"inferred\":true,\"owned\":false,\"type\":\"()\"},"
           "\"span\":{\"end\":68,\"start\":67},\"symbol\":\"root::c\"},"
           "{\"parameters\":[],\"returns\":{\"inferred\":true,\"owned\":false,"
           "\"type\":\"u64\"},\"span\":{\"end\":83,\"start\":79},\"symbol\":"
           "\"root::main\"}],\"kind\":\"inspect\",\"ok\":true,\"terms\":%u,"
           "\"version\":4}\n", terms(p));
  expect(want);
  release(p);
}
static void several(void) {
  Source s[3 + STANDARD_MODULES] = {
      {.text = TEXT("import low import high generic fn id(a){a} "
                    "fn main(){id(high::g(low::P{x:1}))}")},
      {.name = "high", .text = TEXT("import low pub fn g(p:low::P){p.x}")},
      {.name = "low", .text = TEXT("pub struct P{x:u64}")}};
  Program *p = made(s, 3);
  REQUIRE(inspect(p, s, 4) == 2);
  expect("{\"code\":\"E013\",\"kind\":\"diagnostic\",\"message\":\"program needs "
         "inspection version 5\",\"module\":\"high\",\"ok\":false,\"repairs\":[],"
         "\"span\":{\"end\":19,\"start\":18},\"version\":2}\n");
  REQUIRE(!inspect(p, s, 5));
  char revision[3][65];
  for (unsigned k = 0; k < 3; k++)
    sha256_hex(s[k].text, s[k].bytes, revision[k]);
  snprintf(want, sizeof want,
           "{\"effects\":[],\"entry\":\"root::main\",\"functions\":["
           "{\"module\":1,\"name\":\"g\",\"parameters\":[{\"access\":\"copy\","
           "\"inferred\":false,\"name\":\"p\",\"span\":{\"end\":21,\"start\":20},"
           "\"type\":\"low::P\"}],\"public\":true,\"returns\":{\"inferred\":true,"
           "\"owned\":false,\"type\":\"u64\"},\"span\":{\"end\":19,\"start\":18},"
           "\"specialized\":false,\"symbol\":\"high::g\"},"
           "{\"module\":2,\"name\":\"id\",\"parameters\":[{\"access\":\"copy\","
           "\"inferred\":true,\"name\":\"a\",\"span\":{\"end\":38,\"start\":37},"
           "\"type\":\"u64\"}],\"public\":false,\"returns\":{\"inferred\":true,"
           "\"owned\":false,\"type\":\"u64\"},\"span\":{\"end\":36,\"start\":34},"
           "\"specialized\":true,\"symbol\":\"root::id\"},"
           "{\"module\":2,\"name\":\"main\",\"parameters\":[],\"public\":false,"
           "\"returns\":{\"inferred\":true,\"owned\":false,\"type\":\"u64\"},"
           "\"span\":{\"end\":50,\"start\":46},\"specialized\":false,\"symbol\":"
           "\"root::main\"}],\"kind\":\"inspect\",\"modules\":["
           "{\"id\":0,\"imports\":[],\"name\":\"low\",\"revision\":\"sha256:%s\"},"
           "{\"id\":1,\"imports\":[0],\"name\":\"high\",\"revision\":\"sha256:%s\"},"
           "{\"id\":2,\"imports\":[0,1],\"name\":\"root\",\"revision\":\"sha256:%s"
           "\"}],\"ok\":true,\"terms\":%u,\"version\":5}\n",
           revision[2], revision[1], revision[0], terms(p));
  expect(want);
  release(p);
}
static void effects(void) {
  Source s[1 + STANDARD_MODULES] = {{.text = TEXT("import std::text fn main(){0}")}};
  Program *p = made(s, 1);
  REQUIRE(least_version(p, s) == 6);
  refused(p, s, 1, "program", 6, (Span){20, 24});
  refused(p, s, 5, "program", 6, (Span){20, 24});
  release(p);
  s[0].text = TEXT("import std::args fn main(){0}");
  p = made(s, 1);
  REQUIRE(least_version(p, s) == 7);
  refused(p, s, 6, "program", 7, (Span){20, 24});
  release(p);
  s[0].text = TEXT("import std::net import std::args fn main(){0}");
  p = made(s, 1);
  REQUIRE(least_version(p, s) == 8);
  refused(p, s, 7, "program", 8, (Span){36, 40});
  release(p);
}
/* A record that is as long as the sources allow: a name of a function and those
   of eight types take a file each. */
static void longest(void) {
  enum { LONG = 30000, TYPES_ = 9 };
  static char name[LONG + 1], file[TYPES_][BYTES + 1], root[BYTES + 1];
  static char module[TYPES_][3];
  Source s[1 + TYPES_ + STANDARD_MODULES] = {{.text = TEXT(root)}};
  memset(name, 'n', LONG);
  size_t n = 0;
  for (unsigned k = 0; k < TYPES_; k++) {
    snprintf(module[k], sizeof module[k], "m%u", k);
    s[k + 1] = (Source){.name = module[k], .text = TEXT(file[k])};
    n += (size_t)snprintf(root + n, sizeof root - n, "import %s ", module[k]);
  }
  /* A type that is this long cannot be written twice in a file. */
  static char half[BYTES / 4];
  memset(half, 'n', sizeof half - 1);
  for (unsigned k = 0; k < TYPES_; k++)
    snprintf(file[k], sizeof file[k], "pub enum %s%u:u8{A=0} pub fn f()->%s%u{%s%u::A}",
             half, k, half, k, half, k);
  snprintf(root + n, sizeof root - n,
           "generic fn %.*s(a,b,c,d,e,f,g,h){a} fn main(){let z=%.*s(m0::f(),m1::f(),"
           "m2::f(),m3::f(),m4::f(),m5::f(),m6::f(),m7::f()) 0}",
           LONG, name, LONG, name);
  Program *p = made(s, 1 + TYPES_);
  REQUIRE(!inspect(p, s, 5));
  REQUIRE(!fflush(stdout));
  FILE *in = fopen(path, "rb");
  REQUIRE(in && !fseek(in, (long)seen, SEEK_SET));
  const size_t size = fread(got, 1, sizeof got - 1, in);
  fclose(in);
  got[size] = 0;
  seen += size;
  n = (size_t)snprintf(want, sizeof want, "{\"module\":9,\"name\":\"%.*s\","
                       "\"parameters\":[", LONG, name);
  const char *start = strstr(got, "{\"module\":9,\"name\":\"n");
  REQUIRE(start);
  const char *at = strstr(root, "(a,b") + 1;
  for (unsigned k = 0; k < 8; k++) {
    const unsigned a = (unsigned)(at - root) + 2 * k;
    n += (size_t)snprintf(
        want + n, sizeof want - n,
        "%s{\"access\":\"copy\",\"inferred\":true,\"name\":\"%c\",\"span\":{"
        "\"end\":%u,\"start\":%u},\"type\":\"m%u::%s%u\"}",
        k ? "," : "", (char)('a' + k), a + 1, a, k, half, k);
  }
  n += (size_t)snprintf(
      want + n, sizeof want - n,
      "],\"public\":false,\"returns\":{\"inferred\":true,\"owned\":false,"
      "\"type\":\"m0::%s0\"},\"span\":{\"end\":%u,\"start\":%u},\"specialized\":"
      "true,\"symbol\":\"root::%.*s\"}",
      half, (unsigned)(at - root) - 1, (unsigned)(at - root) - 1 - LONG, LONG,
      name);
  REQUIRE(n > 200000 && !strncmp(start, want, n));
  release(p);
}
int main(void) {
  REQUIRE(freopen(path, "wb", stdout));
  diagnostics();
  one_file();
  several();
  effects();
  longest();
  REQUIRE(!fclose(stdout));
  remove(path);
  return 0;
}
