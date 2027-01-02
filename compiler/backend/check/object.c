/* The files around the code: the relocatable object, and the executable that a
   linker or the generator made of it. All are read as hostile bytes, with every
   offset checked, by a reader that shares nothing with the writers. What a
   linker makes with libraries that are loaded is in linked.c. */
#include "backend/check/elf.h"
#include <string.h>
enum {
  SECTIONS = 16, /* the most that the object is allowed */
  X86_64 = 62,
  PLT32 = 4
};
enum { WRITABLE = 1, ALLOCATED = 2, RUNS = 4, INFO_LINK = 0x40 };
bool elf_header(const File *f, unsigned type) {
  static const unsigned char ident[16] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
  return f->n >= EHDR && !memcmp(f->at, ident, sizeof ident) &&
         get(f, 16, 2) == type && get(f, 18, 2) == X86_64 &&
         get(f, 20, 4) == 1 && !get(f, 48, 4) && get(f, 52, 2) == EHDR;
}
Section elf_section(const File *f, uint64_t table, unsigned k) {
  uint64_t at = table + (uint64_t)k * SHDR;
  return (Section){get(f, at, 4),      get(f, at + 4, 4),  get(f, at + 8, 8),
                   get(f, at + 16, 8), get(f, at + 24, 8), get(f, at + 32, 8),
                   get(f, at + 40, 4), get(f, at + 44, 4), get(f, at + 48, 8),
                   get(f, at + 56, 8)};
}
const char *elf_outside(uint32_t external) {
  switch (external) {
  case EXTERNAL_NETX_BIND:
    return "ery_netx_bind";
  case EXTERNAL_NETX_CONNECT:
    return "ery_netx_connect";
  case EXTERNAL_NETX_ACCEPT:
    return "ery_netx_accept";
  case EXTERNAL_NETX_RECV:
    return "ery_netx_recv";
  case EXTERNAL_NETX_SEND:
    return "ery_netx_send";
  case EXTERNAL_NETX_WAIT:
    return "ery_netx_wait";
  case EXTERNAL_NETX_CTL:
    return "ery_netx_ctl";
  case EXTERNAL_NETX_TLS_CONFIG:
    return "ery_netx_tls_config";
  case EXTERNAL_NETX_RESOLVE:
    return "ery_netx_resolve";
  case EXTERNAL_START:
    return "__libc_start_main";
  default:
    return NULL;
  }
}
static bool named(const File *f, const Section *names, uint64_t at,
                  const char *want) {
  size_t n = strlen(want) + 1;
  return at <= names->size && n <= names->size - at &&
         !memcmp(f->at + names->offset + at, want, n);
}
/* The symbols without a place are at the end, by increasing number of their
   functions, and say nothing but the name. */
static bool undefined(Relocatable *o) {
  const uint64_t n = o->symbols.size / SYM;
  uint64_t k = n;
  while (k > 1 && !get(&o->f, o->symbols.offset + (k - 1) * SYM + 6, 2))
    k--;
  if (n - k > LINKED_EXTERNALS)
    return false;
  uint32_t e = 0;
  for (; k < n; k++, e++) {
    const uint64_t at = o->symbols.offset + k * SYM, name = get(&o->f, at, 4);
    while (
        e < LINKED_EXTERNALS &&
        (!elf_outside(e) || !named(&o->f, &o->strings, name, elf_outside(e))))
      e++;
    if (e == LINKED_EXTERNALS || get(&o->f, at + 4, 4) != 0x10 ||
        get(&o->f, at + 8, 8) || get(&o->f, at + 16, 8))
      return false;
    o->external[o->undefined++] = e;
  }
  return true;
}
bool elf_open(Relocatable *o, const unsigned char *bytes, size_t size) {
  *o = (Relocatable){.f = {bytes, size}};
  const File *f = &o->f;
  if (!elf_header(f, RELOCATABLE) || get(f, 24, 8) || get(f, 32, 8) ||
      get(f, 54, 2) || get(f, 56, 2) || get(f, 58, 2) != SHDR)
    return false;
  uint64_t table = get(f, 40, 8), count = get(f, 60, 2), names = get(f, 62, 2);
  if (!count || count > SECTIONS || !within(f, table, count * SHDR) ||
      names >= count)
    return false;
  Section strings = elf_section(f, table, (unsigned)names), all[SECTIONS];
  if (strings.type != STRTAB || !within(f, strings.offset, strings.size))
    return false;
  bool stack = false;
  unsigned texts = 0, tables = 0, relocations = 0, symbols = 0;
  for (unsigned k = 0; k < count; k++) {
    Section s = all[k] = elf_section(f, table, k);
    if (!k) {
      if (s.type || s.flags || s.size)
        return false;
      continue;
    }
    if (!within(f, s.offset, s.size) || s.address)
      return false;
    if (s.flags & RUNS) {
      if (s.type != PROGBITS || s.flags != (ALLOCATED | RUNS) || s.align != 16)
        return false;
      o->text = s;
      o->text_index = k;
      texts++;
    } else if (s.type == PROGBITS) {
      /* An empty note that says the stack does not run. */
      if (s.flags || s.size || !named(f, &strings, s.name, ".note.GNU-stack"))
        return false;
      stack = true;
    } else if (s.type == RELOCATIONS) {
      if (s.flags != INFO_LINK || s.entry != RELA || s.size % RELA)
        return false;
      o->links = s;
      relocations = k;
      tables++;
    } else if (s.type == SYMTAB) {
      if (s.flags || s.entry != SYM || s.size % SYM || symbols)
        return false;
      o->symbols = s;
      symbols = k;
    } else if (s.type != STRTAB || s.flags)
      return false;
  }
  if (!stack || texts != 1 || tables != 1 || !symbols || !relocations ||
      o->links.link != symbols || o->links.info != o->text_index ||
      o->symbols.link >= count || all[o->symbols.link].type != STRTAB)
    return false;
  o->strings = all[o->symbols.link];
  return undefined(o);
}
/* Where a symbol of the text lies. */
bool elf_symbol(const Relocatable *o, uint64_t k, uint64_t *value) {
  if (!k || k >= o->symbols.size / SYM)
    return false;
  uint64_t at = o->symbols.offset + k * SYM;
  *value = get(&o->f, at + 8, 8);
  return get(&o->f, at + 6, 2) == o->text_index && *value < o->text.size;
}
bool elf_symbols(const Relocatable *o, uint32_t globals, uint64_t *value) {
  const uint64_t n = o->symbols.size / SYM - o->undefined;
  if (n < 1 + (uint64_t)globals || o->symbols.info != n - globals)
    return false;
  for (uint64_t k = 1; k < n; k++) {
    unsigned info = (unsigned)get(&o->f, o->symbols.offset + k * SYM + 4, 1);
    if (info != (k < n - globals ? 0x02u : 0x12u) || !elf_symbol(o, k, value))
      return false;
  }
  return true;
}
bool elf_start(const Relocatable *o, uint64_t *value) {
  return elf_symbols(o, 1, value);
}
/* The global symbols are the entries of a library, each with its name. */
static bool exports(const Relocatable *o, const Text *t) {
  uint64_t value, n = o->symbols.size / SYM;
  if (o->undefined || !elf_symbols(o, t->nexported, &value))
    return false;
  const Section names = o->strings;
  for (uint32_t k = 0; k < t->nexported; k++) {
    const uint64_t s = n - t->nexported + k,
                   at = get(&o->f, o->symbols.offset + s * SYM, 4);
    const Span is = t->p->f[t->exported[k]].name;
    const size_t bytes = is.end - is.start;
    if (!elf_symbol(o, s, &value) || value != t->start[t->nf + k] ||
        at > names.size || names.size - at < EXPORT_PREFIX + bytes + 1)
      return false;
    const unsigned char *name = o->f.at + names.offset + at;
    if (memcmp(name, "ery_", EXPORT_PREFIX) ||
        memcmp(name + EXPORT_PREFIX, t->source + is.start, bytes) ||
        name[EXPORT_PREFIX + bytes])
      return false;
  }
  return true;
}
/* The k-th relocation: a call, whose field is filled with S - P - 4. */
bool elf_call(const Relocatable *o, uint64_t k, Call *c) {
  const uint64_t r = o->links.offset + k * RELA, s = get(&o->f, r + 12, 4),
                 here = o->symbols.size / SYM - o->undefined;
  *c = (Call){get(&o->f, r, 8), 0, LINKED_EXTERNALS};
  if (get(&o->f, r + 8, 4) != PLT32 ||
      get(&o->f, r + 16, 8) != UINT64_MAX - 3 || c->at >= o->text.size ||
      o->text.size - c->at < 4)
    return false;
  if (s < here)
    return elf_symbol(o, s, &c->to);
  if (s - here >= o->undefined)
    return false;
  c->external = o->external[s - here];
  return true;
}
bool witness_object(const Text *t, const unsigned char *bytes, size_t size) {
  Relocatable o;
  uint64_t entry;
  Call c;
  if (!elf_open(&o, bytes, size) || o.text.size != t->size ||
      memcmp(bytes + o.text.offset, t->text, t->size) ||
      o.links.size / RELA != t->nlinks)
    return false;
  const bool library = t->nexported;
  if (library ? !witness_exports(t) || !exports(&o, t)
              : !elf_start(&o, &entry) || entry != t->entry)
    return false;
  uint32_t routine[ROUTINES], to;
  if (t->system != OS_LINUX || !witness_runtime(t, routine))
    return false;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    const uint32_t external = LINK_EXTERNAL(0) - l->target;
    if (!elf_call(&o, k, &c) || c.at != l->at ||
        (external < LINKED_EXTERNALS
             ? c.external != external
             : c.external != LINKED_EXTERNALS ||
                   !witness_target(t, routine, l->target, &to) || c.to != to))
      return false;
  }
  return true;
}
bool elf_same(const Relocatable *o, const File *image, uint64_t base,
              uint64_t from, uint64_t to) {
  return from <= to && !memcmp(o->f.at + o->text.offset + from,
                               image->at + base + from, (size_t)(to - from));
}
/* What a linker may put after the text to end its page: int3, which nothing in
   the text leads to. */
static bool filled(const File *f, uint64_t at, uint64_t n) {
  if (n >= 4096)
    return false;
  while (n--)
    if (get(f, at++, 1) != 0xcc)
      return false;
  return true;
}
/* Whether the system can map a segment as it stands. It maps whole pages, so
   the file and the memory must agree on where in a page the segment starts, and
   one that shared a page with an earlier segment would replace its bytes.
   `past` is the end of the last segment. */
static bool mappable(uint64_t offset, uint64_t address, uint64_t taken,
                     uint64_t *past) {
  enum { PAGE = 4096, FIRST = 1 << 16 };  /* no process gets the lowest pages */
  const uint64_t top = UINT64_C(1) << 32; /* well below stack and libraries */
  uint64_t page = address & ~(uint64_t)(PAGE - 1);
  if (offset % PAGE != address % PAGE || page < FIRST || page < *past ||
      address >= top || taken > top - address)
    return false;
  *past = address + taken;
  return true;
}
bool witness_image(const unsigned char *object, size_t object_size,
                   const unsigned char *bytes, size_t size) {
  enum { SEGMENT = 1, NOTE = 4, TABLE = 6 };
  Relocatable o;
  File f = {bytes, size};
  uint64_t begin;
  if (!elf_open(&o, object, object_size) || !elf_start(&o, &begin))
    return false;
  if (o.undefined)
    return witness_linked_image(object, object_size, bytes, size);
  if (!elf_header(&f, EXECUTABLE) || get(&f, 54, 2) != PHDR)
    return false;
  uint64_t table = get(&f, 32, 8), count = get(&f, 56, 2),
           entry = get(&f, 24, 8);
  if (!count || count > SEGMENTS || !within(&f, table, count * PHDR))
    return false;
  uint64_t past = 0, code = 0;
  unsigned running = 0, stacks = 0;
  for (unsigned k = 0; k < count; k++) {
    uint64_t at = table + (uint64_t)k * PHDR, type = get(&f, at, 4),
             flags = get(&f, at + 4, 4), offset = get(&f, at + 8, 8),
             address = get(&f, at + 16, 8), stored = get(&f, at + 32, 8),
             taken = get(&f, at + 40, 8);
    if (type == UINT32_C(0x6474e551)) { /* PT_GNU_STACK */
      if (flags & PT_RUNS)
        return false;
      stacks++;
      continue;
    }
    /* Notes and the table itself tell the kernel nothing that matters here. An
       interpreter, dynamic linking or thread storage would. */
    if (type == NOTE || type == TABLE || type == UINT32_C(0x6474e553))
      continue;
    if (type != SEGMENT || !within(&f, offset, stored) || stored != taken ||
        !mappable(offset, address, taken, &past) ||
        (flags | PT_RUNS) != (PT_READ | PT_RUNS))
      return false;
    if (!(flags & PT_RUNS))
      continue;
    if (taken < o.text.size || entry < address || entry - address != begin ||
        !filled(&f, offset + o.text.size, taken - o.text.size))
      return false;
    code = offset;
    running++;
  }
  if (running != 1 || stacks != 1)
    return false;
  uint64_t done = 0;
  Call c;
  for (uint64_t k = 0; k < o.links.size / RELA; k++) {
    if (!elf_call(&o, k, &c) || c.at < done ||
        !elf_same(&o, &f, code, done, c.at) ||
        get(&f, code + c.at, 4) != ((c.to - c.at - 4) & UINT32_MAX))
      return false;
    /* A text below 2 GiB keeps every distance in range. */
    done = c.at + 4;
  }
  return o.text.size <= INT32_MAX && elf_same(&o, &f, code, done, o.text.size);
}
/* Every field of the headers with its size, but for those that depend on the
   program: the entry, which witness_image compares, and the bytes of the code.
   What the fields leave, up to the code, is 0. */
bool witness_direct(const unsigned char *object, size_t object_size,
                    const unsigned char *bytes, size_t size) {
  enum { PAGE = 4096, HEADERS = EHDR + 2 * PHDR, FIRST = 0x401000 };
  static const struct {
    uint32_t at, bytes, is;
  } fields[] = {
      {32, 8, EHDR},  {40, 8, 0},     {48, 4, 0},     {52, 2, EHDR},
      {54, 2, PHDR},  {56, 2, 2},     {58, 2, 0},     {60, 2, 0},
      {62, 2, 0},     {64, 4, 1},     {68, 4, 5},     {72, 8, PAGE},
      {80, 8, FIRST}, {88, 8, FIRST}, {112, 8, PAGE}, {120, 4, 0x6474e551},
      {124, 4, 6},    {128, 8, 0},    {136, 8, 0},    {144, 8, 0},
      {152, 8, 0},    {160, 8, 0},    {168, 8, 16}};
  const File f = {bytes, size};
  if (size <= PAGE || size % PAGE ||
      !witness_image(object, object_size, bytes, size) ||
      get(&f, 96, 8) != size - PAGE || get(&f, 104, 8) != size - PAGE)
    return false;
  for (unsigned k = 0; k < sizeof fields / sizeof *fields; k++)
    if (get(&f, fields[k].at, fields[k].bytes) != fields[k].is)
      return false;
  for (uint32_t at = HEADERS; at < PAGE; at++)
    if (bytes[at])
      return false;
  return true;
}
