/* An ELF64 relocatable file for x86-64: one text, its relocations, a symbol for
   each function, the routines and the entry, and the note that keeps the stack
   from running. Written byte by byte, so the host's order and layout do not
   matter, and without a date or a path. A library has its exported functions in
   place of the entry, and their names are the only ones from the source. A
   program with std::netx has undefined symbols behind the entry: the functions
   of its runtime that it calls, and the one that prepares the C library. */
#include "backend/native/native.h"
#include <stdlib.h>
#include <string.h>
enum { EHDR = 64, SHDR = 64, RELA = 24, SYM = 24, SECTIONS = 7 };
enum { TEXT = 1, RELOCATIONS, SYMBOLS, STRINGS, NAMES, NOTE };
static const char names[] =
    "\0.text\0.rela.text\0.symtab\0.strtab\0.shstrtab\0.note.GNU-stack";
enum { /* where each begins in `names` */
       NAME_TEXT = 1,
       NAME_RELA = 7,
       NAME_SYMTAB = 18,
       NAME_STRTAB = 26,
       NAME_SHSTRTAB = 34,
       NAME_NOTE = 44
};
typedef struct {
  unsigned char *at;
} Out;
static void put(Out *o, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    *o->at++ = (unsigned char)(v >> (8 * k));
}
static void section(Out *o, uint32_t name, uint32_t type, uint64_t flags,
                    uint64_t offset, uint64_t size, uint32_t link,
                    uint32_t info, uint64_t align, uint64_t entry) {
  put(o, name, 4);
  put(o, type, 4);
  put(o, flags, 8);
  put(o, 0, 8);
  put(o, offset, 8);
  put(o, size, 8);
  put(o, link, 4);
  put(o, info, 4);
  put(o, align, 8);
  put(o, entry, 8);
}
static void symbol(Out *o, uint32_t name, unsigned info, uint32_t value,
                   uint32_t size) {
  put(o, name, 4);
  put(o, info, 1);
  put(o, 0, 1);
  put(o, name ? TEXT : 0, 2);
  put(o, value, 8);
  put(o, size, 8);
}
/* The local names in an object of either format, for whoever reads a profile or
   a trace: a function has its number, a routine its name. */
const char *const routine_name[] = {
    "ery_trap",        "ery_enter",    "ery_leave",    "ery_alloc",
    "ery_new",         "ery_drop",     "ery_read",     "ery_write",
    "ery_error",       "ery_count",    "ery_argument", "ery_read_file",
    "ery_create_file", "ery_clock",    "ery_listen",   "ery_connect",
    "ery_wait",        "ery_readable", "ery_writable", "ery_accept",
    "ery_receive",     "ery_send",     "ery_close",    "ery_return"};
_Static_assert(sizeof routine_name / sizeof *routine_name == ROUTINES,
               "a name for each routine");
unsigned digits(uint32_t v) {
  unsigned n = 1;
  while (v /= 10)
    n++;
  return n;
}
unsigned write_number(char *to, uint32_t v) {
  const unsigned n = digits(v);
  for (unsigned d = n; d-- > 0; v /= 10)
    to[d] = (char)('0' + v % 10);
  return n;
}
/* What is not here and a linker has to find, by the numbers of check.h. */
static const char *const outside_name[LINKED_EXTERNALS] = {
    [EXTERNAL_NETX_BIND] = "ery_netx_bind",
    [EXTERNAL_NETX_CONNECT] = "ery_netx_connect",
    [EXTERNAL_NETX_ACCEPT] = "ery_netx_accept",
    [EXTERNAL_NETX_RECV] = "ery_netx_recv",
    [EXTERNAL_NETX_SEND] = "ery_netx_send",
    [EXTERNAL_NETX_WAIT] = "ery_netx_wait",
    [EXTERNAL_NETX_CTL] = "ery_netx_ctl",
    [EXTERNAL_NETX_TLS_CONFIG] = "ery_netx_tls_config",
    [EXTERNAL_NETX_RESOLVE] = "ery_netx_resolve",
    [EXTERNAL_START] = "__libc_start_main"};
static uint64_t aligned(uint64_t n) { return (n + 15) & ~UINT64_C(15); }
bool write_elf(const Text *t, unsigned char **out, size_t *size) {
  static const char entry[] = "_start", stem[] = "ery_f";
  enum { STEM = sizeof stem - 1 };
  const uint32_t globals = t->nexported ? t->nexported : 1;
  /* The text is below 2^28 bytes and every link takes some of it, so no sum
     here comes near 2^64. */
  uint64_t strings = 1 + (t->nexported ? 0 : sizeof entry);
  for (uint32_t k = 0; k < t->nexported; k++) {
    const Span name = t->p->f[t->exported[k]].name;
    strings += EXPORT_PREFIX + name.end - name.start + 1;
  }
  /* The routines that this runtime has, in the order of their numbers and of
     their places, and by number which one of them each is. */
  uint32_t named = 0, have[ROUTINES], rank[ROUTINES] = {0};
  for (uint32_t k = 0; k < ROUTINES; k++)
    if (t->routine[k]) {
      strings += strlen(routine_name[k]) + 1;
      rank[k] = named;
      have[named++] = k;
    }
  for (uint32_t k = 0; k < t->nf; k++)
    strings += STEM + digits(k) + 1;
  /* And which of the functions outside each one is that the text calls. */
  uint32_t undefined = 0, place[LINKED_EXTERNALS] = {0};
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const uint32_t external = LINK_EXTERNAL(0) - t->links[k].target;
    if (external < LINKED_EXTERNALS)
      place[external] = 1;
  }
  for (uint32_t k = 0; k < LINKED_EXTERNALS; k++)
    if (place[k]) {
      if (!outside_name[k])
        return false;
      strings += strlen(outside_name[k]) + 1;
      place[k] = t->nf + named + 1 + globals + undefined++;
    }
  uint64_t symbols = (uint64_t)t->nf + named + 1 + globals + undefined,
           links = (uint64_t)t->nlinks * RELA;
  uint64_t text_at = EHDR, links_at = aligned(text_at + t->size),
           symbols_at = aligned(links_at + links),
           strings_at = symbols_at + symbols * SYM,
           names_at = strings_at + strings,
           table_at = aligned(names_at + sizeof names),
           whole = table_at + SECTIONS * SHDR;
  if (whole > SIZE_MAX)
    return false;
  unsigned char *bytes = calloc(1, (size_t)whole);
  if (!bytes)
    return false;
  static const unsigned char ident[16] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
  memcpy(bytes, ident, sizeof ident);
  Out o = {bytes + sizeof ident};
  put(&o, 1, 2);  /* relocatable */
  put(&o, 62, 2); /* x86-64 */
  put(&o, 1, 4);
  put(&o, 0, 8); /* no entry address and no segments */
  put(&o, 0, 8);
  put(&o, table_at, 8);
  put(&o, 0, 4);
  put(&o, EHDR, 2);
  put(&o, 0, 4);
  put(&o, SHDR, 2);
  put(&o, SECTIONS, 2);
  put(&o, NAMES, 2);
  memcpy(bytes + text_at, t->text, t->size);
  o.at = bytes + links_at;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    put(&o, l->at, 8);
    put(&o, 4, 4); /* R_X86_64_PLT32: the target, less this place */
    const uint32_t external = LINK_EXTERNAL(0) - l->target;
    put(&o,
        l->target < t->nf ? l->target + 1
        : external < LINKED_EXTERNALS
            ? place[external]
            : t->nf + 1 + rank[UINT32_MAX - l->target],
        4);
    put(&o, UINT64_MAX - 3, 8); /* and less the 4 bytes of the field */
  }
  o.at = bytes + symbols_at;
  symbol(&o, 0, 0, 0, 0);
  uint32_t name = 1;
  char *text = (char *)bytes + strings_at;
  for (uint32_t k = 0; k < t->nf; k++) {
    symbol(&o, name, 0x02, t->start[k], t->end[k] - t->start[k]);
    memcpy(text + name, stem, STEM);
    name += STEM + write_number(text + name + STEM, k) + 1;
  }
  /* A routine ends where the next one begins, and the last with the text. */
  for (uint32_t k = 0; k < named; k++) {
    uint32_t past = k + 1 < named ? t->routine[have[k + 1]] : t->size,
             start = t->routine[have[k]];
    size_t n = strlen(routine_name[have[k]]) + 1;
    symbol(&o, name, 0x02, start, past - start);
    memcpy(text + name, routine_name[have[k]], n);
    name += (uint32_t)n;
  }
  for (uint32_t k = 0; k < t->nexported; k++) {
    const Span at = t->p->f[t->exported[k]].name;
    const uint32_t start = t->start[t->nf + k];
    symbol(&o, name, 0x12, start, t->end[t->nf + k] - start);
    memcpy(text + name, stem, EXPORT_PREFIX);
    memcpy(text + name + EXPORT_PREFIX, t->source + at.start,
           at.end - at.start);
    name += EXPORT_PREFIX + at.end - at.start + 1;
  }
  if (!t->nexported) {
    symbol(&o, name, 0x12, t->entry, t->routine[ROUTINE_TRAP] - t->entry);
    memcpy(text + name, entry, sizeof entry);
    name += sizeof entry;
  }
  for (uint32_t k = 0; k < LINKED_EXTERNALS; k++)
    if (place[k]) {
      put(&o, name, 4);
      put(&o, 0x10, 1); /* global, and nothing else is known of it */
      put(&o, 0, 3);
      put(&o, 0, 8);
      put(&o, 0, 8);
      const size_t n = strlen(outside_name[k]) + 1;
      memcpy(text + name, outside_name[k], n);
      name += (uint32_t)n;
    }
  memcpy(bytes + names_at, names, sizeof names);
  o.at = bytes + table_at;
  section(&o, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  section(&o, NAME_TEXT, 1, 6, text_at, t->size, 0, 0, 16, 0);
  section(&o, NAME_RELA, 4, 0x40, links_at, links, SYMBOLS, TEXT, 8, RELA);
  section(&o, NAME_SYMTAB, 2, 0, symbols_at, symbols * SYM, STRINGS,
          (uint32_t)symbols - globals - undefined, 8, SYM);
  section(&o, NAME_STRTAB, 3, 0, strings_at, strings, 0, 0, 1, 0);
  section(&o, NAME_SHSTRTAB, 3, 0, names_at, sizeof names, 0, 0, 1, 0);
  section(&o, NAME_NOTE, 1, 0, table_at, 0, 0, 0, 1, 0);
  *out = bytes;
  *size = (size_t)whole;
  return true;
}
