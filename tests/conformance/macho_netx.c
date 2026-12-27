/* The file that the linker of macOS makes of a program with std::netx:

     macho_netx_test SOURCE IMAGE TARGET

   IMAGE is what the driver made of SOURCE. The object is made here again. Then
   the code of the program, its calls, the jumps and the pointers behind them,
   and what says how the file is mapped are changed, and none of it may pass.
   The runtime that is linked in is not compared by the witness: that it is the
   one of this build is what the driver sees to. */
#include "backend/native/native.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static unsigned long refused;
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  while (bytes--)
    v = v << 8 | at[bytes];
  return v;
}
static unsigned char *load(const char *name, size_t *size) {
  FILE *f = fopen(name, "rb");
  REQUIRE(f && !fseek(f, 0, SEEK_END));
  const long n = ftell(f);
  REQUIRE(n > 0 && !fseek(f, 0, SEEK_SET));
  unsigned char *b = malloc((size_t)n);
  REQUIRE(b && fread(b, 1, (size_t)n, f) == (size_t)n && !fclose(f));
  *size = (size_t)n;
  return b;
}
static Object object;
static unsigned char *image;
static size_t size;
static bool passes(void) { return matches_object(&object, image, size); }
/* Every one of these bits says something. */
static void changed(size_t at, unsigned bytes, uint64_t bits) {
  for (unsigned k = 0; k < 8 * bytes; k++) {
    if (!(bits >> k & 1))
      continue;
    image[at + k / 8] ^= (unsigned char)(1u << k % 8);
    if (passes()) {
      fprintf(stderr, "accepted: byte %zu bit %u\n", at + k / 8, k % 8);
      exit(1);
    }
    image[at + k / 8] ^= (unsigned char)(1u << k % 8);
    refused++;
  }
}
/* A load command, and a section of a segment by its name. */
static size_t command(uint32_t kind, const char *name) {
  size_t at = 32;
  for (uint64_t k = get(image + 16, 4); k; k--, at += get(image + at + 4, 4))
    if (get(image + at, 4) == kind &&
        (!name || !strncmp((char *)image + at + 8, name, 16)))
      return at;
  fprintf(stderr, "no load command %x\n", (unsigned)kind);
  exit(1);
}
static size_t section(const char *segment, const char *name) {
  const size_t s = command(0x19, segment);
  for (uint64_t k = 0; k < get(image + s + 64, 4); k++)
    if (!strncmp((char *)image + s + 72 + 80 * k, name, 16))
      return s + 72 + 80 * k;
  fprintf(stderr, "no section %s\n", name);
  exit(1);
}
int main(int argc, char **argv) {
  REQUIRE(argc == 4);
  const bool arm64 = !strcmp(argv[3], "aarch64-macos");
  Error e = {0};
  size_t length;
  unsigned char *source = load(argv[1], &length);
  Program *p = compile(source, length, &e);
  REQUIRE(p && emit_native_mode(p, find_target(argv[3]), MODE_APPLICATION,
                                &object, &e));
  image = load(argv[2], &size);
  REQUIRE(passes());
  const size_t text = section("__TEXT", "__text"),
               stubs = section("__TEXT", "__stubs"),
               got = section("__DATA_CONST", "__got"),
               code = get(image + text + 48, 4),
               jumps = get(image + stubs + 48, 4),
               pointers = get(image + got + 48, 4);
  /* The object has its code behind its load commands, in the first section. */
  const size_t own = get(object.bytes + 32 + 72 + 40, 8);
  REQUIRE(own > 4096 && own < get(image + text + 40, 8));
  for (size_t at = 0; at + 4 <= own;
       at += at < 512 || own - at < 1024 ? 4 : 244)
    changed(code + at, 4, at % 3 ? 0x80000001 : UINT32_MAX);
  /* The jumps and pointers that the code of the program uses are those of the
     calls in it. What the runtime uses besides them is its own. */
  const uint64_t links = get(object.bytes + 32 + 72 + 56, 4),
                 nlinks = get(object.bytes + 32 + 72 + 60, 4);
  const unsigned stub = arm64 ? 12 : 6;
  unsigned followed = 0;
  unsigned char seen[512] = {0};
  for (uint64_t k = 0; k < nlinks; k++) {
    const size_t at = code + get(object.bytes + links + 8 * k, 4);
    int64_t to = (int32_t)get(image + at, 4);
    if (arm64)
      to = (int32_t)((uint32_t)to << 6) >> 4;
    to += (int64_t)at + (arm64 ? 0 : 4);
    changed(at, 4, UINT32_MAX);
    if (to < (int64_t)jumps ||
        to >= (int64_t)(jumps + get(image + stubs + 40, 8)))
      continue;
    const size_t which = ((size_t)to - jumps) / stub;
    REQUIRE(which < sizeof seen);
    if (seen[which])
      continue;
    changed((size_t)to, arm64 ? 8 : stub, UINT64_MAX);
    if (arm64)
      changed((size_t)to + 8, 4, UINT32_MAX);
    seen[which] = 1;
    followed++;
    const uint64_t home = get(image + command(0x19, "__TEXT") + 24, 8);
    uint64_t slot;
    if (arm64) {
      const uint64_t page = get(image + to, 4);
      REQUIRE(!(page >> 23 & 1)); /* the pointers are behind the code */
      slot = ((home + (uint64_t)to) & ~UINT64_C(4095)) +
             ((page >> 5 & 0x7ffff) << 2 | (page >> 29 & 3)) * 4096 +
             (get(image + to + 4, 4) >> 10 & 0xfff) * 8;
    } else
      slot = home + (uint64_t)to + 6 + get(image + to + 2, 4);
    /* All but how far it is to the next one of the chain. */
    changed(pointers + (size_t)(slot - get(image + got + 32, 8)), 8,
            ~(UINT64_C(0xfff) << 51));
  }
  REQUIRE(followed > 10);
  /* Where these are, for the kernel and for tools, and what may be done there.
     A segment can be longer than what is asked of it. */
  static const char *const segment[] = {"__TEXT", "__DATA_CONST", "__LINKEDIT"};
  for (unsigned k = 0; k < 3; k++) {
    const size_t s = command(0x19, segment[k]);
    changed(s + 24, 8, UINT64_MAX);
    changed(s + 40, 8, k < 2 ? UINT64_MAX : 0);
    changed(s + 56, 8, UINT64_C(0x700000007));
  }
  changed(text + 32, 8, UINT64_MAX);
  changed(got + 32, 8, UINT64_MAX);
  changed(text + 48, 4, UINT32_MAX);
  changed(got + 48, 4, UINT32_MAX);
  changed(command(0x80000028u, NULL) + 8, 8, UINT64_MAX);
  changed(command(0xe, NULL) + 12, 8, UINT64_MAX);
  changed(4, 4, UINT32_MAX);
  /* A command that the loader would follow in place of the identity: one more
     library, a place to look for them, variables, a second entry. */
  static const uint32_t more[] = {0xc,  0x80000018, 0x8000001c, 0x8000001f,
                                  0x27, 0x80000028, 0x80000022, 0x5};
  const size_t identity = command(0x1b, NULL);
  for (unsigned k = 0; k < sizeof more / sizeof *more; k++) {
    for (unsigned b = 0; b < 4; b++)
      image[identity + b] = (unsigned char)(more[k] >> 8 * b);
    REQUIRE(!passes());
    refused++;
  }
  image[identity] = 0x1b;
  image[identity + 1] = image[identity + 2] = image[identity + 3] = 0;
  if (arm64)
    changed(command(0x1d, NULL), 4, UINT32_MAX);
  for (size_t n = size; n; n = n * 15 / 16) {
    const size_t whole = size;
    size = n - 1;
    REQUIRE(!passes());
    size = whole;
  }
  REQUIRE(passes());
  printf("files refused: %lu, calls of the system followed: %u\n", refused,
         followed);
  free(image);
  free(source);
  free_object(&object);
  release(p);
  return 0;
}
