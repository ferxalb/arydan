/* The executable that is written without a linker. Programs with each kind of
   runtime are made, every field of their headers is read here again, and the
   code is compared with the object, link by link. Then every bit of the file is
   changed, bytes are taken and added, and whole parts are exchanged, and none
   of it may pass, since the check knows one file for one object. That the files
   run is shown by tests/differential/direct.cmake. */
#include "../ir_tables.h"
#include "backend/check/check.h"
#include "once.h"
#include <stdio.h>
#include <stdlib.h>
static const char *now = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, %s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum { PAGE = 4096, HEADERS = 176 };
static unsigned long refused;
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  while (bytes--)
    v = v << 8 | at[bytes];
  return v;
}
static void set(unsigned char *at, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    at[k] = (unsigned char)(v >> 8 * k);
}
static void make(const char *source, Mode mode, Object *o, Object *image) {
  Error e;
  now = source;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  REQUIRE(p);
  REQUIRE(emit_program(p, find_target("x86_64-linux"), mode, o, image, &e));
  /* The object is the one that is made without the image. */
  Object alone;
  REQUIRE(emit_native_mode(p, find_target("x86_64-linux"), mode, &alone, &e));
  REQUIRE(alone.size == o->size && !memcmp(alone.bytes, o->bytes, o->size));
  free_object(&alone);
  release(p);
}
static bool passes(const Object *o, const unsigned char *bytes, size_t size) {
  const bool ok = witness_direct(o->bytes, o->size, bytes, size);
  refused += !ok;
  return ok;
}
/* What the file has to be, said by the numbers of the format. */
static void described(const Object *o, const Object *image) {
  const unsigned char *b = image->bytes;
  static const struct {
    unsigned at, bytes;
    uint64_t is;
  } known[] = {{0, 4, 0x464c457f}, {4, 4, 0x00010102},   {8, 8, 0},
               {16, 2, 2},         {18, 2, 62},          {20, 4, 1},
               {32, 8, 64},        {40, 8, 0},           {48, 4, 0},
               {52, 2, 64},        {54, 2, 56},          {56, 2, 2},
               {58, 6, 0},         {64, 4, 1},           {68, 4, 5},
               {72, 8, 4096},      {80, 8, 0x401000},    {88, 8, 0x401000},
               {112, 8, 4096},     {120, 4, 0x6474e551}, {124, 4, 6},
               {128, 8, 0},        {136, 8, 0},          {144, 8, 0},
               {152, 8, 0},        {160, 8, 0},          {168, 8, 16}};
  for (unsigned k = 0; k < sizeof known / sizeof *known; k++)
    REQUIRE(get(b + known[k].at, known[k].bytes) == known[k].is);
  /* The first section of the object is its text, the second its links and the
     third its symbols. */
  const unsigned char *s = o->bytes + get(o->bytes + 40, 8);
  const uint64_t text = get(s + 64 + 24, 8), size = get(s + 64 + 32, 8),
                 links = get(s + 128 + 24, 8),
                 count = get(s + 128 + 32, 8) / 24,
                 symbols = get(s + 192 + 24, 8), last = get(s + 192 + 32, 8);
  const uint64_t pages = (size + PAGE - 1) / PAGE * PAGE;
  REQUIRE(image->size == PAGE + pages && get(b + 96, 8) == pages &&
          get(b + 104, 8) == pages);
  REQUIRE(get(b + 24, 8) == 0x401000 + get(o->bytes + symbols + last - 16, 8));
  unsigned char *linked = malloc((size_t)pages);
  REQUIRE(linked);
  memset(linked, 0xcc, (size_t)pages);
  memcpy(linked, o->bytes + text, (size_t)size);
  for (uint64_t k = 0; k < count; k++) {
    const unsigned char *link = o->bytes + links + 24 * k;
    const uint64_t at = get(link, 8), symbol = get(link + 12, 4);
    set(linked + at,
        get(o->bytes + symbols + 24 * symbol + 8, 8) - at + get(link + 16, 8),
        4);
  }
  REQUIRE(!memcmp(linked, b + PAGE, (size_t)pages));
  free(linked);
}
/* Another entry, address, size or permission, all of which a system would load
   or refuse in its own way. */
static void hostile(const Object *o, const Object *image) {
  const size_t size = image->size;
  unsigned char *b = calloc(1, size + 2 * PAGE);
  REQUIRE(b);
  static const struct {
    unsigned at, bytes;
    uint64_t is;
  } wrong[] = {
      {16, 2, 3},                 /* it may lie anywhere */
      {18, 2, 3},                 /* for another processor */
      {24, 8, 0x401000},          /* it starts at its first function */
      {24, 8, 0},                 /* or nowhere */
      {32, 8, 4096},              /* the segments are what the code says */
      {32, 8, UINT64_MAX - 55},   /* or not in the file */
      {40, 8, 4096},              /* there are sections */
      {56, 2, 1},                 /* nothing is said of the stack */
      {56, 2, 3},                 /* one segment more */
      {56, 2, 0},                 /* and none */
      {60, 2, 1},                 /* a section */
      {64, 4, 2},                 /* dynamic linking */
      {64, 4, 3},                 /* a loader */
      {68, 4, 7},                 /* code that can be written */
      {68, 4, 4},                 /* or not run */
      {72, 8, 0},                 /* the headers are the code */
      {72, 8, UINT64_MAX - 4095}, /* it is not in the file */
      {80, 8, 0},                 /* on the lowest pages */
      {80, 8, 0x402000},          /* somewhere else */
      {80, 8, 0x401008},          /* within a page */
      {80, 8, UINT64_C(0xffffffff80000000)},
      {88, 8, 0},
      {96, 8, 0},          /* no code */
      {96, 8, UINT64_MAX}, /* more than there is */
      {104, 8, 0},
      {104, 8, UINT64_C(1) << 40}, /* and what the system fills */
      {112, 8, 1},
      {120, 4, 1},   /* the stack is a segment */
      {120, 4, 7},   /* or of threads */
      {124, 4, 7},   /* it runs */
      {160, 8, 4096} /* and has a size */
  };
  for (unsigned k = 0; k < sizeof wrong / sizeof *wrong; k++) {
    memcpy(b, image->bytes, size);
    set(b + wrong[k].at, wrong[k].is, wrong[k].bytes);
    REQUIRE(!passes(o, b, size));
  }
  /* The segments exchanged, and the first one twice. */
  memcpy(b, image->bytes, size);
  memcpy(b + 64, image->bytes + 120, 56);
  memcpy(b + 120, image->bytes + 64, 56);
  REQUIRE(!passes(o, b, size));
  memcpy(b, image->bytes, size);
  memcpy(b + 120, b + 64, 56);
  REQUIRE(!passes(o, b, size));
  /* A third that is mapped where nothing else is, with code of its own. */
  memcpy(b, image->bytes, size);
  set(b + 56, 3, 2);
  memcpy(b + HEADERS, b + 64, 56);
  set(b + HEADERS + 8, size, 8);
  set(b + HEADERS + 16, 0x800000, 8);
  set(b + HEADERS + 24, 0x800000, 8);
  set(b + HEADERS + 32, PAGE, 8);
  set(b + HEADERS + 40, PAGE, 8);
  REQUIRE(!passes(o, b, size + PAGE));
  /* The last page in part, though the headers agree. */
  memcpy(b, image->bytes, size);
  set(b + 96, size - PAGE - 1, 8);
  set(b + 104, size - PAGE - 1, 8);
  REQUIRE(!passes(o, b, size - 1));
  /* A page less for the code than the file has. */
  if (size > 2 * PAGE) {
    memcpy(b, image->bytes, size);
    set(b + 96, size - 2 * PAGE, 8);
    set(b + 104, size - 2 * PAGE, 8);
    REQUIRE(!passes(o, b, size));
  }
  /* One page more, which is mapped or not, of int3 or of nothing. */
  for (unsigned k = 0; k < 4; k++) {
    memcpy(b, image->bytes, size);
    memset(b + size, k & 1 ? 0xcc : 0, PAGE);
    if (k & 2) {
      set(b + 96, size, 8);
      set(b + 104, size, 8);
    }
    REQUIRE(!passes(o, b, size + PAGE));
  }
  free(b);
}
static void changed(const Object *o, const Object *image, unsigned step) {
  unsigned char *b = image->bytes;
  for (size_t at = 0; at < image->size; at += at < HEADERS ? 1 : step)
    for (unsigned bit = 0; bit < 8; bit++) {
      b[at] ^= (unsigned char)(1u << bit);
      REQUIRE(!passes(o, b, image->size));
      b[at] ^= (unsigned char)(1u << bit);
    }
  for (size_t n = 0; n < image->size; n += n < PAGE + 64 ? 1 : step)
    REQUIRE(!passes(o, b, n));
  REQUIRE(passes(o, b, image->size));
}
int main(void) {
  static const struct {
    const char *source;
    Mode mode;
  } programs[] = {
      {"fn main()->u64{7}", MODE_RESULT},
      {"fn f(a:u64)->u64{a+1} fn main()->u64{f(f(2))}", MODE_RESULT},
      {"fn main()->u64{let a=own(3) region{let b=alloc(2) return "
       "len(a)+len(b)}}",
       MODE_RESULT},
      {"import std::io fn main(){io::write(b\"a\").count}", MODE_RESULT},
      {"import std::io fn main(){io::write(b\"a\").count}", MODE_APPLICATION},
      {"import std::net fn main(){if net::now()>0{return 0} 1}",
       MODE_APPLICATION}};
  enum { COUNT = sizeof programs / sizeof *programs };
  Object o[COUNT], image[COUNT];
  for (unsigned k = 0; k < COUNT; k++) {
    make(programs[k].source, programs[k].mode, &o[k], &image[k]);
    described(&o[k], &image[k]);
    REQUIRE(passes(&o[k], image[k].bytes, image[k].size));
    /* It is also what the check of a linker's file takes. */
    REQUIRE(matches_object(&o[k], image[k].bytes, image[k].size));
    hostile(&o[k], &image[k]);
    changed(&o[k], &image[k], k ? 61 : 1);
  }
  for (unsigned k = 0; k < COUNT; k++)
    for (unsigned j = 0; j < COUNT; j++)
      REQUIRE(passes(&o[k], image[j].bytes, image[j].size) == (k == j));
  /* An object that is none has no program. */
  o[0].bytes[16] = 2;
  REQUIRE(!passes(&o[0], image[0].bytes, image[0].size));
  for (unsigned k = 0; k < COUNT; k++) {
    free_object(&o[k]);
    free_object(&image[k]);
  }
  /* A refusal leaves neither. */
  now = "a target that is not taken";
  static const char source[] = "fn main()->u64{7}";
  Error e;
  Program *p = compile((const unsigned char *)source, sizeof source - 1, &e);
  REQUIRE(p && !emit_program(p, find_target("aarch64-linux"), MODE_RESULT,
                             &o[0], &image[0], &e));
  REQUIRE(e.code == 503 && !o[0].bytes && !image[0].bytes && !image[0].size);
  release(p);
  printf("files refused: %lu\n", refused);
  return 0;
}
