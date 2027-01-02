#ifndef ELF_H
#define ELF_H
/* What object.c and linked.c read of ELF files: bytes that nobody vouches for,
   and the relocatable object that the witness accepted. */
#include "backend/check/check.h"
enum {
  EHDR = 64,
  SHDR = 64,
  PHDR = 56,
  RELA = 24,
  SYM = 24,
  SEGMENTS = 16,
  RELOCATABLE = 1,
  EXECUTABLE = 2,
  SHARED = 3
};
enum { PROGBITS = 1, SYMTAB = 2, STRTAB = 3, RELOCATIONS = 4 };
enum { PT_RUNS = 1, PT_WRITES = 2, PT_READ = 4 };
typedef struct {
  const unsigned char *at;
  size_t n;
} File;
static inline uint64_t get(const File *f, uint64_t at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)f->at[at + k] << (8 * k);
  return v;
}
/* Whether `n` bytes from `at` lie in the file. */
static inline bool within(const File *f, uint64_t at, uint64_t n) {
  return at <= f->n && n <= f->n - at;
}
typedef struct {
  uint64_t name, type, flags, address, offset, size, link, info, align, entry;
} Section;
/* The parts of the object that matter, found and bounded. */
typedef struct {
  File f;
  Section text, links, symbols, strings;
  uint32_t text_index;
  uint32_t undefined;                  /* the symbols at the end */
  uint32_t external[LINKED_EXTERNALS]; /* and which function each one is */
} Relocatable;
/* Where a link leads: into the text, or to a function outside of it. */
typedef struct {
  uint64_t at, to;
  uint32_t external; /* LINKED_EXTERNALS for one into the text */
} Call;
/* object.c */
bool elf_header(const File *, unsigned type);
Section elf_section(const File *, uint64_t table, unsigned k);
bool elf_open(Relocatable *, const unsigned char *bytes, size_t size);
/* Where the one global symbol that is defined lies, the entry of a program. */
bool elf_start(const Relocatable *, uint64_t *value);
/* All but the last `undefined` symbols are functions, the last `globals` of
   them global. `value` is where the last one lies. */
bool elf_symbols(const Relocatable *, uint32_t globals, uint64_t *value);
bool elf_symbol(const Relocatable *, uint64_t k, uint64_t *value);
bool elf_call(const Relocatable *, uint64_t k, Call *);
/* The bytes from `from` to `to` of the text are at `base` of the file. */
bool elf_same(const Relocatable *, const File *image, uint64_t base,
              uint64_t from, uint64_t to);
/* The name of a function outside the text. NULL for one of macOS alone. */
const char *elf_outside(uint32_t external);
#endif
