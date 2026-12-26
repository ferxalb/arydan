/* The files around the code: the relocatable object, and the executable that a
   linker or the generator made of it. All are read as hostile bytes, with every
   offset checked, by a reader that shares nothing with the writers. */
#include "backend/check/check.h"
#include "backend/check/digest.h"
#include <string.h>
enum {
  EHDR = 64,
  SHDR = 64,
  PHDR = 56,
  RELA = 24,
  SYM = 24,
  SECTIONS = 16, /* the most that either file is allowed */
  SEGMENTS = 16,
  X86_64 = 62,
  RELOCATABLE = 1,
  EXECUTABLE = 2,
  PLT32 = 4
};
enum { PROGBITS = 1, SYMTAB = 2, STRTAB = 3, RELOCATIONS = 4 };
enum { WRITABLE = 1, ALLOCATED = 2, RUNS = 4, INFO_LINK = 0x40 };
enum { PT_RUNS = 1, PT_READ = 4 };
typedef struct {
  const unsigned char *at;
  size_t n;
} File;
static uint64_t get(const File *f, uint64_t at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)f->at[at + k] << (8 * k);
  return v;
}
/* Whether `n` bytes from `at` lie in the file. */
static bool within(const File *f, uint64_t at, uint64_t n) {
  return at <= f->n && n <= f->n - at;
}
static bool header(const File *f, unsigned type) {
  static const unsigned char ident[16] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
  return f->n >= EHDR && !memcmp(f->at, ident, sizeof ident) &&
         get(f, 16, 2) == type && get(f, 18, 2) == X86_64 &&
         get(f, 20, 4) == 1 && !get(f, 48, 4) && get(f, 52, 2) == EHDR;
}
typedef struct {
  uint64_t name, type, flags, address, offset, size, link, info, align, entry;
} Section;
static Section section(const File *f, uint64_t table, unsigned k) {
  uint64_t at = table + (uint64_t)k * SHDR;
  return (Section){get(f, at, 4),      get(f, at + 4, 4),  get(f, at + 8, 8),
                   get(f, at + 16, 8), get(f, at + 24, 8), get(f, at + 32, 8),
                   get(f, at + 40, 4), get(f, at + 44, 4), get(f, at + 48, 8),
                   get(f, at + 56, 8)};
}
/* The parts of the object that matter, found and bounded. */
typedef struct {
  File f;
  Section text, links, symbols;
  uint32_t text_index;
} Relocatable;
static bool named(const File *f, const Section *names, uint64_t at,
                  const char *want) {
  size_t n = strlen(want) + 1;
  return at <= names->size && n <= names->size - at &&
         !memcmp(f->at + names->offset + at, want, n);
}
static bool open_object(Relocatable *o, const unsigned char *bytes,
                        size_t size) {
  *o = (Relocatable){.f = {bytes, size}};
  const File *f = &o->f;
  if (!header(f, RELOCATABLE) || get(f, 24, 8) || get(f, 32, 8) ||
      get(f, 54, 2) || get(f, 56, 2) || get(f, 58, 2) != SHDR)
    return false;
  uint64_t table = get(f, 40, 8), count = get(f, 60, 2), names = get(f, 62, 2);
  if (!count || count > SECTIONS || !within(f, table, count * SHDR) ||
      names >= count)
    return false;
  Section strings = section(f, table, (unsigned)names), all[SECTIONS];
  if (strings.type != STRTAB || !within(f, strings.offset, strings.size))
    return false;
  bool stack = false;
  unsigned texts = 0, tables = 0, relocations = 0, symbols = 0;
  for (unsigned k = 0; k < count; k++) {
    Section s = all[k] = section(f, table, k);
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
  return stack && texts == 1 && tables == 1 && symbols && relocations &&
         o->links.link == symbols && o->links.info == o->text_index &&
         o->symbols.link < count && all[o->symbols.link].type == STRTAB;
}
/* Where a symbol of the text lies. The first symbol is empty and no other may
   be undefined, so nothing from outside can be linked in. */
static bool symbol(const Relocatable *o, uint64_t k, uint64_t *value) {
  if (!k || k >= o->symbols.size / SYM)
    return false;
  uint64_t at = o->symbols.offset + k * SYM;
  *value = get(&o->f, at + 8, 8);
  return get(&o->f, at + 6, 2) == o->text_index && *value < o->text.size;
}
/* The last `globals` symbols are global and all others local, and each is a
   function. `value` is where the last one lies. */
static bool symbols(const Relocatable *o, uint32_t globals, uint64_t *value) {
  uint64_t n = o->symbols.size / SYM;
  if (n < 1 + (uint64_t)globals || o->symbols.info != n - globals)
    return false;
  for (uint64_t k = 1; k < n; k++) {
    unsigned info = (unsigned)get(&o->f, o->symbols.offset + k * SYM + 4, 1);
    if (info != (k < n - globals ? 0x02u : 0x12u) || !symbol(o, k, value))
      return false;
  }
  return true;
}
/* The one global symbol. */
static bool start(const Relocatable *o, uint64_t *value) {
  return symbols(o, 1, value);
}
/* The global symbols are the entries of a library, each with its name. */
static bool exports(const Relocatable *o, const Text *t) {
  uint64_t value, n = o->symbols.size / SYM;
  if (!symbols(o, t->nexported, &value))
    return false;
  const uint64_t table = get(&o->f, 40, 8);
  const Section names = section(&o->f, table, (unsigned)o->symbols.link);
  for (uint32_t k = 0; k < t->nexported; k++) {
    const uint64_t s = n - t->nexported + k,
                   at = get(&o->f, o->symbols.offset + s * SYM, 4);
    const Span is = t->p->f[t->exported[k]].name;
    const size_t bytes = is.end - is.start;
    if (!symbol(o, s, &value) || value != t->start[t->nf + k] ||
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
static bool relocation(const Relocatable *o, uint64_t k, uint64_t *at,
                       uint64_t *target) {
  uint64_t r = o->links.offset + k * RELA;
  *at = get(&o->f, r, 8);
  return get(&o->f, r + 8, 4) == PLT32 &&
         get(&o->f, r + 16, 8) == UINT64_MAX - 3 &&
         symbol(o, get(&o->f, r + 12, 4), target) && *at < o->text.size &&
         o->text.size - *at >= 4;
}
/* The runtimes that were reviewed, by all their bytes, with the distance of the
   call of main still 0. What each routine does is trusted: the contracts are in
   docs/internals/native.md. An address of a routine is known here only as a
   part of a runtime that is known, so no link can lead into the middle of one.
 */
typedef struct {
  uint32_t size, main;
  Mode mode;
  uint32_t routine[ROUTINES], digest[8];
} Known;
#define STREAMS_ALONE                                                          \
  [ROUTINE_TRAP] = 0x62, [ROUTINE_READ] = 0x11e, [ROUTINE_WRITE] = 0x144,      \
  [ROUTINE_ERROR] = 0x14c
#define STREAMS_AND_MEMORY                                                     \
  [ROUTINE_TRAP] = 0x92, [ROUTINE_ENTER] = 0x17e, [ROUTINE_LEAVE] = 0x197,     \
  [ROUTINE_ALLOC] = 0x1c8, [ROUTINE_NEW] = 0x1e7, [ROUTINE_DROP] = 0x2f3,      \
  [ROUTINE_READ] = 0x3d3, [ROUTINE_WRITE] = 0x3f9, [ROUTINE_ERROR] = 0x401
#define ARGUMENTS                                                              \
  [ROUTINE_TRAP] = 0xa6, [ROUTINE_ENTER] = 0x192, [ROUTINE_LEAVE] = 0x1ab,     \
  [ROUTINE_ALLOC] = 0x1dc, [ROUTINE_NEW] = 0x1fb, [ROUTINE_DROP] = 0x307,      \
  [ROUTINE_READ] = 0x3e7, [ROUTINE_WRITE] = 0x40d, [ROUTINE_ERROR] = 0x415,    \
  [ROUTINE_COUNT] = 0x44e, [ROUTINE_ARGUMENT] = 0x45e
#define SOCKETS_TOO                                                            \
  [ROUTINE_TRAP] = 0xa6, [ROUTINE_ENTER] = 0x192, [ROUTINE_LEAVE] = 0x44e,     \
  [ROUTINE_ALLOC] = 0x1dc, [ROUTINE_NEW] = 0x1fb, [ROUTINE_DROP] = 0x481,      \
  [ROUTINE_READ] = 0x3e7, [ROUTINE_WRITE] = 0x40d, [ROUTINE_ERROR] = 0x415,    \
  [ROUTINE_CLOCK] = 0x4c3, [ROUTINE_LISTEN] = 0x63b,                           \
  [ROUTINE_CONNECT] = 0x6fb, [ROUTINE_WAIT] = 0x8c4,                           \
  [ROUTINE_READABLE] = 0x82d, [ROUTINE_WRITABLE] = 0x831,                      \
  [ROUTINE_ACCEPT] = 0x7a0, [ROUTINE_RECEIVE] = 0x7ec, [ROUTINE_SEND] = 0x7f1, \
  [ROUTINE_CLOSE] = 0x5e2
static const Known known_runtime[] = {
    /* Version 1, for programs that do not allocate. */
    {223,
     7,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x23},
     {0x50306bb3, 0x01b4fa04, 0x4989b1fc, 0x08944bc2, 0x0e127e73, 0xa60e9a34,
      0xb09dea78, 0x83afc1de}},
    /* Version 2, with the memory of regions and owners. */
    {916,
     30,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x53,
      [ROUTINE_ENTER] = 0x13f,
      [ROUTINE_LEAVE] = 0x158,
      [ROUTINE_ALLOC] = 0x189,
      [ROUTINE_NEW] = 0x1a8,
      [ROUTINE_DROP] = 0x2b4},
     {0xed7a076f, 0xb0fe525d, 0x734548be, 0xdbdd07ed, 0x029847bf, 0x5497dd80,
      0x0d40b5ae, 0xe644ce32}},
    /* Version 3, version 1 with the standard streams, as each mode has it. */
    {389,
     42,
     MODE_RESULT,
     {STREAMS_ALONE},
     {0x8008e038, 0xc9910cd3, 0xad927498, 0x79011d04, 0x5a9e480f, 0x079f8471,
      0x5f0b7db1, 0x62de8674}},
    {389,
     42,
     MODE_APPLICATION,
     {STREAMS_ALONE},
     {0xaaea5100, 0x9d04d62e, 0x54f65b81, 0xa499cc88, 0x5370f27b, 0x6fd24c66,
      0x287b3c5d, 0x143461d4}},
    /* Version 4, version 2 with them. */
    {1082,
     65,
     MODE_RESULT,
     {STREAMS_AND_MEMORY},
     {0xdfe2e97d, 0x92156c4f, 0x5148e6de, 0x5436c073, 0xc3a11b3e, 0x2950b6c5,
      0x91a77c89, 0x4c46cef7}},
    {1082,
     65,
     MODE_APPLICATION,
     {STREAMS_AND_MEMORY},
     {0x19322461, 0xb5ec885d, 0x6634fd29, 0x253c219e, 0xa6d72cde, 0x518061af,
      0xc50d5903, 0x08b83a88}},
    /* Version 5, version 4 behind another entry and with the arguments. */
    {1215,
     85,
     MODE_RESULT,
     {ARGUMENTS},
     {0x8b0a0fc6, 0xcfa23c02, 0xa02ca2e0, 0x3608ef88, 0x599cc259, 0xd1f446c1,
      0xfa53c353, 0x7d531828}},
    {1215,
     85,
     MODE_APPLICATION,
     {ARGUMENTS},
     {0x956c78be, 0x68f3642e, 0x6be3a483, 0xaa65f9c1, 0x729d63a4, 0x9aca7dfe,
      0xc5048adf, 0x247aeb08}},
    /* Version 6, version 5 with files. */
    {1603,
     85,
     MODE_RESULT,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0x901e12be, 0x2f9cc265, 0xf7e856ff, 0x8f878e4a, 0xed527e1b, 0xe3068d50,
      0x10deb4b6, 0x02b241bb}},
    {1603,
     85,
     MODE_APPLICATION,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0xccafce14, 0xbdaf0aa0, 0xa3939035, 0xc218643e, 0xe04abf58, 0x24181d51,
      0x658e2104, 0xb8fb8cc3}},
    /* Version 7, version 5 with sockets and the clock, and a longer state. */
    {2588,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x2e7fe22b, 0x97d4debb, 0x16e37e57, 0xec8a896c, 0x2a0c3001, 0x74155406,
      0x31f0c546, 0xa8d958ec}},
    {2588,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x763b2a13, 0xe255840f, 0x8e497d45, 0x1322584b, 0x027fe642, 0x27d85e4e,
      0x28dbc61c, 0x134455a9}},
    /* Version 8, version 6 with them. */
    {2976,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x2b213b53, 0x7580808c, 0x42f24b41, 0x533aae79, 0xf0eba2dd, 0xb70c1e55,
      0x6d5b5ba9, 0xc0b76ffc}},
    {2976,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x716cb0c8, 0xc404306d, 0x328911f9, 0xddcad567, 0x23d4a7c1, 0x8ee0a768,
      0x1dc07b50, 0xdfaea640}},
    /* Version 9, the memory of version 2 for the calls of a library. */
    {877,
     0,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x10,
      [ROUTINE_ENTER] = 0xfc,
      [ROUTINE_LEAVE] = 0x115,
      [ROUTINE_ALLOC] = 0x146,
      [ROUTINE_NEW] = 0x165,
      [ROUTINE_DROP] = 0x271,
      [ROUTINE_RETURN] = 0x351},
     {0xd9005643, 0x074eb3f9, 0x0fa7cc36, 0x31b987e3, 0xd312add5, 0x09a53b63,
      0x35b91767, 0xffdd2c8a}}};
#undef SOCKETS_TOO
#undef STREAMS_ALONE
#undef STREAMS_AND_MEMORY
#undef ARGUMENTS
/* What the operations of a program reach. A runtime that has more would make
   the object say more than the program does. */
static bool permitted(const IR *p, const Known *runtime) {
  bool arguments = false, files = false, network = false;
  for (unsigned j = 0; p && j < p->count; j++) {
    arguments |= is_access(p->ins[j].op) || is_net(p->ins[j].op);
    network |= is_net(p->ins[j].op);
    files |= p->ins[j].op == READ_FILE || p->ins[j].op == CREATE_FILE;
  }
  return !runtime->routine[ROUTINE_COUNT] == !arguments &&
         !runtime->routine[ROUTINE_READ_FILE] == !files &&
         !runtime->routine[ROUTINE_LISTEN] == !network;
}
static const Known *recognized(const Text *t) {
  uint32_t is[8];
  digest(t->text + t->entry, t->size - t->entry, is);
  for (unsigned k = 0; k < sizeof known_runtime / sizeof *known_runtime; k++)
    if (t->size - t->entry == known_runtime[k].size &&
        !memcmp(is, known_runtime[k].digest, sizeof is))
      return &known_runtime[k];
  return NULL;
}
bool witness_object(const Text *t, const unsigned char *bytes, size_t size) {
  Relocatable o;
  uint64_t entry, at, target;
  if (!open_object(&o, bytes, size) || o.text.size != t->size ||
      memcmp(bytes + o.text.offset, t->text, t->size) ||
      o.links.size / RELA != t->nlinks)
    return false;
  const bool library = t->nexported;
  if (library ? !witness_exports(t) || !exports(&o, t)
              : !start(&o, &entry) || entry != t->entry)
    return false;
  /* Functions follow one another with only int3 between them, then the entries
     of a library do, and the runtime follows them. */
  const uint32_t pieces = t->nf + t->nexported;
  uint32_t past = 0;
  for (uint32_t k = 0; k <= pieces; k++) {
    uint32_t next = k < pieces ? t->start[k] : t->entry;
    if (next < past || next - past >= 16 || next % 16 || next > t->size)
      return false;
    for (; past < next; past++)
      if (t->text[past] != 0xcc)
        return false;
    if (k < pieces)
      past = t->end[k];
  }
  const Known *runtime = recognized(t);
  /* One that ends the process in the other way is not what was asked for. */
  if (!runtime || runtime->mode != t->mode ||
      !runtime->routine[ROUTINE_RETURN] == library)
    return false;
  if (!permitted(t->p, runtime))
    return false;
  /* The runtime calls main and nothing else, and that of a library nothing. */
  if (!library && (!t->nlinks || t->links[t->nlinks - 1].target != t->main_id ||
                   t->links[t->nlinks - 1].at != t->entry + runtime->main ||
                   (t->nlinks > 1 && t->links[t->nlinks - 2].at >= t->entry)))
    return false;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    uint32_t routine = LINK_TRAP - l->target, to;
    if (l->target < t->nf)
      to = t->start[l->target];
    else if (routine < ROUTINES && runtime->routine[routine])
      to = t->entry + runtime->routine[routine];
    else
      return false;
    if (!relocation(&o, k, &at, &target) || at != l->at || target != to)
      return false;
  }
  return true;
}
/* The bytes from `from` to `to` of the text are unchanged. */
static bool same(const Relocatable *o, const File *image, uint64_t base,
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
  if (!open_object(&o, object, object_size) || !start(&o, &begin) ||
      !header(&f, EXECUTABLE) || get(&f, 54, 2) != PHDR)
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
  uint64_t done = 0, at, target;
  for (uint64_t k = 0; k < o.links.size / RELA; k++) {
    if (!relocation(&o, k, &at, &target) || at < done ||
        !same(&o, &f, code, done, at) ||
        get(&f, code + at, 4) != ((target - at - 4) & UINT32_MAX))
      return false;
    /* A text below 2 GiB keeps every distance in range. */
    done = at + 4;
  }
  return o.text.size <= INT32_MAX && same(&o, &f, code, done, o.text.size);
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
