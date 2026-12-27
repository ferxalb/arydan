/* WebAssembly modules without an engine: what the profile refuses and where,
   that the checker takes what the emitter makes and nothing that is cut, asks
   for something, grows or calls itself, and which changes of single bytes it
   lets pass. Those are valid modules of the profile, though of another program,
   and an engine has to agree that they are valid.

   wasm [FILE]   with FILE, write the changed modules that were accepted and
                 programs whose results are written out here, in the form of
                 tests/differential/wasm.c */
#include "backend/wasm/wasm.h"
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
static FILE *out;
static unsigned written;
static void put(const Object *o, const char *want) {
  if (!out)
    return;
  const size_t n[2] = {o->size, strlen(want)};
  for (unsigned k = 0; k < 2; k++)
    for (unsigned b = 0; b < 4; b++)
      REQUIRE(fputc((int)(n[k] >> (8 * b) & 255), out) != EOF);
  REQUIRE(fwrite(o->bytes, 1, o->size, out) == o->size);
  REQUIRE(fwrite(want, 1, n[1], out) == n[1]);
  written++;
}
static Object made(const char *text) {
  const Source root = {NULL, (const unsigned char *)text, strlen(text)};
  Error e;
  Object o;
  Program *p = compile_modules(&root, 1, &e);
  REQUIRE(p);
  if (!emit_wasm(p, &root, &o, &e)) {
    fprintf(stderr, "E%03u %u %u %s\n%s\n", e.code, e.at.start, e.at.end,
            e.message, text);
    exit(1);
  }
  release(p);
  return o;
}
static void refused(const char *text, unsigned code, const char *at) {
  const Source root = {NULL, (const unsigned char *)text, strlen(text)};
  Error e;
  Object o;
  Program *p = compile_modules(&root, 1, &e);
  REQUIRE(p);
  REQUIRE(!emit_wasm(p, &root, &o, &e) && !o.bytes && e.code == code);
  const char *want = strstr(text, at);
  if (!want || (!e.source && e.at.start != (unsigned)(want - text))) {
    fprintf(stderr, "E%03u at %u: %s\n", e.code, e.at.start, text);
    exit(1);
  }
  release(p);
}
static void refusals(void) {
  refused("fn main(){let b=own(u8,4) len(b)}", 509, "own");
  refused("struct S{a:own u8[]}fn main(){let s=S{a:own(u8,1)} len(s.a)}", 509,
          "own(u8");
  refused("import std::io fn main(){let a=b\"x\" let r=io::write(a) 0}", 509,
          "import");
  refused("import std::net fn main(){net::now()}", 509, "import");
  refused("pub struct S{a:u8}pub fn f(s:S)->u8{s.a}fn main(){0}", 506, "f(");
  refused("pub fn f(s:bool[])->u64{len(s)}fn main(){0}", 506, "f(");
  refused("pub fn f(s:own u8[])->u64{len(s)}fn main(){0}", 506, "f(");
  /* What nothing reaches is not in the module. */
  Object o = made("fn unused(){let b=own(u8,4) len(b)}fn main(){7}");
  put(&o, "7\n");
  free_object(&o);
  /* A source that is not the one of the program has no names to give. */
  const char *text = "pub fn f()->u64{1}fn main(){0}";
  const Source other = {NULL, (const unsigned char *)"pub fn", 6};
  Error e;
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  REQUIRE(p && !emit_wasm(p, &other, &o, &e) && e.code == 506);
  release(p);
}
/* Numbers on both sides of where their encoding takes another byte, and what
   the language says of a few operations. */
static void results(void) {
  static const uint64_t values[] = {0, 1, 63, 64, 65, 127, 128, 8191, 8192,
                                    INT32_MAX, UINT64_C(1) << 31, UINT32_MAX,
                                    UINT64_C(1) << 32, INT64_MAX,
                                    UINT64_C(1) << 63, UINT64_MAX - 64,
                                    UINT64_MAX - 63, UINT64_MAX};
  char text[256], want[32];
  for (unsigned k = 0; k < sizeof values / sizeof *values; k++) {
    snprintf(text, sizeof text, "fn main(){%" PRIu64 "}", values[k]);
    snprintf(want, sizeof want, "%" PRIu64 "\n", values[k]);
    Object o = made(text);
    put(&o, want);
    free_object(&o);
  }
  /* A trap is at the word behind the @, which is not in the program. */
  static const struct {
    const char *text;
    uint64_t value;
    unsigned code, wide;
  } programs[] = {
      {"fn main(){let a=array(u8,0) len(a)}", 0, 0, 0},
      {"fn main(){let a=array(u8,0) cast(u64,a@[0])}", 0, 403, 1},
      {"fn main(){let a=[1,2,3] let i=3 a@[i]}", 0, 403, 1},
      {"fn f(x:u8[]){len(x)}fn main(){let a=[1u8,2u8] let l=2 f(a[l..l])}", 0,
       0, 0},
      {"fn f(x:u8[]){len(x)}fn main(){let a=[1u8,2u8] let l=3 f(a[l@..l])}", 0,
       404, 2},
      {"fn f(x:u8[]){len(x)}fn main(){let a=[1u8,2u8] let l=1 f(a[l@..0])}", 0,
       404, 2},
      {"fn main(){let x=0xffffffffffffffff x@*x}", 0, 401, 1},
      {"fn main(){let x=0x100000000 x@*x}", 0, 401, 1},
      {"fn main(){let x=0xffffffff x*x}", UINT64_C(0xfffffffe00000001), 0, 0},
      {"fn main(){let x=-9223372036854775808i64 let y=-1i64 let z=x@*y 0}", 0,
       401, 1},
      {"fn main(){let x=-9223372036854775808i64 let y=1i64 let z=x*y "
       "if z==x{return 5}6}",
       5, 0, 0},
      {"fn main(){let x=-9223372036854775808i64 let y=0i64 let z=x*y "
       "if z==y{return 5}6}",
       5, 0, 0},
      {"fn main(){let x=-9223372036854775808i64 let y=-1i64 let z=x@%y 0}", 0,
       401, 1},
      {"fn main(){let x=-128i8 let y=-1i8 let z=x@/y 0}", 0, 401, 1},
      {"fn main(){let x=-7i32/2i32 let y=-7i32%2i32 "
       "if x==-3i32&&y==-1i32{return 1}2}",
       1, 0, 0},
      {"fn main(){let n=0 5@%n}", 0, 402, 1},
      {"fn main(){let n=64 1@<<n}", 0, 408, 2},
      {"fn main(){let n=63 (1<<n)>>n}", 1, 0, 0},
      {"fn main(){let n=63 (3@<<n)>>n}", 0, 401, 2},
      {"fn main(){let x=-1i64 @cast(u64,x)}", 0, 407, 4},
      {"fn main(){let x=127i8+0i8 let y=x@+1i8 0}", 0, 401, 1},
      /* s counts triples i > j > k until k is 5, first at i 7 and j 6: 35 with
         a smaller i, 15 with a smaller j and 5 there */
      {"fn main(){let mut s=0 let mut i=0 while i<30{let mut j=0 while j<i{"
       "let mut k=0 while k<j{if k==5{return s*100+i*10+j}s=s+1 k=k+1}j=j+1}"
       "i=i+1}s}",
       (35 + 15 + 5) * 100 + 7 * 10 + 6, 0, 0},
      /* the budget of regions, which every exit gives back */
      {"fn main(){let mut t=0 while t<20{region{let a=alloc(100000) t=t+1}}"
       "t}",
       20, 0, 0},
      {"fn main(){let mut n=0 region{let a=alloc(1048576) "
       "let b=@alloc(u8,1) n=len(b)}n}",
       0, 405, 5},
      {"fn main(){let mut n=0 region{while n<4097{let a=@alloc(u8,0) n=n+1}}n}",
       0, 405, 5},
      {"enum E:u8{A=1,B=200}fn main(){let n=200u8 let e=cast(E,n) "
       "if e==E::B{return 3}4}",
       3, 0, 0},
      {"enum E:u8{A=1,B=200}fn main(){let n=2u8 let e=@cast(E,n) 4}", 0, 409,
       4}};
  for (unsigned k = 0; k < sizeof programs / sizeof *programs; k++) {
    const char *mark = strchr(programs[k].text, '@');
    const size_t at = mark ? (size_t)(mark - programs[k].text) : 0;
    snprintf(text, sizeof text, "%.*s%s", (int)at, programs[k].text,
             programs[k].text + at + (mark != NULL));
    if (programs[k].code)
      snprintf(want, sizeof want, "E%u %zu %zu\n", programs[k].code, at,
               at + programs[k].wide);
    else
      snprintf(want, sizeof want, "%" PRIu64 "\n", programs[k].value);
    /* The interpreter has to agree before an engine is asked. */
    char got[32];
    Error e;
    uint64_t value;
    Program *p = compile((const unsigned char *)text, strlen(text), &e);
    REQUIRE(p);
    if (evaluate(p, &value, &e))
      snprintf(got, sizeof got, "%" PRIu64 "\n", value);
    else
      snprintf(got, sizeof got, "E%u %u %u\n", e.code, e.at.start, e.at.end);
    release(p);
    if (strcmp(got, want)) {
      fprintf(stderr, "%s\ninterpreter %sexpected %s", text, got, want);
      exit(1);
    }
    Object o = made(text);
    put(&o, want);
    free_object(&o);
  }
}
/* Programs within the limits of the language whose module is not within those
   of the profile, which is an answer and no trap of the emitter, and a large one
   that is. `calls` of a function with 256 scalars are in each of `count`. */
static bool wide(unsigned count, unsigned calls, Object *o, Error *e) {
  static char text[BYTES];
  size_t n = 0;
  n += (size_t)snprintf(text, sizeof text, "struct S{");
  for (unsigned k = 0; k < 32; k++)
    n += (size_t)snprintf(text + n, sizeof text - n, "%sa%u:u8", k ? "," : "",
                          k);
  n += (size_t)snprintf(text + n, sizeof text - n,
                        "}fn w(a:S,b:S,c:S,d:S,e:S,f:S,g:S,h:S)->u64"
                        "{cast(u64,a.a0)+cast(u64,h.a31)}");
  for (unsigned f = 0; f < count; f++) {
    n += (size_t)snprintf(text + n, sizeof text - n,
                          "fn f%u(s:S)->u64{let mut n=0 ", f);
    for (unsigned k = 0; k < calls; k++)
      n += (size_t)snprintf(text + n, sizeof text - n,
                            "n=n+w(s,s,s,s,s,s,s,s) ");
    n += (size_t)snprintf(text + n, sizeof text - n, "n}");
  }
  n += (size_t)snprintf(text + n, sizeof text - n, "fn main(){let s=S{");
  for (unsigned k = 0; k < 32; k++)
    n += (size_t)snprintf(text + n, sizeof text - n, "%sa%u:%uu8",
                          k ? "," : "", k, k + 1);
  n += (size_t)snprintf(text + n, sizeof text - n, "} 0");
  for (unsigned f = 0; f < count; f++)
    n += (size_t)snprintf(text + n, sizeof text - n, "+f%u(s)", f);
  n += (size_t)snprintf(text + n, sizeof text - n, "}");
  REQUIRE(n < sizeof text);
  const Source root = {NULL, (const unsigned char *)text, n};
  Program *p = compile_modules(&root, 1, e);
  if (!p) {
    fprintf(stderr, "E%03u %u %s\n", e->code, e->at.start, e->message);
    exit(1);
  }
  const bool made_it = emit_wasm(p, &root, o, e);
  release(p);
  return made_it;
}
static void large(void) {
  Object o;
  Error e;
  char want[32];
  REQUIRE(wide(8, 80, &o, &e));
  snprintf(want, sizeof want, "%u\n", 8 * 80 * 33);
  put(&o, want);
  printf("largest module: %zu bytes\n", o.size);
  free_object(&o);
  REQUIRE(!wide(24, 80, &o, &e) && !o.bytes && e.code == 509);
}
static const char sample[] =
    "struct P{a:u8,b:i64}enum E:u8{A=1,B=9}"
    "fn p(x:u8){P{a:x,b:-5i64}}"
    "pub fn sum(x:u8[],k:i16)->i16{let mut n=0u8 let mut i=0 "
    "while i<len(x){if x[i]>9{n=n+x[i]}else{n=n+1}i=i+1}"
    "let q=p(n) if q.b<0i64{return k/2i16}k}"
    "pub fn fill(x:mut u32[],on:bool){let a=b\"abcd\" let e=cast(E,9u8) "
    "if on&&len(x)>0{x[0]=cast(u32,a[1])}if e==E::A{x[1]=2}}"
    "fn main(){region{let mut a=alloc(u8,9) a[1]=3 let r=sum(a[..],7i16)}"
    "let c=[1u8,20u8] cast(u64,sum(c[..],8i16))}";
static const uint32_t sum_type[] = {2, 2 | WASM_SIGNED, 1 | WASM_SLICE,
                                    2 | WASM_SIGNED},
                      fill_type[] = {2, 0, 4 | WASM_SLICE | WASM_EXCLUSIVE,
                                     1 | WASM_BOOL},
                      main_type[] = {0, 8};
static const WasmExport offers[] = {
    {(const unsigned char *)"sum", 3, sum_type},
    {(const unsigned char *)"fill", 4, fill_type},
    {(const unsigned char *)"main", 4, main_type}};
static uint32_t base;
static bool accepted(const unsigned char *bytes, size_t n) {
  return check_wasm(bytes, n, offers, 3, base, WASM_EXCHANGE);
}
static unsigned long number(const unsigned char *at, unsigned n) {
  unsigned long v = 0;
  for (unsigned k = 0; k < n; k++)
    v |= (unsigned long)(at[k] & 127) << (7 * k);
  return v;
}
/* Where the contents of a section begin. The emitter gives lengths 5 bytes. */
static size_t section(const Object *o, unsigned id) {
  size_t at = 8;
  while (o->bytes[at] != id)
    at += 6 + number(o->bytes + at + 1, 5);
  return at + 6;
}
/* The module with one byte in the place of another, which has to be refused. */
static void change(const Object *o, size_t at, unsigned char from,
                   unsigned char to) {
  REQUIRE(o->bytes[at] == from);
  o->bytes[at] = to;
  REQUIRE(!accepted(o->bytes, o->size));
  o->bytes[at] = from;
}
static void changes(void) {
  Object o = made(sample);
  /* The address of the exchange memory is the third global. */
  const unsigned char *g = o.bytes + section(&o, 6) + 1;
  REQUIRE(g[0] == 0x7f && !g[1] && g[2] == 0x41 && g[3] == 1 && g[4] == 0x0b);
  REQUIRE(g[5] == 0x7f && g[8] == WASM_RECORD);
  base = (uint32_t)number(g + 13, 2);
  REQUIRE(accepted(o.bytes, o.size));
  /* Another signature, name, number of exports or exchange memory. */
  WasmExport other[3];
  memcpy(other, offers, sizeof other);
  other[2].signature = sum_type;
  REQUIRE(!check_wasm(o.bytes, o.size, other, 3, base, WASM_EXCHANGE));
  other[2] = (WasmExport){(const unsigned char *)"mean", 4, main_type};
  REQUIRE(!check_wasm(o.bytes, o.size, other, 3, base, WASM_EXCHANGE));
  REQUIRE(!check_wasm(o.bytes, o.size, offers, 2, base, WASM_EXCHANGE));
  REQUIRE(!check_wasm(o.bytes, o.size, offers, 3, base + 16, WASM_EXCHANGE));
  REQUIRE(!check_wasm(o.bytes, o.size, offers, 3, base, WASM_EXCHANGE + 1));
  for (size_t n = 0; n < o.size; n++)
    REQUIRE(!accepted(o.bytes, n));
  change(&o, 4, 1, 2);                       /* a version */
  change(&o, 8, 1, 2);                       /* imports */
  change(&o, section(&o, 5) + 1, 1, 0);      /* memory without a limit */
  change(&o, section(&o, 5), 1, 2);          /* two memories */
  change(&o, section(&o, 6) + 2, 0, 1);      /* a global that varies */
  /* Changes that an engine would take: data over the record of a trap or in the
     exchange memory, and less memory than the exchange needs. The numbers keep
     their two bytes. */
  REQUIRE(base < 8192);
  const struct {
    unsigned id, at, twice;
    unsigned char low, high;
  } moved[] = {{11, 3, 0, 0x80 | WASM_RECORD, 0},
               /* the last byte before the exchange memory, for all of it */
               {11, 3, 0, (unsigned char)(0x80 | ((base - 1) & 127)),
                (unsigned char)((base - 1) >> 7)},
               {11, 3, 0, 0xff, 0x3f},
               {5, 2, 2, 0x81, 0},
               {5, 2, 0, 0x81, 1}};
  for (unsigned k = 0; k < sizeof moved / sizeof *moved; k++) {
    unsigned char *to = o.bytes + section(&o, moved[k].id) + moved[k].at;
    unsigned char was[4];
    memcpy(was, to, sizeof was);
    REQUIRE((to[0] & 128) && !(to[1] & 128));
    for (unsigned j = 0; j <= moved[k].twice; j += 2) {
      to[j] = moved[k].low;
      to[j + 1] = moved[k].high;
    }
    REQUIRE(!accepted(o.bytes, o.size));
    memcpy(to, was, sizeof was);
  }
  REQUIRE(accepted(o.bytes, o.size));
  /* A section too many, of each kind there is and one there is not. */
  unsigned char *more = malloc(o.size + 8);
  REQUIRE(more);
  for (unsigned char id = 0; id < 14; id++) {
    memcpy(more, o.bytes, 8);
    memcpy(more + 8, (const unsigned char[]){id, 1, 0}, 3);
    memcpy(more + 11, o.bytes + 8, o.size - 8);
    REQUIRE(!accepted(more, o.size + 3));
    memcpy(more, o.bytes, o.size);
    memcpy(more + o.size, (const unsigned char[]){id, 1, 0}, 3);
    REQUIRE(!accepted(more, o.size + 3));
  }
  free(more);
  /* The last function calls main, which is before it. A call of itself or of a
     later one is a way to use up the stack. */
  size_t at = section(&o, 11) - 6;
  while (o.bytes[at] != 0x10)
    at--;
  const unsigned char callee = o.bytes[at + 1];
  for (unsigned f = callee + 3u; f < 128; f++)
    change(&o, at + 1, callee, (unsigned char)f);
  unsigned passed = 0, tried = 0;
  uint32_t seed = 16;
  for (size_t k = 0; k < o.size; k++) {
    const unsigned char was = o.bytes[k];
    /* Each bit, and a few other values that a seed chooses. */
    for (unsigned v = 0; v < 16; v++) {
      seed = seed * 1103515245 + 12345;
      const unsigned bits = v < 8 ? 1u << v : 1 + (seed >> 16) % 255;
      o.bytes[k] = (unsigned char)(was ^ bits);
      tried++;
      if (!accepted(o.bytes, o.size))
        continue;
      if (passed++ % 16 == 0)
        put(&o, "valid\n");
    }
    o.bytes[k] = was;
  }
  printf("changed modules: %u, accepted: %u\n", tried, passed);
  REQUIRE(passed && passed < tried / 2);
  free_object(&o);
}
/* The address of the exchange memory, which is the third global. */
static uint32_t exchange(const Object *o) {
  const unsigned char *at = o->bytes + section(o, 6) + 14;
  return (uint32_t)number(at, at[0] & 128 ? 2 : 1);
}
/* Two exports of one name, which the caller of the check even asks for. */
static void twice(void) {
  Object o = made("pub fn ab()->u64{1}pub fn ac()->u64{2}fn main(){3}");
  static const uint32_t type[] = {0, 8};
  WasmExport want[] = {{(const unsigned char *)"ab", 2, type},
                       {(const unsigned char *)"ac", 2, type},
                       {(const unsigned char *)"main", 4, type}};
  const uint32_t at = exchange(&o);
  REQUIRE(check_wasm(o.bytes, o.size, want, 3, at, WASM_EXCHANGE));
  size_t k = section(&o, 7);
  while (memcmp(o.bytes + k, "ery_ac", 6))
    k++;
  o.bytes[k + 5] = 'b';
  want[1].name = want[0].name;
  REQUIRE(!check_wasm(o.bytes, o.size, want, 3, at, WASM_EXCHANGE));
  free_object(&o);
}
/* An `if` that leaves a value has to have an `else`. The one for a trap leaves
   none. Here it does, and the `local.get` behind it takes that and gives it on
   as `local.tee`, so that nothing else is wrong with the function. */
static void half(void) {
  Object o = made("fn main(){let x=7 x+1}");
  static const uint32_t type[] = {0, 8};
  const WasmExport want = {(const unsigned char *)"main", 4, type};
  const uint32_t at = exchange(&o);
  REQUIRE(check_wasm(o.bytes, o.size, &want, 1, at, WASM_EXCHANGE));
  size_t k = section(&o, 11);
  while (memcmp(o.bytes + k, "\x00\x0b\x20", 3))
    REQUIRE(--k > 8);
  o.bytes[k + 2] = 0x22;
  while (memcmp(o.bytes + k, "\x04\x40", 2))
    REQUIRE(--k > 8);
  o.bytes[k + 1] = 0x7e;
  REQUIRE(!check_wasm(o.bytes, o.size, &want, 1, at, WASM_EXCHANGE));
  free_object(&o);
}
int main(int argc, char **argv) {
  if (argc > 1)
    REQUIRE((out = fopen(argv[1], "wb")));
  refusals();
  results();
  large();
  twice();
  half();
  changes();
  if (out) {
    REQUIRE(!fclose(out));
    printf("modules written: %u\n", written);
  }
  return 0;
}
