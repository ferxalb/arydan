/* An archive is a mark and members, each behind a header of 60 characters and
   at an even place. The first member is the index: how many symbols there are,
   for each where the header of its member is, and their names. Numbers in it
   have their highest byte first. */
#include "archive.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { MARK = 8, HEADER = 60, SYMBOL = 24 };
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
static Globals globals(const Object *o) {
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
const char *global_symbol(const Object *o, size_t k) {
  const Globals g = globals(o);
  return k < g.count ? name(&g, k) : NULL;
}
static unsigned char *member(unsigned char *to, const char *called, size_t n) {
  char header[HEADER + 16]; /* no object comes near ten digits */
  snprintf(header, sizeof header, "%-16s%-12d%-6d%-6d%-8s%-10zu`\n", called, 0,
           0, 0, "644", n);
  memcpy(to, header, HEADER);
  return to + HEADER;
}
unsigned char *archive(const Object *o, size_t *size) {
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
