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
  case EXTERNAL_NETX_BIND:
    return "_ery_netx_bind";
  case EXTERNAL_NETX_CONNECT:
    return "_ery_netx_connect";
  case EXTERNAL_NETX_ACCEPT:
    return "_ery_netx_accept";
  case EXTERNAL_NETX_RECV:
    return "_ery_netx_recv";
  case EXTERNAL_NETX_SEND:
    return "_ery_netx_send";
  case EXTERNAL_NETX_WAIT:
    return "_ery_netx_wait";
  case EXTERNAL_NETX_CTL:
    return "_ery_netx_ctl";
  case EXTERNAL_NETX_TLS_CONFIG:
    return "_ery_netx_tls_config";
  case EXTERNAL_NETX_RESOLVE:
    return "_ery_netx_resolve";
  default:
    return NULL;
  }
}

/* The object. */
typedef struct {
  File f;
  uint64_t text, size, links, symbols, strings;
  uint32_t nlinks, local, defined, undefined;
  bool arm64;                   /* and not x86-64 */
  uint32_t external[EXTERNALS]; /* by undefined symbol */
} Relocatable;
/* A call that a link completes: on x86-64 the distance that follows its first
   byte, and on ARM64 the whole instruction with a distance of 0. */
static uint32_t open_call(const Relocatable *o) {
  return o->arm64 ? 0x94000000 : 0;
}
/* Where the call at `at` in a text leads, counted from the same place. */
static uint32_t leads(const Relocatable *o, uint32_t at, uint32_t field,
                      bool *call) {
  *call = !o->arm64 || field >> 26 == 0x25;
  if (!o->arm64)
    return at + 4 + field;
  const uint32_t words = field & 0x3ffffff;
  return at + 4 * (words | (words >> 25 ? 0xfc000000 : 0));
}
/* The k-th relocation: a call of an undefined symbol, whose field in the text
   is still open. */
static bool relocation(const Relocatable *o, uint32_t k, uint32_t *at,
                       uint32_t *external) {
  const uint64_t r = o->links + (uint64_t)k * RELOCATION,
                 what = get(&o->f, r + 4, 4);
  const uint32_t symbol = (uint32_t)what & 0xffffff;
  *at = (uint32_t)get(&o->f, r, 4);
  /* By the distance of 4 bytes, to a symbol, and as a branch. */
  if (what >> 24 != 0x2d || symbol < o->local + o->defined ||
      symbol - o->local - o->defined >= o->undefined || o->size < 4 ||
      *at > o->size - 4 || (o->arm64 && *at % 4) ||
      get(&o->f, o->text + *at, 4) != open_call(o))
    return false;
  *external = o->external[symbol - o->local - o->defined];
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
  o->arm64 = get(f, 4, 4) == 0x0100000c;
  const uint64_t part = HEADER + SEGMENT, version = part + SECTION,
                 symtab = version + 24, dysymtab = symtab + 24;
  o->size = get(f, HEADER + 32, 8);
  if (!within(f, TEXT, o->size))
    return false;
  o->nlinks = (uint32_t)get(f, part + 60, 4);
  o->local = (uint32_t)get(f, dysymtab + 12, 4);
  o->defined = (uint32_t)get(f, dysymtab + 20, 4);
  o->undefined = (uint32_t)get(f, dysymtab + 28, 4);
  if (o->nlinks > o->size || o->local > PROGRAM_FUNCS + ROUTINES ||
      o->defined > FUNCS || !o->defined || o->undefined > EXTERNALS)
    return false;
  /* Where everything is follows from how much there is. */
  const uint64_t count = (uint64_t)o->local + o->defined + o->undefined,
                 end = TEXT + o->size;
  o->links = (end + 15) / 16 * 16;
  o->symbols = o->links + (uint64_t)o->nlinks * RELOCATION;
  o->strings = o->symbols + count * SYMBOL;
  if (o->strings >= size || !empty(f, HEADER + COMMANDS, TEXT) ||
      !empty(f, end, o->links))
    return false;
  if (!FIELDS(f, 0, {0, 4, 0xfeedfacf},
              {4, 4, o->arm64 ? 0x0100000c : 0x01000007},
              {8, 4, o->arm64 ? 0 : 3}, {12, 4, 1}, {16, 4, 4},
              {20, 4, COMMANDS}, {24, 8, 0}) ||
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
      !FIELDS(f, dysymtab, {0, 4, 0xb}, {4, 4, 80}, {8, 4, 0},
              {16, 4, o->local}, {24, 4, o->local + o->defined}) ||
      !empty(f, dysymtab + 32, dysymtab + 80))
    return false;
  /* The names follow one another, behind an empty one, in the order of their
     symbols and to the end of the file. */
  uint64_t name = o->strings + 1;
  if (bytes[o->strings])
    return false;
  for (uint32_t k = 0; k < count; k++) {
    const uint64_t s = o->symbols + (uint64_t)k * SYMBOL;
    const bool here = k < o->local + o->defined;
    uint64_t past;
    if (get(f, s, 4) != name - o->strings || !string(f, name, &past) ||
        get(f, s + 4, 4) != (k < o->local ? 0x010eu
                             : here       ? 0x010fu
                                          : 0x0001u) ||
        (here ? get(f, s + 8, 8) >= o->size : get(f, s + 8, 8) != 0))
      return false;
    if (!here) { /* each function once, by increasing number */
      const uint32_t j = k - o->local - o->defined;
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
/* The names that only a debugger or a profiler sees say where every function
   and then every routine begins, so that no time is counted for another one. */
static bool locals(const Relocatable *o, const Text *t,
                   const uint32_t routine[ROUTINES]) {
  static const char *const names[ROUTINES] = {
      "_ery_trap",        "_ery_enter",    "_ery_leave",    "_ery_alloc",
      "_ery_new",         "_ery_drop",     "_ery_read",     "_ery_write",
      "_ery_error",       "_ery_count",    "_ery_argument", "_ery_read_file",
      "_ery_create_file", "_ery_clock",    "_ery_listen",   "_ery_connect",
      "_ery_wait",        "_ery_readable", "_ery_writable", "_ery_accept",
      "_ery_receive",     "_ery_send",     "_ery_close",    "_ery_return"};
  uint32_t n = 0;
  for (; n < t->nf; n++) {
    unsigned char number[10];
    size_t at = sizeof number;
    uint32_t v = n;
    do
      number[--at] = (unsigned char)('0' + v % 10);
    while (v /= 10);
    if (n >= o->local || !symbol_is(o, n, t->start[n], "_ery_f", number + at,
                                    sizeof number - at))
      return false;
  }
  for (uint32_t k = 0; k < ROUTINES; k++)
    if (routine[k] &&
        (n >= o->local || !symbol_is(o, n++, routine[k], names[k], NULL, 0)))
      return false;
  return n == o->local;
}
bool witness_macho(const Text *t, const unsigned char *bytes, size_t size) {
  Relocatable o;
  uint32_t routine[ROUTINES];
  if (t->system != OS_MACOS || !open_object(&o, bytes, size) ||
      o.arm64 != (t->isa == ISA_AARCH64) || o.size != t->size ||
      !witness_runtime(t, routine) || !locals(&o, t, routine))
    return false;
  if (t->nexported) {
    if (o.defined != t->nexported || !witness_exports(t))
      return false;
    for (uint32_t k = 0; k < t->nexported; k++) {
      const Span name = t->p->f[t->exported[k]].name;
      if (!symbol_is(&o, o.local + k, t->start[t->nf + k], "_ery_",
                     t->source + name.start, name.end - name.start))
        return false;
    }
  } else if (o.defined != 1 ||
             !symbol_is(&o, o.local, t->entry, "_main", NULL, 0))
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
      bool call;
      if (leads(&o, l->at, (uint32_t)get(&o.f, o.text + l->at, 4), &call) !=
              to ||
          !call)
        return false;
    } else if (taken == o.nlinks || !relocation(&o, taken++, &at, &external) ||
               at != l->at || l->target != LINK_EXTERNAL(external))
      return false;
  }
  return taken == o.nlinks &&
         !memcmp(bytes + o.text + done, t->text + done, t->size - done);
}

/* The executable. */
enum { POINTER = 8 };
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
  SIGNATURE, /* which every file for ARM64 has, and none for x86-64 may */
  NAME,      /* that of a dynamic library */
  COMMANDS
} Command;
static const uint32_t command[COMMANDS] = {
    [FIXUPS] = 0x80000034, [EXPORTS] = 0x80000033, [SYMBOLS] = 2,
    [MORE_SYMBOLS] = 0xb,  [LOADER] = 0xe,         [IDENTITY] = 0x1b,
    [VERSION] = 0x32,      [SOURCE] = 0x2a,        [START] = 0x80000028,
    [LIBRARY] = 0xc,       [STARTS] = 0x26,        [DATA] = 0x29,
    [SIGNATURE] = 0x1d, [NAME] = 0xd};
enum { ZERO, CODE, POINTERS, LINKING, SEGMENTS };
typedef struct {
  File f;
  uint64_t command[COMMANDS]; /* where each is, 0 without it */
  uint32_t length[COMMANDS];
  uint64_t segment[SEGMENTS];
  uint64_t end; /* of the commands */
  bool arm64, dylib, calls;
  uint32_t page, stub; /* bytes of a page, and of a jump to the system */
  uint64_t base;       /* where the first byte of the file is loaded */
  unsigned first;      /* the first segment there is: ZERO or CODE */
} Executable;
static bool open_executable(Executable *x, bool arm64, bool dylib, bool calls,
                            const unsigned char *bytes, size_t size) {
  enum { MOST = 32 };
  *x = (Executable){.f = {bytes, size},
                    .arm64 = arm64,
                    .dylib = dylib,
                    .calls = calls,
                    .base = dylib ? 0 : BASE,
                    .first = dylib ? CODE : ZERO,
                    .page = arm64 ? 16384 : 4096,
                    .stub = arm64 ? 12 : 6};
  const File *f = &x->f;
  /* It has no undefined symbol, is for the dynamic loader, names the library
     of each symbol and can be moved. It allows neither a stack nor a heap that
     runs. */
  if (size < HEADER || size > UINT32_MAX ||
      !FIELDS(f, 0, {0, 4, 0xfeedfacf}, {4, 4, arm64 ? 0x0100000c : 0x01000007},
              {8, 4, arm64 ? 0 : 3}, {12, 4, dylib ? 6 : 2},
              {24, 4, dylib ? 0x100085 : 0x200085}, {28, 4, 0}))
    return false;
  const uint64_t count = get(f, 16, 4), end = HEADER + get(f, 20, 4);
  uint64_t at = HEADER;
  unsigned segments = dylib ? CODE : ZERO;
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
      x->segment[segments] = at;
      segments += dylib && !calls && segments == CODE ? 2 : 1;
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
  if (at != end || segments != SEGMENTS || !x->command[FIXUPS] ||
      !x->command[VERSION] || !x->command[LIBRARY])
    return false;
  if (dylib)
    return x->command[NAME] && x->command[EXPORTS] && !x->command[LOADER] &&
           !x->command[START] && !x->command[SIGNATURE];
  return x->command[LOADER] && x->command[START] && !x->command[NAME] &&
         !x->command[SIGNATURE] == !arm64;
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
  uint64_t address = x->base ? 0 : x->base, offset = 0;
  for (unsigned k = x->first; k < SEGMENTS; k++) {
    if (k == POINTERS && x->dylib && !x->calls)
      continue;
    const uint32_t sections = k == CODE && x->dylib && !x->calls
                                  ? 1
                                  : want[k].sections;
    const uint64_t s = x->segment[k], bytes = get(f, s + 32, 8),
                   stored = get(f, s + 48, 8);
    if (!called(f, s + 8, want[k].name) ||
        !FIELDS(f, s, {24, 8, address}, {40, 8, offset}, {56, 4, want[k].may},
                {60, 4, want[k].may}, {64, 4, sections},
                {68, 4, want[k].flags}) ||
        bytes % x->page || !bytes || bytes > BASE)
      return false;
    if (k == ZERO      ? bytes != BASE || stored
        : k == LINKING ? stored > bytes || bytes - stored >= x->page || !stored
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
  const uint32_t PAGE = x->page;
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
  const uint32_t HAVE = SEGMENTS - x->first;
  const uint64_t IMAGE = 4 + 4 * (uint64_t)HAVE;
  enum { FIRST = 28, CHAIN = 22 };
  if (!FIELDS(f, at, {0, 4, 0}, {16, 4, *count}, {20, 4, 1}, {24, 4, 0}) ||
      starts < FIRST || starts > n || n - starts < IMAGE || imports > n ||
      n - imports < 4 * (uint64_t)*count || names >= n ||
      !empty(f, at + FIRST, at + starts) || f->at[at + names])
    return false;
  /* Only the segment of the pointers has a chain, on its first page. */
  const uint64_t image = at + starts,
                 chain = get(f, image + 4 + 4 * (uint64_t)(POINTERS - x->first), 4);
  for (uint32_t k = x->first; k < SEGMENTS; k++)
    if (k != POINTERS && get(f, image + 4 + 4 * (uint64_t)(k - x->first), 4))
      return false;
  if (get(f, image, 4) != HAVE || chain < IMAGE || chain > n - starts ||
      !empty(f, image + IMAGE, image + chain))
    return false;
  const uint64_t g = image + chain, form = get(f, g + 6, 2);
  if (!FIELDS(f, g, {0, 4, CHAIN + 2 * pages}, {4, 2, PAGE},
              {8, 8, get(f, s + 24, 8) - x->base}, {16, 4, 0}, {20, 2, pages},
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
/* A jump through a pointer, and where that lies: jmp *distance(%rip). */
static bool near_jump(const File *f, uint64_t at, uint64_t *to) {
  *to = (at + 6 + get(f, at + 2, 4)) & UINT32_MAX;
  return get(f, at, 2) == 0x25ff;
}
/* adrp x16; ldr x16, [x16, offset]; br x16: by the page that it is on, and how
   far into that. */
static bool far_jump(const File *f, uint64_t at, uint64_t *to) {
  const uint32_t page = (uint32_t)get(f, at, 4),
                 load = (uint32_t)get(f, at + 4, 4),
                 pages = (page >> 5 & 0x7ffff) << 2 | (page >> 29 & 3);
  *to = (at & ~UINT64_C(0xfff)) + ((uint64_t)pages << 12) +
        (uint64_t)(load >> 10 & 0xfff) * 8;
  return (page & 0x9f80001f) == 0x90000010 &&
         (load & 0xffc003ff) == 0xf9400210 && get(f, at + 8, 4) == 0xd61f0200;
}
/* What says something about the file and not to the loader of it, and the
   symbols, lie in the last segment. */
static bool listed(const Executable *x) {
  const File *f = &x->f;
  for (unsigned k = 0; k < COMMANDS; k++)
    if ((k == EXPORTS || k == STARTS || k == DATA || k == SIGNATURE) &&
        x->command[k] &&
        (x->length[k] != 16 || !linking(x, get(f, x->command[k] + 8, 4),
                                        get(f, x->command[k] + 12, 4))))
      return false;
  return !x->command[SYMBOLS] ||
         (x->length[SYMBOLS] == 24 &&
          linking(x, get(f, x->command[SYMBOLS] + 8, 4),
                  SYMBOL * get(f, x->command[SYMBOLS] + 12, 4)) &&
          linking(x, get(f, x->command[SYMBOLS] + 16, 4),
                  get(f, x->command[SYMBOLS] + 20, 4)));
}
/* The segment that runs has the commands, the text, a jump for each pointer
   and nothing else, and the text is that of the object but for its calls of
   the system, each of which goes to the jump of its name. */
static bool linked(const Relocatable *o, const Executable *x,
                   const unsigned char *object, Extent text, Extent stubs,
                   Extent pointers, const uint64_t import[EXTERNALS],
                   uint32_t count) {
  const File *f = &x->f;
  const unsigned char *bytes = f->at;
  const uint64_t end = get(f, x->segment[CODE] + 48, 8);
  uint32_t done = 0;
  if (text.size != o->size || text.at < x->end || text.at % 16 ||
      !empty(f, x->end, text.at))
    return false;
  if (!count)
    return !o->nlinks && empty(f, text.at + text.size, end) &&
           !memcmp(object + o->text, bytes + text.at, o->size);
  if (stubs.at < text.at + text.size ||
      stubs.size != (uint64_t)count * x->stub ||
      !empty(f, text.at + text.size, stubs.at) ||
      !empty(f, stubs.at + stubs.size, end))
    return false;
  /* Offsets in the file and addresses differ by the same in both segments. */
  uint32_t pointer[EXTERNALS];
  for (uint32_t k = 0; k < count; k++) {
    const uint64_t at = stubs.at + (uint64_t)k * x->stub;
    uint64_t to;
    if (!(o->arm64 ? far_jump : near_jump)(f, at, &to) || to < pointers.at ||
        to - pointers.at >= pointers.size || (to - pointers.at) % POINTER)
      return false;
    pointer[k] = (uint32_t)(to - pointers.at) / POINTER;
  }
  for (uint32_t k = 0; k < o->nlinks; k++) {
    uint32_t at, external;
    if (!relocation(o, k, &at, &external) ||
        memcmp(object + o->text + done, bytes + text.at + done, at - done))
      return false;
    done = at + 4;
    bool call;
    const uint64_t to = leads(o, (uint32_t)text.at + at,
                              (uint32_t)get(f, text.at + at, 4), &call);
    if (!call || to < stubs.at || to - stubs.at >= stubs.size ||
        (to - stubs.at) % x->stub ||
        strcmp((const char *)bytes + import[pointer[(to - stubs.at) / x->stub]],
               function_name(external)))
      return false;
  }
  return !memcmp(object + o->text + done, bytes + text.at + done,
                 o->size - done);
}
bool witness_macho_netx_image(const unsigned char *object, size_t object_size,
                              const unsigned char *bytes, size_t size);
bool witness_macho_image(const unsigned char *object, size_t object_size,
                         const unsigned char *bytes, size_t size) {
  Relocatable o;
  Executable x;
  Extent text, stubs, pointers;
  uint64_t import[EXTERNALS];
  uint32_t count;
  if (!open_object(&o, object, object_size) || o.defined != 1)
    return false;
  for (uint32_t k = 0; k < o.undefined; k++)
    if (is_external_netx(o.external[k]))
      return witness_macho_netx_image(object, object_size, bytes, size);
  /* The one symbol for all is the entry, and stands behind the local ones. */
  const uint64_t entry =
      get(&o.f, o.symbols + (uint64_t)o.local * SYMBOL + 8, 8);
  if (!symbol_is(&o, o.local, (uint32_t)entry, "_main", NULL, 0) ||
      !open_executable(&x, o.arm64, false, true, bytes, size) || !segments(&x) ||
      !section(&x, CODE, 0, "__text", ONLY_CODE, 4, 0, &text) ||
      get(&x.f, x.segment[CODE] + SEGMENT + 68, 4) ||
      !section(&x, CODE, 1, "__stubs", ONLY_CODE | 8, o.arm64 ? 2 : 1, x.stub,
               &stubs) ||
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
      !FIELDS(f, start, {8, 8, text.at + entry}, {16, 8, 0}))
    return false;
  return listed(&x) &&
         linked(&o, &x, object, text, stubs, pointers, import, count);
}

/* The dynamic library: as the executable, but loaded into another process. It
   has no entry, loader or zero page, is named for the run path, and offers by
   its export trie exactly the global symbols of the object, at their code. A
   library that calls nothing of the system has no pointers and no jumps. */
static bool uleb(const File *f, uint64_t *at, uint64_t end, uint64_t *v) {
  *v = 0;
  for (unsigned shift = 0; shift < 35 && *at < end; shift += 7) {
    const unsigned char c = f->at[(*at)++];
    *v |= (uint64_t)(c & 0x7f) << shift;
    if (!(c & 0x80))
      return true;
  }
  return false;
}
/* A walk of the trie in [from, end). With a name it looks for that one and
   gives its address, and without it counts the names there are. A child lies
   behind its parent, and no walk takes more nodes than `left`. */
typedef struct {
  const File *f;
  uint64_t from, end;
  uint32_t left, names;
} Trie;
static bool walk(Trie *t, uint64_t node, const char *name, uint64_t *address) {
  uint64_t at = t->from + node, terminal, flags, value, child;
  if (!t->left-- || node >= t->end - t->from ||
      !uleb(t->f, &at, t->end, &terminal) || terminal > t->end - at)
    return false;
  if (terminal) {
    uint64_t in = at;
    if (!uleb(t->f, &in, at + terminal, &flags) || flags ||
        !uleb(t->f, &in, at + terminal, &value) || in != at + terminal)
      return false;
    t->names++;
    if (name && !*name) {
      *address = value;
      return true;
    }
    at += terminal;
  }
  if (at >= t->end)
    return false;
  for (unsigned k = t->f->at[at++]; k; k--) {
    uint64_t past;
    if (!string(t->f, at, &past) || past > t->end || past == at + 1)
      return false;
    const size_t n = (size_t)(past - at - 1);
    const bool follows = name && !strncmp(name, (const char *)t->f->at + at, n);
    at = past;
    if (!uleb(t->f, &at, t->end, &child) || child <= node)
      return false;
    if (name ? follows && walk(t, child, name + n, address)
             : !walk(t, child, NULL, NULL))
      return name != NULL;
    if (name && follows)
      return false;
  }
  return !name;
}
static bool offers(const Executable *x, const Relocatable *o, uint64_t text) {
  enum { NODES = 4 * FUNCS * 64 };
  const uint64_t c = x->command[EXPORTS], from = get(&x->f, c + 8, 4),
                 n = get(&x->f, c + 12, 4);
  if (x->length[EXPORTS] != 16 || !linking(x, from, n) || !n)
    return false;
  Trie all = {&x->f, from, from + n, NODES, 0};
  if (!walk(&all, 0, NULL, NULL) || all.names != o->defined)
    return false;
  for (uint32_t k = 0; k < o->defined; k++) {
    const uint64_t s = o->symbols + (uint64_t)(o->local + k) * SYMBOL;
    const char *name =
        (const char *)o->f.at + o->strings + get(&o->f, s, 4);
    uint64_t address = UINT64_MAX;
    Trie one = {&x->f, from, from + n, NODES, 0};
    if (strncmp(name, "_ery_", 5) || !walk(&one, 0, name, &address) ||
        address != text + get(&o->f, s + 8, 8))
      return false;
  }
  return true;
}
#include <stdio.h>
#define P(x) ((x) ? true : (fprintf(stderr, "refused: %s\n", #x), false))
bool witness_macho_dylib(const unsigned char *object, size_t object_size,
                         const unsigned char *bytes, size_t size,
                         const char *install) {
  Relocatable o;
  Executable x;
  Extent text, stubs = {0}, pointers = {0};
  uint64_t import[EXTERNALS];
  uint32_t count = 0;
  if (!P(open_object(&o, object, object_size)) || o.arm64) return false;
    return false;
  for (uint32_t k = 0; k < o.undefined; k++)
    if (is_external_netx(o.external[k]))
      return false;
  const bool calls = o.undefined;
  P(open_executable(&x, false, true, calls, bytes, size)); P(segments(&x)); P(section(&x, CODE, 0, "__text", ONLY_CODE, 4, 0, &text));
  if (calls) { P(section(&x, CODE, 1, "__stubs", ONLY_CODE | 8, 1, x.stub, &stubs)); P(section(&x, POINTERS, 0, "__got", 6, 3, 0, &pointers)); P(bound(&x, pointers, import, &count)); P(listed(&x)); P(offers(&x, &o, text.at)); P(linked(&o, &x, object, text, stubs, pointers, import, count)); }
  if (!open_executable(&x, false, true, calls, bytes, size) || !segments(&x) ||
      !section(&x, CODE, 0, "__text", ONLY_CODE, 4, 0, &text) ||
      (calls && (!section(&x, CODE, 1, "__stubs", ONLY_CODE | 8, 1, x.stub,
                          &stubs) ||
                 !section(&x, POINTERS, 0, "__got", 6, 3, 0, &pointers) ||
                 !bound(&x, pointers, import, &count))))
    return false;
  const File *f = &x.f;
  const uint64_t version = x.command[VERSION],
                 more = x.length[VERSION] - (uint64_t)24;
  if (x.length[LIBRARY] < 24 ||
      !path(&x, LIBRARY, 24, "/usr/lib/libSystem.B.dylib") ||
      x.length[NAME] < 24 || !path(&x, NAME, 24, install) ||
      x.length[VERSION] < 24 || more != 8 * get(f, version + 20, 4) ||
      !FIELDS(f, version, {8, 4, 1}, {12, 4, LEAST_SYSTEM}) ||
      (fprintf(stderr,"lib %d name %d more %d %d ver %d list %d offers %d n=%u\n", path(&x, LIBRARY, 24, "/usr/lib/libSystem.B.dylib"), path(&x, NAME, 24, install), (int)more, (int)get(f, version + 20, 4), (int)x.length[VERSION], listed(&x), offers(&x, &o, text.at), o.defined), 0) ||
      !listed(&x) || !offers(&x, &o, text.at))
    return false;
  /* Without calls there is no chain, so nothing is changed as it loads. */
  if (!calls) {
    const uint64_t at = get(f, x.command[FIXUPS] + 8, 4),
                   n = get(f, x.command[FIXUPS] + 12, 4);
    if (x.length[FIXUPS] != 16 || n < 28 || !linking(&x, at, n) ||
        get(f, at + 16, 4))
      return false;
    const uint64_t starts = get(f, at + 4, 4);
    if (starts > n - 4 || get(f, at + starts, 4) > 2 ||
        !within(f, at + starts + 4, 4 * get(f, at + starts, 4)) ||
        !empty(f, at + starts + 4,
               at + starts + 4 + 4 * get(f, at + starts, 4)))
      return false;
  }
  return linked(&o, &x, object, text, stubs, pointers, import, count);
}
