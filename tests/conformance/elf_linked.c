/* The files that the linker of Linux makes of an object when something is
   loaded with it:

     elf_linked_test program SOURCE IMAGE
     elf_linked_test library OBJECT IMAGE NAME

   IMAGE is what the driver made. It is taken, and then the code, its calls, the
   jump and the pointer behind them, and what tells the kernel and the loader
   how the file is mapped, filled in and started are changed, and none of it may
   pass. The runtime that is linked in is not compared by the witness: that it
   is the one of this build is what the driver sees to. */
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
enum { TEXT = 64, EHDR = 64, PHDR = 56, SHDR = 64, SYM = 24, RELA = 24 };
static unsigned long refused;
static Object object;
static unsigned char *image;
static size_t size;
static const char *name; /* of a library */
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  while (bytes--)
    v = v << 8 | at[bytes];
  return v;
}
static void put(unsigned char *at, unsigned bytes, uint64_t v) {
  for (unsigned k = 0; k < bytes; k++)
    at[k] = (unsigned char)(v >> 8 * k);
}
static unsigned char *load(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  REQUIRE(f && !fseek(f, 0, SEEK_END));
  const long all = ftell(f);
  REQUIRE(all > 0 && !fseek(f, 0, SEEK_SET));
  unsigned char *b = malloc((size_t)all);
  REQUIRE(b && fread(b, 1, (size_t)all, f) == (size_t)all && !fclose(f));
  *n = (size_t)all;
  return b;
}
static bool passes(void) {
  return name ? matches_library(&object, image, size, name)
              : matches_object(&object, image, size);
}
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
static void replaced(size_t at, unsigned bytes, uint64_t by) {
  const uint64_t was = get(image + at, bytes);
  REQUIRE(was != by);
  put(image + at, bytes, by);
  if (passes()) {
    fprintf(stderr, "accepted: %llx at byte %zu\n", (unsigned long long)by, at);
    exit(1);
  }
  put(image + at, bytes, was);
  refused++;
}
/* The header of a segment, by its type and flags. */
static size_t segment(uint32_t type, uint32_t flags) {
  for (uint64_t k = 0; k < get(image + 56, 2); k++) {
    const size_t at = EHDR + PHDR * k;
    if (get(image + at, 4) == type &&
        (!flags || get(image + at + 4, 4) == flags))
      return at;
  }
  fprintf(stderr, "no segment %x\n", (unsigned)type);
  exit(1);
}
/* Where an address of the loaded file is in it. */
static size_t place(uint64_t address) {
  for (uint64_t k = 0; k < get(image + 56, 2); k++) {
    const size_t at = EHDR + PHDR * k;
    const uint64_t from = get(image + at + 16, 8);
    if (get(image + at, 4) == 1 && address >= from &&
        address - from < get(image + at + 32, 8))
      return get(image + at + 8, 8) + (size_t)(address - from);
  }
  fprintf(stderr, "no bytes at %llx\n", (unsigned long long)address);
  exit(1);
}
static size_t word(uint64_t tag) {
  size_t at = get(image + segment(2, 0) + 8, 8);
  for (; get(image + at, 8); at += 16)
    if (get(image + at, 8) == tag)
      return at;
  return 0;
}
static uint64_t told(uint64_t tag) {
  const size_t at = word(tag);
  REQUIRE(at);
  return get(image + at + 8, 8);
}
static const char *name_of(uint64_t k) {
  return (char *)image +
         place(told(5) + get(image + place(told(6) + k * SYM), 4));
}
/* The entry for this name in the symbol table that the linker leaves. */
static size_t symbol(const char *wanted) {
  const size_t table = get(image + 40, 8);
  for (uint64_t k = 0; k < get(image + 60, 2); k++) {
    const size_t s = table + SHDR * k;
    if (get(image + s + 4, 4) != 2)
      continue;
    const size_t names =
        get(image + table + SHDR * get(image + s + 40, 4) + 24, 8);
    for (uint64_t j = 1; j < get(image + s + 32, 8) / SYM; j++) {
      const size_t at = get(image + s + 24, 8) + j * SYM;
      if (!strcmp((char *)image + names + get(image + at, 4), wanted))
        return at;
    }
  }
  fprintf(stderr, "no symbol %s\n", wanted);
  exit(1);
}
/* What is asked of both: how the file is mapped, and what the loader is told.
 */
static void mapped(void) {
  changed(0, 8, UINT64_MAX);  /* the kind of file */
  changed(16, 8, UINT64_MAX); /* its type and machine */
  changed(24, 8, UINT64_MAX); /* the entry */
  changed(32, 8, UINT64_MAX); /* the table of segments */
  changed(54, 2, UINT16_MAX); /* the size of one */
  const size_t code = segment(1, 5), data = segment(1, 6),
               stack = segment(0x6474e551, 0), dynamic = segment(2, 0),
               first = segment(1, 4);
  changed(code, 8, UINT64_MAX);
  changed(code + 8, 8, UINT64_MAX);
  changed(code + 16, 8, UINT64_MAX);
  changed(code + 32, 8, UINT64_MAX);
  changed(code + 40, 8, UINT64_MAX);
  changed(data, 8, UINT64_MAX);
  changed(data + 8, 8, UINT64_MAX);
  changed(data + 16, 8, UINT64_MAX);
  changed(stack, 4, UINT32_MAX);
  changed(stack + 4, 4, 1);
  changed(dynamic, 4, UINT32_MAX);
  changed(dynamic + 16, 8, UINT64_MAX);
  changed(first + 4, 4, UINT32_MAX);
  changed(first + 8, 8, UINT64_MAX);
  changed(first + 16, 8, UINT64_MAX);
  /* One that reaches into the page where the next begins. */
  const size_t stored = get(image + first + 32, 8);
  const uint64_t next = get(image + code + 16, 8);
  put(image + first + 32, 8, next);
  put(image + first + 40, 8, next);
  REQUIRE(passes());
  put(image + first + 32, 8, next + 1);
  put(image + first + 40, 8, next + 1);
  REQUIRE(!passes());
  put(image + first + 32, 8, stored);
  put(image + first + 40, 8, stored);
  /* The same bytes at the start, from another place of the file, so that what
     is mapped there are not the headers that were read. */
  const size_t behind = (size + 4095) / 4096 * 4096, whole = size;
  unsigned char *own = image, *longer = calloc(1, behind + stored);
  REQUIRE(longer);
  memcpy(longer, own, size);
  memcpy(longer + behind, own, stored);
  image = longer;
  size = behind + stored;
  REQUIRE(passes());
  put(image + first + 8, 8, behind);
  REQUIRE(!passes());
  free(longer);
  image = own;
  size = whole;
  /* A word of the loader in the place of one that is harmless: code for the
     start and the end, libraries before others, places to look for them, leave
     to change the code, changes in a form that is not read here. */
  static const uint32_t words[] = {
      12,         13,         25,         26,         32,         15,
      29,         22,         36,         16,         17,         0x6ffffefa,
      0x6ffffefb, 0x6ffffefc, 0x7ffffffd, 0x7fffffff, 0x70000001, 0x6ffffef6};
  const size_t spare = word(0x6ffffffb);
  REQUIRE(spare);
  for (unsigned k = 0; k < sizeof words / sizeof *words; k++)
    replaced(spare, 8, words[k]);
  replaced(spare, 8, name ? 1 : 14);
  replaced(spare, 8, 5);             /* one that is there already */
  replaced(spare + 8, 8, 1 | 0x800); /* look nowhere but here */
  replaced(spare + 8, 8, 1 | 2);     /* for all to see */
  /* One that is there already, with the same value. */
  unsigned char was[16];
  memcpy(was, image + spare, sizeof was);
  memcpy(image + spare, image + word(11), sizeof was);
  REQUIRE(!passes());
  memcpy(image + spare, was, sizeof was);
  changed(word(5) + 8, 8, UINT64_MAX);
  changed(word(6) + 8, 8, UINT64_MAX);
  changed(word(11) + 8, 8, UINT64_MAX);
}
/* The text of the object, whose links are left to the caller. */
static void code_at(size_t at, size_t own) {
  for (size_t k = 0; k + 4 <= own;
       k += k < 512 || own - k < 1024 ? 4 : 4 * (1 + own / 16384))
    changed(at + k, 4, k % 3 ? 0x80000001 : UINT32_MAX);
}
static void shortened(void) {
  for (size_t n = size; n; n = n * 15 / 16) {
    const size_t whole = size;
    /* In a copy, so that a sanitizer sees what is read behind it. */
    unsigned char *all = image, *copy = malloc(n);
    REQUIRE(copy);
    memcpy(copy, all, n - 1);
    image = realloc(copy, n > 1 ? n - 1 : 1);
    REQUIRE(image);
    size = n - 1;
    const bool taken = passes();
    free(image);
    image = all;
    size = whole;
    /* The tables of sections at the end matter to a program alone. */
    REQUIRE(!taken || (name && n > size - SHDR * 16));
  }
  /* A change anywhere may or may not matter, and is never followed out of the
     file. */
  for (size_t k = 0; k < size; k += k < 4096 ? 1 : 61) {
    image[k] ^= 0xff;
    (void)passes();
    image[k] ^= 0xff;
  }
}
static void linked_program(const char *source_path) {
  Error e = {0};
  size_t length;
  unsigned char *source = load(source_path, &length);
  Program *p = compile(source, length, &e);
  REQUIRE(p && emit_native_mode(p, find_target("x86_64-linux"),
                                MODE_APPLICATION, &object, &e));
  REQUIRE(passes());
  const unsigned char *o = object.bytes;
  const size_t sections = get(o + 40, 8),
               own = get(o + sections + SHDR + 32, 8),
               links = get(o + sections + 2 * SHDR + 24, 8),
               nlinks = get(o + sections + 2 * SHDR + 32, 8) / RELA,
               symbols = get(o + sections + 3 * SHDR + 24, 8),
               start = symbols + SYM * get(o + sections + 3 * SHDR + 44, 4),
               names = get(o + sections + 4 * SHDR + 24, 8);
  const uint64_t entry = get(image + 24, 8),
                 base = entry - get(o + start + 8, 8);
  const size_t code = place(base);
  REQUIRE(own > 4096 && !memcmp(o + TEXT, image + code, 16));
  code_at(code, own);
  mapped();
  unsigned netx = 0, prepares = 0;
  for (size_t k = 0; k < nlinks; k++) {
    const size_t r = links + RELA * k, at = get(o + r, 8),
                 s = symbols + SYM * get(o + r + 12, 4);
    changed(code + at, 4, UINT32_MAX);
    if (get(o + s + 6, 2))
      continue;
    const char *is = (const char *)o + names + get(o + s, 4);
    const uint64_t to =
        base + at + 4 + (uint64_t)(int64_t)(int32_t)get(image + code + at, 4);
    if (!strncmp(is, "ery_netx_", 9)) {
      const size_t there = symbol(is);
      REQUIRE(get(image + there + 8, 8) == to);
      changed(there + 8, 8, UINT64_MAX);
      changed(there + 4, 1, 15);
      replaced(there + 6, 2, 0);
      replaced(there, 4, 0);
      netx++;
      continue;
    }
    REQUIRE(!strcmp(is, "__libc_start_main"));
    prepares++;
    size_t jump = place(to);
    uint64_t behind = to + 6;
    if (get(image + jump, 2) != 0x25ff) { /* endbr64 */
      changed(jump, 4, UINT32_MAX);
      jump += 4;
      behind += 4;
    }
    changed(jump, 6, UINT64_MAX >> 16);
    const uint64_t slot =
        behind + (uint64_t)(int64_t)(int32_t)get(image + jump + 2, 4);
    /* The one change that the loader makes there, and all others. */
    const uint64_t tables[2][2] = {{told(7), told(8)}, {told(23), told(2)}};
    unsigned fills = 0;
    for (unsigned t = 0; t < 2; t++)
      for (uint64_t j = 0; j < tables[t][1] / RELA; j++) {
        const size_t c = place(tables[t][0]) + RELA * j;
        static const unsigned char kinds[] = {5, 18, 37, 10, 2, 16, 24};
        for (unsigned i = 0; i < sizeof kinds; i++)
          replaced(c + 8, 4, kinds[i]);
        if (get(image + c, 8) == slot) { /* kinds that are allowed elsewhere */
          replaced(c + 8, 4, 1);
          replaced(c + 8, 4, 8);
        }
        replaced(c, 8, base);
        replaced(c, 8, get(image + segment(1, 6) + 16, 8) - 1);
        if (get(image + c, 8) != slot) {
          replaced(c, 8, slot);
          replaced(c, 8, slot + 1);
          replaced(c, 8, slot - 7);
          continue;
        }
        REQUIRE(!strcmp(name_of(get(image + c + 12, 4)), is));
        changed(c, 8, UINT64_MAX);
        changed(c + 8, 4, UINT32_MAX - 1); /* two kinds do the same */
        changed(c + 12, 4, UINT32_MAX);
        changed(c + 16, 8, UINT64_MAX);
        const size_t own_symbol = place(told(6) + SYM * get(image + c + 12, 4));
        changed(own_symbol + 6, 2, UINT16_MAX);
        changed(own_symbol + 8, 8, UINT64_MAX);
        fills++;
      }
    REQUIRE(fills == 1);
    /* What is protected begins behind that pointer. */
    const size_t protects = segment(0x6474e552, 0);
    const uint64_t from = get(image + protects + 16, 8),
                   bytes = get(image + protects + 40, 8);
    put(image + protects + 16, 8, slot + 8);
    put(image + protects + 40, 8, from + bytes - (slot + 8));
    REQUIRE(!passes());
    put(image + protects + 16, 8, from);
    put(image + protects + 40, 8, bytes);
    REQUIRE(passes());
  }
  REQUIRE(netx >= 10 && prepares == 1);
  /* What is protected, who loads the file, and that it says how far it moved.
   */
  const size_t protects = segment(0x6474e552, 0), loader = segment(3, 0),
               table = segment(6, 0);
  changed(protects, 4, UINT32_MAX);
  replaced(protects + 40, 8, 0);
  replaced(protects + 16, 8, 0);
  changed(loader, 4, UINT32_MAX);
  for (size_t k = 0; k < get(image + loader + 32, 8); k++)
    changed(get(image + loader + 8, 8) + k, 1, 255);
  changed(table, 4, UINT32_MAX);
  changed(table + 16, 8, UINT64_MAX);
  /* The libraries. */
  size_t at = get(image + segment(2, 0) + 8, 8);
  unsigned libraries = 0;
  for (; get(image + at, 8); at += 16) {
    if (get(image + at, 8) != 1)
      continue;
    const size_t text = place(told(5) + get(image + at + 8, 8));
    changed(text, 6, UINT64_MAX >> 16);
    changed(at + 8, 8, UINT64_MAX);
    if (!strncmp((char *)image + text, "libssl", 6)) /* not a version */
      replaced(text + strlen((char *)image + text) - 1, 1, 'x');
    libraries++;
  }
  REQUIRE(libraries);
  /* Pointers that are filled in later could not be protected. */
  const size_t now = word(30), more = word(0x6ffffffb);
  const uint64_t was = now ? get(image + now + 8, 8) : 0,
                 then = get(image + more + 8, 8);
  if (now)
    put(image + now + 8, 8, 0);
  put(image + more + 8, 8, then & ~UINT64_C(1));
  REQUIRE(!passes());
  if (now)
    put(image + now + 8, 8, was);
  put(image + more + 8, 8, then);
  REQUIRE(passes());
  /* The same file is not that of another program. */
  static const unsigned char other[] =
      "import std::netx fn main(){netx::capacity()}";
  Object kept = object;
  Program *q = compile(other, sizeof other - 1, &e);
  REQUIRE(q && emit_native_mode(q, find_target("x86_64-linux"),
                                MODE_APPLICATION, &object, &e));
  REQUIRE(!passes());
  free_object(&object);
  release(q);
  object = kept;
  free(source);
  release(p);
}
static void linked_library(const char *path) {
  object.bytes = load(path, &object.size);
  REQUIRE(passes() && !matches_object(&object, image, size));
  const char *own_name = name;
  name = "other.so";
  REQUIRE(!passes());
  name = own_name;
  const unsigned char *o = object.bytes;
  const size_t own = get(o + get(o + 40, 8) + SHDR + 32, 8),
               code = get(image + segment(1, 5) + 8, 8);
  for (size_t k = 0; k < own; k++) /* links too */
    changed(code + k, 1, k % 7 ? 1 : 255);
  for (size_t k = own; k < get(image + segment(1, 5) + 32, 8); k++)
    changed(code + k, 1, 255);
  /* More that can run behind it, where the file has nothing. */
  const size_t runs = segment(1, 5), ends = code + get(image + runs + 32, 8);
  const uint64_t runs_for = ends - code;
  REQUIRE(ends % 4096 && ends % 4096 <= 4096 - 16);
  put(image + runs + 32, 8, runs_for + 16);
  put(image + runs + 40, 8, runs_for + 16);
  REQUIRE(!passes());
  memset(image + ends, 0xcc, 16);
  REQUIRE(passes());
  memset(image + ends, 0, 16);
  put(image + runs + 32, 8, runs_for);
  put(image + runs + 40, 8, runs_for);
  mapped();
  /* The names it offers: each at its place, and no other one. */
  const size_t table = place(told(4)), symbols = place(told(6));
  const uint64_t count = get(image + table + 4, 4);
  REQUIRE(count > 2);
  changed(table, 4, UINT32_MAX);
  changed(table + 4, 4, UINT32_MAX);
  for (uint64_t k = 1; k < count; k++) {
    const size_t s = symbols + SYM * k;
    changed(s, 4, UINT32_MAX);
    changed(s + 4, 2, UINT16_MAX);
    replaced(s + 6, 2, 0);
    changed(s + 8, 8, UINT64_MAX);
    for (const char *c = name_of(k); *c; c++)
      changed((size_t)((const unsigned char *)c - image), 1, 255);
  }
  changed(word(14) + 8, 8, UINT64_MAX);
  replaced(segment(0x6474e552, 0), 4, 7); /* storage of threads */
  /* A library that a program may have, in a file that is otherwise right: its
     name goes behind the others, where the file has nothing. */
  static const char also[] = "libssl.so.3";
  const size_t first = segment(1, 4), spare = word(0x6ffffffb);
  const uint64_t strings = told(10), stored = get(image + first + 32, 8);
  const size_t end = place(told(5)) + strings;
  REQUIRE(end == get(image + first + 8, 8) + stored &&
          end + sizeof also <= get(image + segment(1, 5) + 8, 8));
  memcpy(image + end, also, sizeof also);
  put(image + first + 32, 8, stored + sizeof also);
  put(image + first + 40, 8, stored + sizeof also);
  put(image + word(10) + 8, 8, strings + sizeof also);
  REQUIRE(passes());
  unsigned char was[16];
  memcpy(was, image + spare, sizeof was);
  put(image + spare, 8, 1);
  put(image + spare + 8, 8, strings);
  REQUIRE(!passes());
  memcpy(image + spare, was, sizeof was);
  put(image + word(10) + 8, 8, strings);
  put(image + first + 32, 8, stored);
  put(image + first + 40, 8, stored);
  memset(image + end, 0, sizeof also);
}
int main(int argc, char **argv) {
  REQUIRE(argc >= 4);
  image = load(argv[3], &size);
  if (!strcmp(argv[1], "library")) {
    REQUIRE(argc == 5);
    name = argv[4];
    linked_library(argv[2]);
  } else
    linked_program(argv[2]);
  shortened();
  REQUIRE(passes());
  printf("files refused: %lu\n", refused);
  free(image);
  free_object(&object);
  return 0;
}
