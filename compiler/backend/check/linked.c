/* What a linker makes of an object for Linux when something is loaded with it:
   a program with the runtime of std::netx, which needs the C library, and a
   library that other programs load. Both are ELF files that move as a whole
   (ET_DYN), read as hostile bytes, and only by what the kernel and the loader
   follow: the program headers and the dynamic table with what it leads to. The
   sections are believed in one place alone, as said below.

   For both the witness shows that

     - the code of the object is in the one segment that runs, each of its links
       leads where the object says, and nothing else of it has changed,
     - no segment is both writable and executable, no page belongs to two of
       them, and no change that the loader makes reaches the code,
     - the loader runs nothing of the file before the program does, looks for
       libraries in no place that the file names, and takes only libraries that
       are listed here.

   A program starts at the entry of the object. Its call of __libc_start_main
   leads to a jump through a pointer that the loader fills in with that function
   and protects. Its calls of std::netx lead to code of the same file outside of
   the object, where the symbol table has a function of that name. That table is
   the linker's word, and that the archive is the one of this build is what the
   driver sees to. macho_netx.c takes the same for macOS.

   A library has no code but that of the object, no import, and no change that
   the loader makes at all. Its hash table leads to exactly the global symbols
   of the object. */
#include "backend/check/elf.h"
#include <string.h>
enum { PAGE = 4096, LOADS = 8, DYNAMIC_ENTRY = 16, MOST_TABLE = 64 };
enum { /* of program headers */
       MAPPED = 1,
       DYNAMIC = 2,
       INTERPRETER = 3,
       NOTE = 4,
       TABLE = 6,
       UNWINDING = 0x6474e550,
       STACK = 0x6474e551,
       PROTECTED = 0x6474e552,
       PROPERTY = 0x6474e553
};
/* The entries of the dynamic table that a file may have, each at most once but
   the first, and what has to be true of them. Whatever is not here is refused,
   among it code to run at the start and the end, paths to look for libraries,
   and leave to change the code. */
typedef enum {
  D_NEEDED,
  D_STRINGS,
  D_SYMBOLS,
  D_STRING_BYTES,
  D_SYMBOL_BYTES,
  D_HASH,
  D_GNU_HASH,
  D_DEBUG,
  D_POINTERS,
  D_JUMP_BYTES,
  D_JUMP_KIND,
  D_JUMPS,
  D_RELOCATIONS,
  D_RELOCATION_BYTES,
  D_RELOCATION_ENTRY,
  D_RELATIVE,
  D_BIND_NOW,
  D_FLAGS,
  D_MORE_FLAGS,
  D_VERSIONS,
  D_VERSIONS_NEEDED,
  D_VERSION_COUNT,
  D_NAME,
  ENTRIES
} Entry;
static const struct {
  uint32_t tag;
  bool program, library;
} entries[ENTRIES] = {[D_NEEDED] = {1, true, false},
                      [D_STRINGS] = {5, true, true},
                      [D_SYMBOLS] = {6, true, true},
                      [D_STRING_BYTES] = {10, true, true},
                      [D_SYMBOL_BYTES] = {11, true, true},
                      [D_HASH] = {4, true, true},
                      [D_GNU_HASH] = {0x6ffffef5, true, false},
                      [D_DEBUG] = {21, true, false},
                      [D_POINTERS] = {3, true, false},
                      [D_JUMP_BYTES] = {2, true, false},
                      [D_JUMP_KIND] = {20, true, false},
                      [D_JUMPS] = {23, true, false},
                      [D_RELOCATIONS] = {7, true, false},
                      [D_RELOCATION_BYTES] = {8, true, false},
                      [D_RELOCATION_ENTRY] = {9, true, false},
                      [D_RELATIVE] = {0x6ffffff9, true, false},
                      [D_BIND_NOW] = {24, true, true},
                      [D_FLAGS] = {30, true, true},
                      [D_MORE_FLAGS] = {0x6ffffffb, true, true},
                      [D_VERSIONS] = {0x6ffffff0, true, false},
                      [D_VERSIONS_NEEDED] = {0x6ffffffe, true, false},
                      [D_VERSION_COUNT] = {0x6fffffff, true, false},
                      [D_NAME] = {14, false, true}};
enum { FLAG_NOW = 8, MORE_NOW = 1, MORE_MOVES = 0x08000000 };
enum { MOVED = 8, POINTER = 6, LAZY = 7, ADDRESS = 1 }; /* relocations */
typedef struct {
  uint64_t address, offset, stored, taken;
  unsigned flags;
} Segment;
typedef struct {
  File f;
  Segment load[LOADS];
  unsigned loads;
  const Segment *code, *data;
  uint64_t protected_at, protected_bytes; /* what is made read-only */
  bool has[ENTRIES];
  uint64_t value[ENTRIES];
  bool c_library;
} Loaded;
/* Where `n` bytes that lie at this address as the file is loaded are in it. */
static bool found(const Loaded *x, uint64_t address, uint64_t n, uint64_t *at) {
  for (unsigned k = 0; k < x->loads; k++) {
    const Segment *s = &x->load[k];
    if (address >= s->address && address - s->address <= s->stored &&
        n <= s->stored - (address - s->address)) {
      *at = s->offset + (address - s->address);
      return true;
    }
  }
  return false;
}
static bool lies_in(const Segment *s, uint64_t address, uint64_t n) {
  return s && address >= s->address && address - s->address <= s->taken &&
         n <= s->taken - (address - s->address);
}
/* A string with this beginning at an address, which ends in the same segment.
   NULL if there is none. */
static const char *text_at(const Loaded *x, uint64_t address, uint64_t limit) {
  uint64_t at;
  if (!limit || !found(x, address, limit, &at) ||
      !memchr(x->f.at + at, 0, (size_t)limit))
    return NULL;
  return (const char *)x->f.at + at;
}
/* The libraries that a program may be loaded with. Those for TLS have a number
   in their name that says which version their functions have. */
static bool permitted(const char *name, bool *c_library) {
  static const char *const tls[] = {"libssl.so.", "libcrypto.so."};
  if (!strcmp(name, "libc.so.6"))
    return *c_library = true;
  if (!strcmp(name, "libpthread.so.0"))
    return true;
  for (unsigned k = 0; k < 2; k++) {
    const size_t n = strlen(tls[k]);
    if (!strncmp(name, tls[k], n) && name[n] &&
        strspn(name + n, "0123456789.") == strlen(name + n))
      return true;
  }
  return false;
}
/* The segments: what is mapped, and what else the loader is told. */
static bool segments(Loaded *x, bool program, uint64_t table[3]) {
  static const char loader[] = "/lib64/ld-linux-x86-64.so.2";
  const File *f = &x->f;
  const uint64_t count = get(f, 56, 2), top = UINT64_C(1) << 32;
  uint64_t past = 0;
  unsigned tables = 0, loaders = 0, stacks = 0, dynamic = 0, protected = 0;
  if (!count || count > SEGMENTS || get(f, 54, 2) != PHDR ||
      get(f, 32, 8) != EHDR || !within(f, EHDR, count * PHDR))
    return false;
  for (unsigned k = 0; k < count; k++) {
    const uint64_t at = EHDR + (uint64_t)k * PHDR, type = get(f, at, 4);
    const Segment s = {get(f, at + 16, 8), get(f, at + 8, 8),
                       get(f, at + 32, 8), get(f, at + 40, 8),
                       (unsigned)get(f, at + 4, 4)};
    switch (type) {
    case MAPPED:
      /* The first one has the headers, where the loader expects them. Each
         begins on a page that no other one has. */
      if (x->loads == LOADS || (!x->loads && (s.address || s.offset)) ||
          !within(f, s.offset, s.stored) || s.stored > s.taken || !s.taken ||
          s.address >= top || s.taken > top - s.address ||
          s.offset % PAGE != s.address % PAGE ||
          (s.address & ~(uint64_t)(PAGE - 1)) < past)
        return false;
      past = s.address + s.taken;
      x->load[x->loads] = s;
      if (s.flags == (PT_READ | PT_RUNS)) {
        if (x->code || s.stored != s.taken)
          return false;
        x->code = &x->load[x->loads];
      } else if (s.flags == (PT_READ | PT_WRITES)) {
        if (x->data)
          return false;
        x->data = &x->load[x->loads];
      } else if (s.flags != PT_READ || s.stored != s.taken)
        return false;
      x->loads++;
      break;
    case DYNAMIC:
      table[0] = s.address;
      table[1] = s.taken;
      table[2] = s.offset;
      dynamic++;
      break;
    case INTERPRETER:
      if (s.stored != sizeof loader || !within(f, s.offset, s.stored) ||
          memcmp(f->at + s.offset, loader, sizeof loader))
        return false;
      loaders++;
      break;
    case TABLE: /* by which the loader knows how far the file was moved */
      if (s.address != EHDR || s.offset != EHDR)
        return false;
      tables++;
      break;
    case STACK:
      if (s.flags & PT_RUNS)
        return false;
      stacks++;
      break;
    case PROTECTED:
      x->protected_at = s.address;
      x->protected_bytes = s.taken;
      protected++;
      break;
    case NOTE:
    case UNWINDING:
    case PROPERTY:
      break;
    default: /* storage of threads is one */
      return false;
    }
  }
  return x->code && dynamic == 1 && stacks == 1 && protected <= 1 &&
         (program ? tables == 1 && loaders == 1 && protected == 1
                  : tables <= 1 && !loaders) &&
         (!protected || lies_in(x->data, x->protected_at, x->protected_bytes));
}
static bool dynamic(Loaded *x, bool program, const uint64_t table[3]) {
  uint64_t at, needed[MOST_TABLE], most = table[1] / DYNAMIC_ENTRY;
  unsigned libraries = 0;
  if (!lies_in(x->data, table[0], table[1]) ||
      !found(x, table[0], table[1], &at) || at != table[2])
    return false;
  for (;; at += DYNAMIC_ENTRY) {
    if (!most--)
      return false;
    const uint64_t tag = get(&x->f, at, 8), value = get(&x->f, at + 8, 8);
    if (!tag)
      break;
    unsigned k = 0;
    while (k < ENTRIES && entries[k].tag != tag)
      k++;
    if (k == ENTRIES || !(program ? entries[k].program : entries[k].library))
      return false;
    if (k == D_NEEDED) {
      if (libraries == MOST_TABLE)
        return false;
      needed[libraries++] = value;
      continue;
    }
    if (x->has[k])
      return false;
    x->has[k] = true;
    x->value[k] = value;
  }
  const uint64_t *v = x->value;
  /* Every pointer is filled in before the program starts, so that all of them
     can be protected. */
  if (!x->has[D_STRINGS] || !x->has[D_STRING_BYTES] || !x->has[D_SYMBOLS] ||
      v[D_SYMBOL_BYTES] != SYM || v[D_FLAGS] & ~(uint64_t)FLAG_NOW ||
      v[D_MORE_FLAGS] & ~(uint64_t)(MORE_NOW | (program ? MORE_MOVES : 0)) ||
      (program && !(v[D_FLAGS] & FLAG_NOW) && !(v[D_MORE_FLAGS] & MORE_NOW)))
    return false;
  for (unsigned k = 0; k < libraries; k++) {
    const char *name = needed[k] < v[D_STRING_BYTES]
                           ? text_at(x, v[D_STRINGS] + needed[k],
                                     v[D_STRING_BYTES] - needed[k])
                           : NULL;
    if (!name || !permitted(name, &x->c_library))
      return false;
  }
  return x->c_library == program;
}
static bool load(Loaded *x, const unsigned char *bytes, size_t size,
                 bool program) {
  uint64_t table[3] = {0};
  *x = (Loaded){.f = {bytes, size}};
  return elf_header(&x->f, SHARED) && segments(x, program, table) &&
         dynamic(x, program, table);
}
/* Every change that the loader makes is of a pointer, in the segment that is
   writable. Of those that touch the 8 bytes at `slot` there has to be one,
   which puts the address of the function with this name there. */
static bool filled_with(const Loaded *x, uint64_t slot, const char *name) {
  const uint64_t *v = x->value;
  const uint64_t tables[2][2] = {{v[D_RELOCATIONS], v[D_RELOCATION_BYTES]},
                                 {v[D_JUMPS], v[D_JUMP_BYTES]}};
  unsigned fills = 0;
  if ((x->has[D_RELOCATIONS] && v[D_RELOCATION_ENTRY] != RELA) ||
      (x->has[D_JUMPS] && v[D_JUMP_KIND] != 7))
    return false;
  for (unsigned t = 0; t < 2; t++) {
    uint64_t at;
    if (!tables[t][1])
      continue;
    if (tables[t][1] % RELA || !found(x, tables[t][0], tables[t][1], &at))
      return false;
    for (uint64_t k = 0; k < tables[t][1] / RELA; k++) {
      const uint64_t r = at + k * RELA, where = get(&x->f, r, 8);
      const unsigned type = (unsigned)get(&x->f, r + 8, 4);
      if ((type != MOVED && type != POINTER && type != LAZY &&
           type != ADDRESS) ||
          !lies_in(x->data, where, 8))
        return false;
      if (where + 8 <= slot || where >= slot + 8)
        continue;
      uint64_t symbol;
      const uint64_t s = get(&x->f, r + 12, 4);
      if (where != slot || (type != POINTER && type != LAZY) ||
          get(&x->f, r + 16, 8) ||
          !found(x, v[D_SYMBOLS] + s * SYM, SYM, &symbol))
        return false;
      /* One that this file has is not that of the library. */
      const uint64_t is = get(&x->f, symbol, 4);
      const char *said =
          is < v[D_STRING_BYTES]
              ? text_at(x, v[D_STRINGS] + is, v[D_STRING_BYTES] - is)
              : NULL;
      if (!said || strcmp(said, name) || get(&x->f, symbol + 6, 2) ||
          get(&x->f, symbol + 8, 8))
        return false;
      fills++;
    }
  }
  return fills == 1;
}
/* Whether a call at this address of the code goes on to a function of a
   library: a jump through a pointer that is protected once it is filled in. */
static bool jumps_to(const Loaded *x, uint64_t address, const char *name) {
  static const unsigned char branch_target[] = {0xf3, 0x0f, 0x1e, 0xfa};
  uint64_t at;
  if (!lies_in(x->code, address, 10) || !found(x, address, 10, &at))
    return false;
  if (!memcmp(x->f.at + at, branch_target, sizeof branch_target)) {
    at += sizeof branch_target;
    address += sizeof branch_target;
  }
  const uint64_t slot =
      address + 6 + (uint64_t)(int64_t)(int32_t)get(&x->f, at + 2, 4);
  /* What is protected ends with the last page that it has as a whole. */
  const uint64_t end =
      (x->protected_at + x->protected_bytes) & ~(uint64_t)(PAGE - 1);
  return get(&x->f, at, 2) == 0x25ff && slot >= x->protected_at && slot < end &&
         end - slot >= 8 && filled_with(x, slot, name);
}
/* The one function of this name in the symbol table of the linker. */
static bool symbol_of(const File *f, const char *name, uint64_t *address) {
  const uint64_t table = get(f, 40, 8), count = get(f, 60, 2);
  const size_t n = strlen(name) + 1;
  unsigned matches = 0;
  if (get(f, 58, 2) != SHDR || !within(f, table, count * SHDR))
    return false;
  for (unsigned k = 0; k < count; k++) {
    const Section s = elf_section(f, table, k);
    if (s.type != SYMTAB)
      continue;
    if (s.entry != SYM || s.size % SYM || !within(f, s.offset, s.size) ||
        s.link >= count)
      return false;
    const Section names = elf_section(f, table, (unsigned)s.link);
    if (names.type != STRTAB || !within(f, names.offset, names.size))
      return false;
    for (uint64_t j = 1; j < s.size / SYM; j++) {
      const uint64_t at = s.offset + j * SYM, is = get(f, at, 4);
      if (is > names.size || n > names.size - is ||
          memcmp(f->at + names.offset + is, name, n))
        continue;
      if ((get(f, at + 4, 1) & 15) != 2 || !get(f, at + 6, 2))
        return false;
      *address = get(f, at + 8, 8);
      matches++;
    }
  }
  return matches == 1;
}
/* The text of the object at `base`, with each link as it has to be. */
static bool linked(const Loaded *x, const Relocatable *o, uint64_t base) {
  uint64_t code, done = 0;
  if (o->text.size > INT32_MAX || base % 16 ||
      !lies_in(x->code, base, o->text.size) ||
      !found(x, base, o->text.size, &code))
    return false;
  for (uint64_t k = 0; k < o->links.size / RELA; k++) {
    Call c;
    if (!elf_call(o, k, &c) || c.at < done ||
        !elf_same(o, &x->f, code, done, c.at))
      return false;
    done = c.at + 4;
    const uint64_t to =
        base + done + (uint64_t)(int64_t)(int32_t)get(&x->f, code + c.at, 4);
    if (c.external == LINKED_EXTERNALS) {
      if (to != base + c.to)
        return false;
      continue;
    }
    const char *name = elf_outside(c.external);
    uint64_t address;
    if (!name || !lies_in(x->code, to, 1) ||
        (to >= base && to - base < o->text.size))
      return false;
    if (is_external_netx(c.external)
            ? !symbol_of(&x->f, name, &address) || address != to
            : !jumps_to(x, to, name))
      return false;
  }
  return elf_same(o, &x->f, code, done, o->text.size);
}
bool witness_linked_image(const unsigned char *object, size_t object_size,
                          const unsigned char *bytes, size_t size) {
  Relocatable o;
  Loaded x;
  uint64_t begin;
  if (!elf_open(&o, object, object_size) || !o.undefined ||
      !elf_start(&o, &begin) || !load(&x, bytes, size, true))
    return false;
  const uint64_t entry = get(&x.f, 24, 8);
  return entry >= begin && linked(&x, &o, entry - begin);
}
/* The hash that the table of a library is made with. */
static uint32_t hashed(const char *name) {
  uint32_t h = 0;
  for (; *name; name++) {
    h = (h << 4) + (unsigned char)*name;
    const uint32_t high = h & 0xf0000000;
    h ^= high >> 24;
    h &= ~high;
  }
  return h;
}
/* The global symbols of the object are those of the library: as many, and each
   is found by its name, at its place in the code. `base` is where that code is,
   as the first one says. */
static bool offers(const Loaded *x, const Relocatable *o, uint64_t *base) {
  const File *f = &x->f;
  const uint64_t *v = x->value, all = o->symbols.size / SYM;
  uint64_t table, symbols;
  if (!x->has[D_HASH] || o->symbols.info >= all ||
      !found(x, v[D_HASH], 8, &table))
    return false;
  const uint64_t globals = all - o->symbols.info, buckets = get(f, table, 4),
                 count = get(f, table + 4, 4);
  if (!buckets || count != globals + 1 || buckets > 2 * count + 16 ||
      !found(x, v[D_HASH], 4 * (2 + buckets + count), &table) ||
      !found(x, v[D_SYMBOLS], count * SYM, &symbols))
    return false;
  for (uint64_t k = 0; k < globals; k++) {
    const uint64_t own = o->symbols.offset + (o->symbols.info + k) * SYM,
                   is = get(&o->f, own, 4);
    if (is >= o->strings.size || !memchr(o->f.at + o->strings.offset + is, 0,
                                         (size_t)(o->strings.size - is)))
      return false;
    const char *name = (const char *)o->f.at + o->strings.offset + is;
    uint64_t at = get(f, table + 8 + 4 * (hashed(name) % buckets), 4),
             left = count;
    const char *said = NULL;
    for (; at && left--; at = get(f, table + 8 + 4 * (buckets + at), 4)) {
      if (at >= count)
        return false;
      const uint64_t n = get(f, symbols + at * SYM, 4);
      said = n < v[D_STRING_BYTES]
                 ? text_at(x, v[D_STRINGS] + n, v[D_STRING_BYTES] - n)
                 : NULL;
      if (said && !strcmp(said, name))
        break;
      said = NULL;
    }
    if (!said)
      return false;
    const uint64_t s = symbols + at * SYM, address = get(f, s + 8, 8),
                   place = get(&o->f, own + 8, 8);
    if (get(f, s + 4, 2) != 0x12 || !get(f, s + 6, 2) ||
        get(f, s + 6, 2) >= 0xff00 || address < place ||
        (k ? *base != address - place : (*base = address - place, false)))
      return false;
  }
  return true;
}
bool witness_elf_shared(const unsigned char *object, size_t object_size,
                        const unsigned char *bytes, size_t size,
                        const char *name) {
  Relocatable o;
  Loaded x;
  uint64_t base = 0;
  if (!elf_open(&o, object, object_size) || o.undefined ||
      !load(&x, bytes, size, false) || !x.has[D_NAME] || get(&x.f, 24, 8))
    return false;
  const uint64_t *v = x.value;
  const char *said =
      v[D_NAME] < v[D_STRING_BYTES]
          ? text_at(&x, v[D_STRINGS] + v[D_NAME], v[D_STRING_BYTES] - v[D_NAME])
          : NULL;
  if (!said || strcmp(said, name) || !offers(&x, &o, &base) ||
      !linked(&x, &o, base))
    return false;
  /* What runs is that text and nothing that it does not lead to. */
  uint64_t at = x.code->offset + o.text.size;
  const uint64_t end = x.code->offset + x.code->stored;
  if (base != x.code->address || end - at >= PAGE)
    return false;
  for (; at < end; at++)
    if (x.f.at[at] != 0xcc)
      return false;
  return true;
}
