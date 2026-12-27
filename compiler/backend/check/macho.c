/* The files around the code on macOS: the relocatable object, and the
   executable that the linker of the system made of it. Both are read as hostile
   bytes, with every offset checked, by a reader that shares nothing with the
   writer. An object has one form only, so every byte of it is compared. An
   executable is of the linker's making, so what is allowed in one is listed
   here, and everything else is refused. */
#include "backend/check/check.h"
#include <string.h>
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
static bool empty(const File *f, uint64_t at, uint64_t end) {
  for (; at < end; at++)
    if (f->at[at])
      return false;
  return true;
}
/* A name that fills 16 bytes with nothing behind it. */
static bool called(const File *f, uint64_t at, const char *want) {
  const size_t n = strlen(want);
  return !memcmp(f->at + at, want, n) && empty(f, at + n, at + 16);
}
/* A field and what it has to be. */
typedef struct {
  uint32_t at, bytes;
  uint64_t is;
} Field;
static bool fields(const File *f, uint64_t base, const Field *list, size_t n) {
  for (size_t k = 0; k < n; k++)
    if (get(f, base + list[k].at, list[k].bytes) != list[k].is)
      return false;
  return true;
}
#define FIELDS(f, base, ...)                                                   \
  fields(f, base, (const Field[]){__VA_ARGS__},                                \
         sizeof((const Field[]){__VA_ARGS__}) / sizeof(Field))
enum { HEADER = 32, SEGMENT = 72, SECTION = 80, RELOCATION = 8, SYMBOL = 16 };
enum { INSTRUCTIONS = 0x400 }; /* and the highest bit: nothing but them */
#define ONLY_CODE (UINT64_C(0x80000000) | INSTRUCTIONS)
#define LEAST_SYSTEM (UINT64_C(13) << 16) /* macOS 13 */
/* What each function of the system is called in libSystem. */
static const char *function_name(uint32_t external) {
  switch (external) {
  case EXTERNAL_READ:
    return "_read";
  case EXTERNAL_WRITE:
    return "_write";
  case EXTERNAL_CLOSE:
    return "_close";
  case EXTERNAL_EXIT:
    return "__exit";
  case EXTERNAL_ERRNO:
    return "___error";
  case EXTERNAL_SIGACTION:
    return "_sigaction";
  case EXTERNAL_MMAP:
    return "_mmap";
  case EXTERNAL_MUNMAP:
    return "_munmap";
  case EXTERNAL_OPENAT:
    return "_openat";
  case EXTERNAL_FSTAT:
    return "_fstat$INODE64";
  case EXTERNAL_CLOCK:
    return "_clock_gettime";
  case EXTERNAL_FCNTL:
    return "_fcntl";
  case EXTERNAL_SOCKET:
    return "_socket";
  case EXTERNAL_ACCEPT:
    return "_accept";
  case EXTERNAL_SETSOCKOPT:
    return "_setsockopt";
  case EXTERNAL_BIND:
    return "_bind";
  case EXTERNAL_LISTEN:
    return "_listen";
  case EXTERNAL_GETSOCKNAME:
    return "_getsockname";
  case EXTERNAL_CONNECT:
    return "_connect";
  case EXTERNAL_POLL:
    return "_poll";
  case EXTERNAL_GETSOCKOPT:
    return "_getsockopt";
  case EXTERNAL_KQUEUE:
    return "_kqueue";
  case EXTERNAL_KEVENT:
    return "_kevent";
  default:
    return NULL;
  }
}

/* The object. */
typedef struct {
  File f;
  uint64_t text, size, links, symbols, strings;
  uint32_t nlinks, defined, undefined;
  uint32_t external[EXTERNALS]; /* by undefined symbol */
} Relocatable;
/* The k-th relocation: a call of an undefined symbol, whose field in the text
   is still 0. */
static bool relocation(const Relocatable *o, uint32_t k, uint32_t *at,
                       uint32_t *external) {
  const uint64_t r = o->links + (uint64_t)k * RELOCATION,
                 what = get(&o->f, r + 4, 4);
  const uint32_t symbol = (uint32_t)what & 0xffffff;
  *at = (uint32_t)get(&o->f, r, 4);
  /* By the distance of 4 bytes, to a symbol, and as a branch. */
  if (what >> 24 != 0x2d || symbol < o->defined ||
      symbol - o->defined >= o->undefined || o->size < 4 || *at > o->size - 4 ||
      get(&o->f, o->text + *at, 4))
    return false;
  *external = o->external[symbol - o->defined];
  return true;
}
/* The end of a string that begins at `at` and ends within the file. */
static bool string(const File *f, uint64_t at, uint64_t *end) {
  while (at < f->n && f->at[at])
    at++;
  *end = at + 1;
  return at < f->n;
}
static bool open_object(Relocatable *o, const unsigned char *bytes,
                        size_t size) {
  enum { COMMANDS = SEGMENT + SECTION + 24 + 24 + 80, TEXT = 320 };
  _Static_assert((HEADER + COMMANDS + 15) / 16 * 16 == TEXT, "aligned");
  *o = (Relocatable){.f = {bytes, size}, .text = TEXT};
  const File *f = &o->f;
  if (size < TEXT || size > UINT32_MAX)
    return false;
  const uint64_t part = HEADER + SEGMENT, version = part + SECTION,
                 symtab = version + 24, dysymtab = symtab + 24;
  o->size = get(f, HEADER + 32, 8);
  if (!within(f, TEXT, o->size))
    return false;
  o->nlinks = (uint32_t)get(f, part + 60, 4);
  o->defined = (uint32_t)get(f, dysymtab + 20, 4);
  o->undefined = (uint32_t)get(f, dysymtab + 28, 4);
  if (o->nlinks > o->size || o->defined > FUNCS || !o->defined ||
      o->undefined > EXTERNALS)
    return false;
  /* Where everything is follows from how much there is. */
  const uint64_t count = o->defined + o->undefined, end = TEXT + o->size;
  o->links = (end + 15) / 16 * 16;
  o->symbols = o->links + (uint64_t)o->nlinks * RELOCATION;
  o->strings = o->symbols + count * SYMBOL;
  if (o->strings >= size || !empty(f, HEADER + COMMANDS, TEXT) ||
      !empty(f, end, o->links))
    return false;
  if (!FIELDS(f, 0, {0, 4, 0xfeedfacf}, {4, 4, 0x01000007}, {8, 4, 3},
              {12, 4, 1}, {16, 4, 4}, {20, 4, COMMANDS}, {24, 8, 0}) ||
      !called(f, HEADER + 8, "") ||
      !FIELDS(f, HEADER, {0, 4, 0x19}, {4, 4, SEGMENT + SECTION}, {24, 8, 0},
              {40, 8, TEXT}, {48, 8, o->size}, {56, 4, 7}, {60, 4, 7},
              {64, 4, 1}, {68, 4, 0}) ||
      !called(f, part, "__text") || !called(f, part + 16, "__TEXT") ||
      !FIELDS(f, part, {32, 8, 0}, {40, 8, o->size}, {48, 4, TEXT}, {52, 4, 4},
              {56, 4, o->nlinks ? o->links : 0}, {64, 4, ONLY_CODE}, {68, 8, 0},
              {76, 4, 0}) ||
      !FIELDS(f, version, {0, 4, 0x32}, {4, 4, 24}, {8, 4, 1},
              {12, 4, LEAST_SYSTEM}, {16, 4, LEAST_SYSTEM}, {20, 4, 0}) ||
      !FIELDS(f, symtab, {0, 4, 2}, {4, 4, 24}, {8, 4, o->symbols},
              {12, 4, count}, {16, 4, o->strings},
              {20, 4, size - o->strings}) ||
      !FIELDS(f, dysymtab, {0, 4, 0xb}, {4, 4, 80}, {8, 8, 0}, {16, 4, 0},
              {24, 4, o->defined}) ||
      !empty(f, dysymtab + 32, dysymtab + 80))
    return false;
  /* The names follow one another, behind an empty one, in the order of their
     symbols and to the end of the file. */
  uint64_t name = o->strings + 1;
  if (bytes[o->strings])
    return false;
  for (uint32_t k = 0; k < count; k++) {
    const uint64_t s = o->symbols + (uint64_t)k * SYMBOL;
    const bool here = k < o->defined;
    uint64_t past;
    if (get(f, s, 4) != name - o->strings || !string(f, name, &past) ||
        get(f, s + 4, 4) != (here ? 0x010fu : 0x0001u) ||
        (here ? get(f, s + 8, 8) >= o->size : get(f, s + 8, 8) != 0))
      return false;
    if (!here) { /* each function once, by increasing number */
      const uint32_t j = k - o->defined;
      uint32_t e = j ? o->external[j - 1] + 1 : 0;
      while (e < EXTERNALS &&
             strcmp(function_name(e), (const char *)bytes + name))
        e++;
      if (e == EXTERNALS)
        return false;
      o->external[j] = e;
    }
    name = past;
  }
  if (name != size)
    return false;
  uint32_t at, external, past = 0;
  for (uint32_t k = 0; k < o->nlinks; k++) {
    if (!relocation(o, k, &at, &external) || at < past)
      return false;
    past = at + 4;
  }
  return true;
}
static bool symbol_is(const Relocatable *o, uint32_t k, uint32_t value,
                      const char *stem, const unsigned char *name, size_t n) {
  const uint64_t s = o->symbols + (uint64_t)k * SYMBOL,
                 at = o->strings + get(&o->f, s, 4);
  const size_t m = strlen(stem);
  return get(&o->f, s + 8, 8) == value && within(&o->f, at, m + n + 1) &&
         !memcmp(o->f.at + at, stem, m) &&
         (!n || !memcmp(o->f.at + at + m, name, n)) && !o->f.at[at + m + n];
}
bool witness_macho(const Text *t, const unsigned char *bytes, size_t size) {
  Relocatable o;
  uint32_t routine[ROUTINES];
  if (t->system != OS_MACOS || !open_object(&o, bytes, size) ||
      o.size != t->size || !witness_runtime(t, routine))
    return false;
  if (t->nexported) {
    if (o.defined != t->nexported || !witness_exports(t))
      return false;
    for (uint32_t k = 0; k < t->nexported; k++) {
      const Span name = t->p->f[t->exported[k]].name;
      if (!symbol_is(&o, k, t->start[t->nf + k], "_ery_",
                     t->source + name.start, name.end - name.start))
        return false;
    }
  } else if (o.defined != 1 || !symbol_is(&o, 0, t->entry, "_main", NULL, 0))
    return false;
  /* All bytes are those of the text but the distances of its links. One within
     the text is complete, and one to the system has the next relocation. */
  uint32_t done = 0, taken = 0;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    uint32_t to, at, external;
    if (l->at < done || t->size < 4 || l->at > t->size - 4 ||
        memcmp(bytes + o.text + done, t->text + done, l->at - done))
      return false;
    done = l->at + 4;
    if (witness_target(t, routine, l->target, &to)) {
      if (get(&o.f, o.text + l->at, 4) != (uint32_t)(to - done))
        return false;
    } else if (taken == o.nlinks || !relocation(&o, taken++, &at, &external) ||
               at != l->at || l->target != LINK_EXTERNAL(external))
      return false;
  }
  return taken == o.nlinks &&
         !memcmp(bytes + o.text + done, t->text + done, t->size - done);
}

/* The executable. */
enum { PAGE = 4096, STUB = 6, POINTER = 8 };
#define BASE (UINT64_C(1) << 32)
/* The commands that one may have, each once but for the segments. The others
   that there are load, run or permit something. */
typedef enum {
  FIXUPS,
  EXPORTS,
  SYMBOLS,
  MORE_SYMBOLS,
  LOADER,
  IDENTITY,
  VERSION,
  SOURCE,
  START,
  LIBRARY,
  STARTS,
  DATA,
  COMMANDS
} Command;
static const uint32_t command[COMMANDS] = {
    [FIXUPS] = 0x80000034, [EXPORTS] = 0x80000033, [SYMBOLS] = 2,
    [MORE_SYMBOLS] = 0xb,  [LOADER] = 0xe,         [IDENTITY] = 0x1b,
    [VERSION] = 0x32,      [SOURCE] = 0x2a,        [START] = 0x80000028,
    [LIBRARY] = 0xc,       [STARTS] = 0x26,        [DATA] = 0x29};
enum { ZERO, CODE, POINTERS, LINKING, SEGMENTS };
typedef struct {
  File f;
  uint64_t command[COMMANDS]; /* where each is, 0 without it */
  uint32_t length[COMMANDS];
  uint64_t segment[SEGMENTS];
  uint64_t end; /* of the commands */
} Executable;
static bool open_executable(Executable *x, const unsigned char *bytes,
                            size_t size) {
  enum { MOST = 32 };
  *x = (Executable){.f = {bytes, size}};
  const File *f = &x->f;
  /* It has no undefined symbol, is for the dynamic loader, names the library
     of each symbol and can be moved. It allows neither a stack nor a heap that
     runs. */
  if (size < HEADER || size > UINT32_MAX ||
      !FIELDS(f, 0, {0, 4, 0xfeedfacf}, {4, 4, 0x01000007}, {8, 4, 3},
              {12, 4, 2}, {24, 4, 0x200085}, {28, 4, 0}))
    return false;
  const uint64_t count = get(f, 16, 4), end = HEADER + get(f, 20, 4);
  uint64_t at = HEADER;
  unsigned segments = 0;
  if (count > MOST || end > size)
    return false;
  for (uint64_t k = 0; k < count; k++) {
    if (end - at < 8)
      return false;
    const uint64_t what = get(f, at, 4), length = get(f, at + 4, 4);
    if (length < 16 || length % 8 || length > end - at)
      return false;
    if (what == 0x19) {
      if (segments == SEGMENTS || length < SEGMENT ||
          length != SEGMENT + SECTION * get(f, at + 64, 4))
        return false;
      x->segment[segments++] = at;
    } else {
      unsigned j = 0;
      while (j < COMMANDS && command[j] != what)
        j++;
      if (j == COMMANDS || x->command[j])
        return false;
      x->command[j] = at;
      x->length[j] = (uint32_t)length;
    }
    at += length;
  }
  x->end = end;
  return at == end && segments == SEGMENTS && x->command[FIXUPS] &&
         x->command[LOADER] && x->command[VERSION] && x->command[START] &&
         x->command[LIBRARY];
}
/* A string behind the fixed part of a command, with nothing after it. */
static bool path(const Executable *x, Command c, uint32_t from,
                 const char *want) {
  const uint64_t at = x->command[c];
  const size_t n = strlen(want);
  return x->length[c] > from + n && get(&x->f, at + 8, 4) == from &&
         !memcmp(x->f.at + at + from, want, n) &&
         empty(&x->f, at + from + n, at + x->length[c]);
}
/* A part of the file that a command names lies in the last segment, which
   nothing runs or writes. */
static bool linking(const Executable *x, uint64_t at, uint64_t n) {
  const uint64_t from = get(&x->f, x->segment[LINKING] + 40, 8);
  return at >= from && within(&x->f, at, n);
}
/* The four segments lie one behind the other, in memory and in the file, on
   whole pages, and none can be written and run. */
static bool segments(const Executable *x) {
  static const struct {
    const char *name;
    uint32_t sections, may, flags; /* 1 read, 2 write, 4 run */
  } want[SEGMENTS] = {{"__PAGEZERO", 0, 0, 0},
                      {"__TEXT", 2, 5, 0},
                      {"__DATA_CONST", 1, 3, 0x10}, /* read only once bound */
                      {"__LINKEDIT", 0, 1, 0}};
  const File *f = &x->f;
  uint64_t address = 0, offset = 0;
  for (unsigned k = 0; k < SEGMENTS; k++) {
    const uint64_t s = x->segment[k], bytes = get(f, s + 32, 8),
                   stored = get(f, s + 48, 8);
    if (!called(f, s + 8, want[k].name) ||
        !FIELDS(f, s, {24, 8, address}, {40, 8, offset}, {56, 4, want[k].may},
                {60, 4, want[k].may}, {64, 4, want[k].sections},
                {68, 4, want[k].flags}) ||
        bytes % PAGE || !bytes || bytes > BASE)
      return false;
    if (k == ZERO      ? bytes != BASE || stored
        : k == LINKING ? stored > bytes || bytes - stored >= PAGE || !stored
                       : stored != bytes)
      return false;
    if (!within(f, offset, stored))
      return false;
    address += bytes;
    offset += stored;
  }
  return offset == f->n;
}
/* A section of a segment: where it starts in the file, and how long it is. */
typedef struct {
  uint64_t at, size;
} Extent;
static bool section(const Executable *x, unsigned segment, unsigned k,
                    const char *name, uint64_t kind, uint32_t align,
                    uint32_t each, Extent *p) {
  const File *f = &x->f;
  const uint64_t s = x->segment[segment], c = s + SEGMENT + k * SECTION,
                 address = get(f, c + 32, 8), from = get(f, s + 24, 8),
                 taken = get(f, s + 32, 8);
  *p = (Extent){get(f, c + 48, 4), get(f, c + 40, 8)};
  return called(f, c, name) && !memcmp(f->at + c + 16, f->at + s + 8, 16) &&
         address >= from && address - from <= taken &&
         p->size <= taken - (address - from) &&
         p->at == get(f, s + 40, 8) + (address - from) &&
         FIELDS(f, c, {52, 4, align}, {56, 8, 0}, {64, 4, kind}, {72, 4, each},
                {76, 4, 0});
}
/* The pointers to functions of the system, and what the loader makes of them.
   Each is bound to a name in the first library, and there are no others in the
   file that it changes. `import` gets where the name of each begins. */
static bool bound(const Executable *x, Extent pointers,
                  uint64_t import[EXTERNALS], uint32_t *count) {
  const File *f = &x->f;
  const uint64_t c = x->command[FIXUPS], at = get(f, c + 8, 4),
                 n = get(f, c + 12, 4), s = x->segment[POINTERS],
                 from = get(f, s + 40, 8), pages = get(f, s + 32, 8) / PAGE;
  *count = (uint32_t)(pointers.size / POINTER);
  if (x->length[FIXUPS] != 16 || !linking(x, at, n) || n < 28 ||
      pointers.size % POINTER || !*count || *count > EXTERNALS ||
      pointers.at % POINTER || (pointers.at - from) / PAGE ||
      pointers.at - from + pointers.size > PAGE)
    return false;
  const uint64_t starts = get(f, at + 4, 4), imports = get(f, at + 8, 4),
                 names = get(f, at + 12, 4);
  enum { FIRST = 28, IMAGE = 4 + 4 * SEGMENTS, CHAIN = 22 };
  if (!FIELDS(f, at, {0, 4, 0}, {16, 4, *count}, {20, 4, 1}, {24, 4, 0}) ||
      starts < FIRST || starts > n || n - starts < IMAGE || imports > n ||
      n - imports < 4 * (uint64_t)*count || names >= n ||
      !empty(f, at + FIRST, at + starts) || f->at[at + names])
    return false;
  /* Only the segment of the pointers has a chain, on its first page. */
  const uint64_t image = at + starts,
                 chain = get(f, image + 4 + 4 * POINTERS, 4);
  if (!FIELDS(f, image, {0, 4, SEGMENTS}, {4 + 4 * ZERO, 4, 0},
              {4 + 4 * CODE, 4, 0}, {4 + 4 * LINKING, 4, 0}) ||
      chain < IMAGE || chain > n - starts ||
      n - starts - chain < CHAIN + 2 * pages ||
      !empty(f, image + IMAGE, image + chain))
    return false;
  const uint64_t g = image + chain, form = get(f, g + 6, 2);
  if (!FIELDS(f, g, {0, 4, CHAIN + 2 * pages}, {4, 2, PAGE},
              {8, 8, get(f, s + 24, 8) - BASE}, {16, 4, 0}, {20, 2, pages},
              {22, 2, pointers.at - from}) ||
      (form != 2 && form != 6))
    return false;
  for (uint64_t k = 1; k < pages; k++)
    if (get(f, g + CHAIN + 2 * k, 2) != 0xffff)
      return false;
  uint64_t last = at + names;
  for (uint32_t k = 0; k < *count; k++) {
    /* A bind of an import without an addend, and the next one 8 bytes on. */
    const uint64_t v = get(f, pointers.at + (uint64_t)k * POINTER, 8),
                   which = v & 0xffffff;
    if (v >> 24 != (UINT64_C(1) << 39 | (k + 1 < *count ? 2u : 0u) << 27) ||
        which >= *count)
      return false;
    const uint64_t is = get(f, at + imports + 4 * which, 4),
                   name = names + (is >> 9);
    uint64_t past;
    /* From the first library, and it has to be there. */
    if ((is & 0x1ff) != 1 || name >= n || !string(f, at + name, &past) ||
        past > at + n)
      return false;
    import[k] = at + name;
    last = past > last ? past : last;
  }
  return empty(f, last, at + n) && empty(f, from, pointers.at) &&
         empty(f, pointers.at + pointers.size, from + pages * PAGE);
}
bool witness_macho_image(const unsigned char *object, size_t object_size,
                         const unsigned char *bytes, size_t size) {
  Relocatable o;
  Executable x;
  Extent text, stubs, pointers;
  uint64_t import[EXTERNALS];
  uint32_t count, done = 0;
  if (!open_object(&o, object, object_size) || o.defined != 1 ||
      !symbol_is(&o, 0, (uint32_t)get(&o.f, o.symbols + 8, 8), "_main", NULL,
                 0) ||
      !open_executable(&x, bytes, size) || !segments(&x) ||
      !section(&x, CODE, 0, "__text", ONLY_CODE, 4, 0, &text) ||
      get(&x.f, x.segment[CODE] + SEGMENT + 68, 4) ||
      !section(&x, CODE, 1, "__stubs", ONLY_CODE | 8, 1, STUB, &stubs) ||
      !section(&x, POINTERS, 0, "__got", 6, 3, 0, &pointers) ||
      !bound(&x, pointers, import, &count))
    return false;
  const File *f = &x.f;
  const uint64_t version = x.command[VERSION], start = x.command[START],
                 more = x.length[VERSION] - 24;
  /* The loader and the one library, the oldest system that the object is for,
     and the entry on a stack of the usual size. */
  if (!path(&x, LOADER, 12, "/usr/lib/dyld") || x.length[LIBRARY] < 24 ||
      !path(&x, LIBRARY, 24, "/usr/lib/libSystem.B.dylib") ||
      x.length[VERSION] < 24 || more != 8 * get(f, version + 20, 4) ||
      !FIELDS(f, version, {8, 4, 1}, {12, 4, LEAST_SYSTEM}) ||
      x.length[START] != 24 ||
      !FIELDS(f, start, {8, 8, text.at + get(&o.f, o.symbols + 8, 8)},
              {16, 8, 0}))
    return false;
  /* What says something about the file and not to the loader of it. */
  for (unsigned k = 0; k < COMMANDS; k++)
    if ((k == EXPORTS || k == STARTS || k == DATA) && x.command[k] &&
        (x.length[k] != 16 || !linking(&x, get(f, x.command[k] + 8, 4),
                                       get(f, x.command[k] + 12, 4))))
      return false;
  if (x.command[SYMBOLS] &&
      (x.length[SYMBOLS] != 24 ||
       !linking(&x, get(f, x.command[SYMBOLS] + 8, 4),
                SYMBOL * get(f, x.command[SYMBOLS] + 12, 4)) ||
       !linking(&x, get(f, x.command[SYMBOLS] + 16, 4),
                get(f, x.command[SYMBOLS] + 20, 4))))
    return false;
  /* The segment that runs has the commands, the text, a jump for each pointer
     and nothing else. */
  if (text.size != o.size || text.at < x.end || text.at % 16 ||
      stubs.at < text.at + text.size || stubs.size != (uint64_t)count * STUB ||
      !empty(f, x.end, text.at) || !empty(f, text.at + text.size, stubs.at) ||
      !empty(f, stubs.at + stubs.size, get(f, x.segment[CODE] + 48, 8)))
    return false;
  /* Offsets in the file and addresses differ by the same in both segments. */
  uint32_t pointer[EXTERNALS];
  for (uint32_t k = 0; k < count; k++) {
    const uint64_t at = stubs.at + (uint64_t)k * STUB,
                   to = (at + STUB + get(f, at + 2, 4)) & UINT32_MAX;
    if (get(f, at, 2) != 0x25ff || to < pointers.at ||
        to - pointers.at >= pointers.size || (to - pointers.at) % POINTER)
      return false;
    pointer[k] = (uint32_t)(to - pointers.at) / POINTER;
  }
  for (uint32_t k = 0; k < o.nlinks; k++) {
    uint32_t at, external;
    if (!relocation(&o, k, &at, &external) ||
        memcmp(object + o.text + done, bytes + text.at + done, at - done))
      return false;
    done = at + 4;
    const uint64_t to = (text.at + done + get(f, text.at + at, 4)) & UINT32_MAX;
    if (to < stubs.at || to - stubs.at >= stubs.size ||
        (to - stubs.at) % STUB ||
        strcmp((const char *)bytes + import[pointer[(to - stubs.at) / STUB]],
               function_name(external)))
      return false;
  }
  return !memcmp(object + o.text + done, bytes + text.at + done, o.size - done);
}
