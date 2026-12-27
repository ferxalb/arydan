/* An archive is a mark and members, each behind a header of 60 characters and
   at an even place. The first member is the index: how many symbols there are,
   for each where the header of its member is, and their names. Linux and macOS
   write it in two ways. On Linux numbers have their highest byte first. On
   macOS they have it last, a length in bytes stands for the count, each symbol
   also has where its name is, and the names of the members lie before their
   contents, which begin at a multiple of 8. */
#include "archive.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { MARK = 8, HEADER = 60, SYMBOL = 24, MACHO_SYMBOL = 16 };
static uint64_t number(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)at[k] << (8 * k);
  return v;
}
/* Where the global symbols and the names are. */
typedef struct {
  const unsigned char *symbols;
  const char *names;
  size_t count;
} Globals;
static bool is_macho(const Object *o) { return o->bytes[0] == 0xcf; }
static Globals globals(const Object *o) {
  if (is_macho(o)) { /* a table of 16 bytes for each, those defined first */
    const unsigned char *symtab = o->bytes + 208, *dysymtab = symtab + 24;
    return (Globals){o->bytes + number(symtab + 8, 4) +
                         (size_t)number(dysymtab + 16, 4) * MACHO_SYMBOL,
                     (const char *)o->bytes + number(symtab + 16, 4),
                     (size_t)number(dysymtab + 20, 4)};
  }
  const unsigned char *table = o->bytes + number(o->bytes + 40, 8);
  for (unsigned k = 1; k < number(o->bytes + 60, 2); k++) {
    const unsigned char *s = table + 64 * k;
    if (number(s + 4, 4) != 2) /* no table of symbols */
      continue;
    const uint64_t first = number(s + 44, 4), at = number(s + 24, 8),
                   n = number(s + 32, 8) / SYMBOL;
    const unsigned char *names = table + 64 * number(s + 40, 4);
    return (Globals){o->bytes + at + first * SYMBOL,
                     (const char *)o->bytes + number(names + 24, 8),
                     (size_t)(n - first)};
  }
  return (Globals){0};
}
static const char *name(const Globals *g, size_t k) {
  return g->names + number(g->symbols + k * SYMBOL, 4);
}
static const char *macho_name(const Globals *g, size_t k) {
  return g->names + number(g->symbols + k * MACHO_SYMBOL, 4);
}
const char *global_symbol(const Object *o, size_t k) {
  const Globals g = globals(o);
  /* On macOS a name in C has one more character before it in a file. */
  return k >= g.count  ? NULL
         : is_macho(o) ? macho_name(&g, k) + 1
                       : name(&g, k);
}
static unsigned char *member(unsigned char *to, const char *called, size_t n) {
  char header[HEADER + 16]; /* no object comes near ten digits */
  snprintf(header, sizeof header, "%-16s%-12d%-6d%-6d%-8s%-10zu`\n", called, 0,
           0, 0, "644", n);
  memcpy(to, header, HEADER);
  return to + HEADER;
}
static void put(unsigned char *at, size_t v) {
  for (unsigned b = 0; b < 4; b++)
    at[b] = (unsigned char)(v >> (8 * b));
}
static unsigned char *macho_archive(const Object *o, size_t *size) {
  enum { INDEX_NAME = 20, NAME = 12 };
  const Globals g = globals(o);
  size_t names = 0;
  for (size_t k = 0; k < g.count; k++)
    names += strlen(macho_name(&g, k)) + 1;
  names = (names + 7) / 8 * 8;
  const size_t index = 4 + 8 * g.count + 4 + names,
               at = MARK + HEADER + INDEX_NAME + index,
               padded = (o->size + 7) / 8 * 8;
  *size = at + HEADER + NAME + padded;
  unsigned char *bytes = calloc(1, *size);
  if (!bytes)
    return NULL;
  memcpy(bytes, "!<arch>\n", MARK);
  unsigned char *to = member(bytes + MARK, "#1/20", INDEX_NAME + index);
  strcpy((char *)to, "__.SYMDEF");
  to += INDEX_NAME;
  put(to, 8 * g.count);
  unsigned char *entry = to + 4, *text = entry + 8 * g.count + 4;
  put(text - 4, names);
  size_t from = 0;
  for (size_t k = 0; k < g.count; k++) {
    put(entry + 8 * k, from);
    put(entry + 8 * k + 4, at);
    strcpy((char *)text + from, macho_name(&g, k));
    from += strlen(macho_name(&g, k)) + 1;
  }
  to = member(bytes + at, "#1/12", NAME + padded);
  strcpy((char *)to, "unit.o");
  memcpy(to + NAME, o->bytes, o->size);
  return bytes;
}
unsigned char *archive(const Object *o, size_t *size) {
  if (is_macho(o))
    return macho_archive(o, size);
  const Globals g = globals(o);
  size_t index = 4 + 4 * g.count;
  for (size_t k = 0; k < g.count; k++)
    index += strlen(name(&g, k)) + 1;
  index += index % 2;
  const size_t at = MARK + HEADER + index;
  *size = at + HEADER + o->size + o->size % 2;
  unsigned char *bytes = calloc(1, *size);
  if (!bytes)
    return NULL;
  memcpy(bytes, "!<arch>\n", MARK);
  unsigned char *to = member(bytes + MARK, "/", index);
  char *names = (char *)to + 4 + 4 * g.count;
  for (size_t k = 0; k <= g.count; k++) {
    const size_t v = k ? at : g.count;
    for (unsigned b = 0; b < 4; b++)
      *to++ = (unsigned char)(v >> (24 - 8 * b));
  }
  for (size_t k = 0; k < g.count; k++) {
    strcpy(names, name(&g, k));
    names += strlen(names) + 1;
  }
  to = member(bytes + at, "unit.o/", o->size);
  memcpy(to, o->bytes, o->size);
  if (o->size % 2)
    to[o->size] = '\n';
  return bytes;
}
