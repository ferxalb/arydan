/* The archives that the driver has from Erydan, for libraries of both systems,
   byte for byte against what is put together here from the names in the source
   and the object. The bytes of the index are written out in the order of each
   system and not computed as in tooling/erydan/archive.ery. */
#include "../../driver/archive.h"
#include <stdbool.h>
#include <stdint.h>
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
static unsigned char small[1 << 20], *want = small;
static size_t room = sizeof small;
static size_t size;
static void add(const void *bytes, size_t n) {
  REQUIRE(n <= room - size);
  memcpy(want + size, bytes, n);
  size += n;
}
static unsigned char *want_more(size_t n) {
  want = malloc(n);
  room = n;
  if (!want)
    exit(1);
  return want;
}
static void big(size_t v) {
  const unsigned char b[] = {(unsigned char)(v >> 24), (unsigned char)(v >> 16),
                             (unsigned char)(v >> 8), (unsigned char)v};
  add(b, 4);
}
static void little(size_t v) {
  const unsigned char b[] = {(unsigned char)v, (unsigned char)(v >> 8),
                             (unsigned char)(v >> 16),
                             (unsigned char)(v >> 24)};
  add(b, 4);
}
static void header(const char *name, size_t n) {
  char line[80];
  REQUIRE(snprintf(line, sizeof line, "%-16s0           0     0     644     "
                                      "%-10zu`\n", name, n) == 60);
  add(line, 60);
}
static void fill(size_t unit, char with) {
  while (size % unit)
    add(&with, 1);
}
static void expect(const Object *o, char names[][40], size_t count, bool mac) {
  size_t text = 0;
  for (size_t k = 0; k < count; k++)
    text += strlen(names[k]) + 1 + mac;
  size = 0;
  add("!<arch>\n", 8);
  if (mac) {
    while (text % 8)
      text++;
    const size_t index = 28 + 8 * count + text;
    header("#1/20", index);
    add("__.SYMDEF\0\0\0\0\0\0\0\0\0\0\0", 20);
    little(8 * count);
    for (size_t k = 0, from = 0; k < count; k++) {
      little(from);
      little(68 + index);
      from += strlen(names[k]) + 2;
    }
    little(text);
    for (size_t k = 0; k < count; k++) {
      add("_", 1);
      add(names[k], strlen(names[k]) + 1);
    }
    while (size < 68 + index)
      add("", 1);
    header("#1/12", 12 + (o->size + 7) / 8 * 8);
    add("unit.o\0\0\0\0\0\0", 12);
    REQUIRE(size % 8 == 0);
    add(o->bytes, o->size);
    fill(8, 0);
    return;
  }
  const size_t index = (4 + 4 * count + text + 1) / 2 * 2;
  header("/", index);
  big(count);
  for (size_t k = 0; k < count; k++)
    big(68 + index);
  for (size_t k = 0; k < count; k++)
    add(names[k], strlen(names[k]) + 1);
  fill(2, 0);
  header("unit.o/", o->size);
  add(o->bytes, o->size);
  fill(2, '\n');
}
/* `count` functions, with names of different lengths. */
static void library(size_t count, size_t longer, bool mac) {
  static char source[1 << 14];
  static char names[FUNCS][40];
  size_t n = 0;
  for (size_t k = 0; k < count; k++) {
    snprintf(names[k], sizeof names[k], "ery_%.*s%zu", (int)((k + longer) % 9),
             "abcdefghi", k + 100);
    /* A name does not begin with a digit. */
    if (names[k][4] < 'a')
      names[k][4] = 'z';
    n += (size_t)snprintf(source + n, sizeof source - n,
                          "pub fn %s(a:u8)->u8{a} ", names[k] + 4);
  }
  n += (size_t)snprintf(source + n, sizeof source - n, "fn main(){0}");
  Error e;
  Program *p = compile((const unsigned char *)source, n, &e);
  REQUIRE(p);
  const Source root = {"root", (const unsigned char *)source, n};
  Object o;
  REQUIRE(emit_library(p, find_target(mac ? "x86_64-macos" : "x86_64-linux"),
                       &root, &o, &e));
  release(p);
  for (size_t k = 0; k < count; k++)
    REQUIRE(global_symbol(&o, k) && !strcmp(global_symbol(&o, k), names[k]));
  REQUIRE(!global_symbol(&o, count) && !global_symbol(&o, SIZE_MAX));
  /* An object of any length: what is behind it belongs to nobody. */
  unsigned char *longest = malloc(o.size + 8);
  REQUIRE(longest);
  memcpy(longest, o.bytes, o.size);
  memset(longest + o.size, 0xa5, 8);
  for (size_t more = 0; more < 8; more++) {
    const Object other = {longest, o.size + more};
    size_t got;
    unsigned char *made = archive(&other, &got);
    REQUIRE(made);
    expect(&other, names, count, mac);
    REQUIRE(got == size && !memcmp(made, want, size));
    free(made);
  }
  free(longest);
  free_object(&o);
}
/* An object of more than the most elements that an entry takes, so that the
   archive is made from its two ends: a Mach-O and an ELF object of one symbol,
   put together by hand, with the tables at their end. */
static void set(unsigned char *at, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    at[k] = (unsigned char)(v >> (8 * k));
}
static void longer_than_a_piece(bool mac) {
  enum { SIZE = (3 << 20) + 5, AT = SIZE - 512 };
  unsigned char *bytes = calloc(1, SIZE);
  REQUIRE(bytes);
  if (mac) {
    set(bytes, 0xfeedfacf, 4);
    set(bytes + 208 + 8, AT, 4);      /* symbols */
    set(bytes + 208 + 16, AT + 64, 4); /* names */
    set(bytes + 232 + 20, 1, 4);      /* one global, and no local */
    set(bytes + AT, 1, 4);
  } else {
    set(bytes + 40, AT, 8); /* sections */
    set(bytes + 60, 3, 2);
    set(bytes + AT + 64 + 4, 2, 4);        /* the symbol table */
    set(bytes + AT + 64 + 24, AT + 256, 8);
    set(bytes + AT + 64 + 32, 24, 8);
    set(bytes + AT + 64 + 40, 2, 4);
    set(bytes + AT + 128 + 24, AT + 64 + 256, 8); /* its names */
    set(bytes + AT + 256, 1, 4);
  }
  memcpy(bytes + AT + (mac ? 64 : 320) + 1, mac ? "_ery_a" : "ery_a",
         mac ? 7 : 6);
  static char names[1][40] = {"ery_a"};
  const Object o = {bytes, SIZE};
  const unsigned char *kept;
  kept = want_more(SIZE + 4096);
  size_t got;
  unsigned char *made = archive(&o, &got);
  REQUIRE(made && global_symbol(&o, 0) && !strcmp(global_symbol(&o, 0), "ery_a"));
  expect(&o, names, 1, mac);
  REQUIRE(got == size && !memcmp(made, kept, size));
  free(made);
  free(bytes);
}
int main(void) {
  for (unsigned mac = 0; mac < 2; mac++)
    for (size_t count = 1; count < FUNCS; count += count < 10 ? 1 : 53)
      for (size_t longer = 0; longer < 9; longer++)
        library(count, longer, mac);
  for (unsigned mac = 0; mac < 2; mac++) {
    longer_than_a_piece(mac);
    free(want);
  }
  return 0;
}
