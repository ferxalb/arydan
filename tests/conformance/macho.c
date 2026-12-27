/* The files for macOS. A program with each kind of runtime, and a library, are
   made for Linux and for macOS. The text for macOS is put together here again
   from the functions of the one and the runtime of the other, and has to give
   the object that the compiler gave. Then every bit of each object is changed,
   links go elsewhere, and none of it may pass.

     macho_test              the objects, on every host
     macho_test write DIR TARGET
                             leaves the programs as DIR/N.ery, those for which
                             there is code for this target
     macho_test attack DIR TARGET
                             reads the executables DIR/N that the driver made of
                             them, and changes every bit of those too

   For ARM64 the functions are those of the object, and which of their calls
   mean what is read from the instructions.

   That the files run is shown by the suites that run programs. */
#include "backend/native/native.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *now = "";
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s, %s\n", __LINE__, #x, now);          \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static unsigned long refused;
static unsigned absent; /* links to a routine that a runtime lacks */
static uint64_t get(const unsigned char *at, unsigned bytes) {
  uint64_t v = 0;
  while (bytes--)
    v = v << 8 | at[bytes];
  return v;
}
static void set(unsigned char *at, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    at[k] = (unsigned char)(v >> 8 * k);
}
#define WRITES "import std::io fn main(){io::write(b\"a\").count}"
#define OWNS                                                                   \
  "import std::io fn main(){let a=own(3) io::write(b\"a\").count+len(a)}"
#define ASKS "import std::args fn main(){args::count()}"
#define READS                                                                  \
  "import std::fs fn main(){let mut a=array(u8,9) "                            \
  "fs::read_file(b\"a\",a).count}"
#define SERVES "import std::net fn main(){if net::now()>0{return 0} 1}"
#define ALL                                                                    \
  "import std::fs import std::net fn main(){let mut a=array(u8,9) "            \
  "if net::now()>0{return 0} fs::read_file(b\"a\",a).count}"
/* What the runtime of each has to have. */
static const struct {
  const char *source;
  Needs needs;
} programs[] = {
    {"fn f(a:u64)->u64{let mut b=a b+1} fn main()->u64{f(f(2))}", {0}},
    {"fn main()->u64{let a=own(3) region{let b=alloc(2) return "
     "len(a)+len(b)}}",
     {.memory = true}},
    {WRITES, {.streams = true}},
    {WRITES, {.streams = true, .mode = MODE_APPLICATION}},
    {OWNS, {.memory = true, .streams = true}},
    {OWNS, {.memory = true, .streams = true, .mode = MODE_APPLICATION}},
    {ASKS, {.arguments = true}},
    {ASKS, {.arguments = true, .mode = MODE_APPLICATION}},
    {READS, {.files = true}},
    {READS, {.files = true, .mode = MODE_APPLICATION}},
    {SERVES, {.network = true}},
    {SERVES, {.network = true, .mode = MODE_APPLICATION}},
    {ALL, {.files = true, .network = true}},
    {ALL, {.files = true, .network = true, .mode = MODE_APPLICATION}}};
enum { PROGRAMS = sizeof programs / sizeof *programs };
static const char exports[] =
    "pub fn add(a:u8,b:i16[],c:bool,e:mut u32[])->u8{e[0]=1 a}"
    "pub fn none(){} fn inner(a:u64)->u64{a*3}"
    "pub fn last(x:u64)->u64{let a=own(x) inner(len(a))}fn main()->u64{1}";

/* A text for macOS and what it is made of. */
typedef struct {
  Text t;
  Code c;
  uint32_t start[2 * FUNCS], end[2 * FUNCS], exported[FUNCS];
  Program *p;
  Object object;
} Made;
static uint32_t round16(uint32_t n) { return (n + 15) / 16 * 16; }
/* The functions of the object for Linux, with their links, and behind them the
   runtime for macOS. */
static void join(Made *m, const Object *elf, Needs needs) {
  const unsigned char *table = elf->bytes + get(elf->bytes + 40, 8),
                      *code = elf->bytes + get(table + 64 + 24, 8),
                      *link = elf->bytes + get(table + 128 + 24, 8),
                      *symbol = elf->bytes + get(table + 192 + 24, 8);
  const uint64_t nlinks = get(table + 128 + 32, 8) / 24,
                 nsymbols = get(table + 192 + 32, 8) / 24;
  const IR *p = &m->p->ir;
  const bool library = m->t.nexported;
  const uint32_t pieces = p->nf + m->t.nexported;
  for (uint32_t k = 0; k < pieces; k++) {
    const unsigned char *s =
        symbol + 24 * (k < p->nf ? k + 1 : nsymbols - pieces + k);
    m->start[k] = (uint32_t)get(s + 8, 8);
    m->end[k] = m->start[k] + (uint32_t)get(s + 16, 8);
  }
  /* Which routine a link means follows from where it is in the runtime. */
  Code linux_ = {0};
  uint32_t entry, routine[ROUTINES];
  REQUIRE(library ? x64_library_runtime(&linux_, OS_LINUX, &entry, routine)
                  : x64_runtime(&linux_, needs, OS_LINUX, p->main_id, &entry,
                                routine));
  Code *c = &m->c;
  const uint32_t size = round16(m->end[pieces - 1]);
  REQUIRE(code_reserve(c, size, (uint32_t)nlinks));
  memcpy(c->text, code, size);
  c->size = size;
  for (uint64_t k = 0; k < nlinks; k++, link += 24) {
    const uint32_t at = (uint32_t)get(link, 8),
                   to = (uint32_t)get(link + 12, 4);
    uint32_t target = to - 1;
    if (at >= size)
      continue;
    if (to > p->nf) {
      const uint32_t where = (uint32_t)get(symbol + 24 * to + 8, 8) - size;
      unsigned r = 0;
      while (r < ROUTINES && (!routine[r] || routine[r] - entry != where))
        r++;
      REQUIRE(r < ROUTINES);
      target = LINK_ROUTINE(r);
    }
    c->links[c->nlinks++] = (Link){at, target};
  }
  free(linux_.text);
  free(linux_.links);
  REQUIRE(library ? x64_library_runtime(c, OS_MACOS, &m->t.entry, m->t.routine)
                  : x64_runtime(c, needs, OS_MACOS, p->main_id, &m->t.entry,
                                m->t.routine));
}
/* The same for ARM64, where a call of the program has its distance already. */
static void join_arm64(Made *m, Needs needs, bool library) {
  const unsigned char *b = m->object.bytes, *symbol = b + get(b + 208 + 8, 4),
                      *names = b + get(b + 208 + 16, 4);
  const IR *p = &m->p->ir;
  uint32_t starts[2 * FUNCS], entry, routine[ROUTINES], runtime = 0, outer = 0;
  for (uint64_t k = get(b + 208 + 12, 4); k--; symbol += 16) {
    const char *name = (const char *)names + get(symbol, 4);
    if (!strcmp(name, "_main"))
      runtime = (uint32_t)get(symbol + 8, 8);
    else if (!strcmp(name, "_ery_return"))
      runtime = (uint32_t)get(symbol + 8, 8) - 4;
    else if (get(symbol + 4, 1) == 0x0f) { /* an entry, by where it lies */
      uint32_t at = p->nf + outer++;
      const uint32_t v = (uint32_t)get(symbol + 8, 8);
      for (; at > p->nf && starts[at - 1] > v; at--)
        starts[at] = starts[at - 1];
      starts[at] = v;
    } else if (!strncmp(name, "_ery_f", 6))
      starts[strtoul(name + 6, NULL, 10)] = (uint32_t)get(symbol + 8, 8);
  }
  REQUIRE(outer == m->t.nexported);
  Code *c = &m->c, only = {0};
  REQUIRE(runtime && code_reserve(c, runtime, runtime / 4));
  memcpy(c->text, b + get(b + 32 + 72 + 48, 4), runtime);
  c->size = runtime;
  REQUIRE(library ? arm64_library_runtime(&only, &entry, routine)
                  : arm64_runtime(&only, needs, p->main_id, &entry, routine));
  for (uint32_t at = 0; at < runtime; at += 4) {
    const uint32_t v = (uint32_t)get(c->text + at, 4);
    if (v >> 26 != 0x25)
      continue;
    const int32_t by = (int32_t)(v << 6) >> 4;
    const uint32_t to = (uint32_t)((int32_t)at + by);
    uint32_t target = 0;
    if (to < runtime) {
      while (target < p->nf && starts[target] != to)
        target++;
      REQUIRE(target < p->nf);
    } else {
      while (target < ROUTINES &&
             (!routine[target] || routine[target] - entry != to - runtime))
        target++;
      REQUIRE(target < ROUTINES);
      target = LINK_ROUTINE(target);
    }
    c->links[c->nlinks++] = (Link){at, target};
    set(c->text + at, 0x94000000, 4); /* as it was before it had a distance */
  }
  free(only.text);
  free(only.links);
  /* Between functions there are zeros, which are no instruction. */
  const uint32_t pieces = p->nf + outer;
  for (uint32_t k = 0; k < pieces; k++) {
    m->start[k] = starts[k];
    m->end[k] = k + 1 < pieces ? starts[k + 1] : runtime;
    while (!get(c->text + m->end[k] - 4, 4))
      m->end[k] -= 4;
  }
  REQUIRE(library
              ? arm64_library_runtime(c, &m->t.entry, m->t.routine)
              : arm64_runtime(c, needs, p->main_id, &m->t.entry, m->t.routine));
  m->t.isa = ISA_AARCH64;
}
static void make(Made *m, const char *source, Needs needs, bool library,
                 bool arm64) {
  *m = (Made){0};
  now = source;
  Error e;
  m->p = compile((const unsigned char *)source, strlen(source), &e);
  REQUIRE(m->p);
  const Source root = {"root", (const unsigned char *)source, strlen(source)};
  const Target *linux_ = find_target("x86_64-linux"),
               *macos = find_target(arm64 ? "aarch64-macos" : "x86_64-macos");
  Object elf;
  if (library)
    REQUIRE(emit_library(m->p, linux_, &root, &elf, &e) &&
            emit_library(m->p, macos, &root, &m->object, &e));
  else
    REQUIRE(emit_native_mode(m->p, linux_, needs.mode, &elf, &e) &&
            emit_native_mode(m->p, macos, needs.mode, &m->object, &e));
  const IR *p = &m->p->ir;
  for (uint32_t k = 0; library && k < p->nf; k++)
    if (p->f[k].shared && k != p->main_id)
      m->exported[m->t.nexported++] = k;
  m->t.isa = ISA_X86_64;
  if (arm64)
    join_arm64(m, needs, library);
  else
    join(m, &elf, needs);
  free_object(&elf);
  m->t.text = m->c.text;
  m->t.size = m->c.size;
  m->t.links = m->c.links;
  m->t.nlinks = m->c.nlinks;
  m->t.start = m->start;
  m->t.end = m->end;
  m->t.nf = p->nf;
  m->t.main_id = p->main_id;
  m->t.system = OS_MACOS;
  m->t.mode = needs.mode;
  m->t.p = p;
  m->t.exported = m->exported;
  m->t.source = (const unsigned char *)source;
  m->t.source_bytes = strlen(source);
  Object again;
  REQUIRE(write_macho(&m->t, &again.bytes, &again.size));
  REQUIRE(again.size == m->object.size &&
          !memcmp(again.bytes, m->object.bytes, again.size));
  free_object(&again);
}
static void drop(Made *m) {
  free(m->c.text);
  free(m->c.links);
  free_object(&m->object);
  release(m->p);
}
/* The entries of a library for ARM64, for the witness alone. Every bit of them
   is changed, each instruction is left out in favor of the one before it, and
   an entry says that it ends elsewhere. One has more words than the registers
   of C and of a function hold, of every width. */
static void entered(void) {
  static const char wide[] =
      "pub fn wide(a:u8[],b:mut i16[],d:i8,e:bool,f:u16,g:i32,c:u32[],h:u64)"
      "->i64{b[0]=1 cast(i64,len(a)+len(c)+h)+cast(i64,d)+cast(i64,g)}"
      "pub fn less(a:i8,b:u16,c:bool,d:i32,e:u32)->bool{c}"
      "pub fn none(){}pub fn seven(a:u8[],b:u8[],c:u8[],d:u32)->u16{7}"
      "fn main()->u64{1}";
  static Made m;
  make(&m, wide, (Needs){0}, true, true);
  REQUIRE(m.t.nexported == 4 && witness_exports(&m.t));
  unsigned char *text = m.c.text;
  for (uint32_t k = m.t.nf; k < m.t.nf + m.t.nexported; k++) {
    for (uint32_t at = m.start[k]; at < m.end[k]; at += 4) {
      const uint32_t was = (uint32_t)get(text + at, 4);
      for (unsigned bit = 0; bit < 32; bit++) {
        set(text + at, was ^ UINT32_C(1) << bit, 4);
        REQUIRE(!witness_exports(&m.t));
        refused++;
      }
      const uint32_t before = (uint32_t)get(text + at - 4, 4);
      set(text + at, before, 4);
      REQUIRE(before == was || !witness_exports(&m.t));
      set(text + at, was, 4);
    }
    for (int by = -8; by <= 8; by += 4) {
      m.end[k] += (uint32_t)by;
      REQUIRE(witness_exports(&m.t) == !by);
      m.end[k] -= (uint32_t)by;
    }
  }
  REQUIRE(witness_exports(&m.t));
  drop(&m);
}

static bool passes(const Text *t, const unsigned char *bytes, size_t size) {
  const bool ok = witness_macho(t, bytes, size);
  refused += !ok;
  return ok;
}
/* Every bit, every shorter file and a longer one. There is one form only. */
static void changed(Made *m, unsigned step) {
  unsigned char *b = m->object.bytes;
  const size_t size = m->object.size;
  REQUIRE(passes(&m->t, b, size));
  for (size_t at = 0; at < size; at += at < 320 ? 1 : step)
    for (unsigned bit = 0; bit < 8; bit++) {
      b[at] ^= (unsigned char)(1u << bit);
      REQUIRE(!passes(&m->t, b, size));
      b[at] ^= (unsigned char)(1u << bit);
    }
  for (size_t n = 0; n < size; n += step)
    REQUIRE(!passes(&m->t, b, n));
  unsigned char *longer = calloc(1, size + 1);
  REQUIRE(longer);
  memcpy(longer, b, size);
  REQUIRE(!passes(&m->t, longer, size + 1));
  /* The same with a table of names that says it is longer. */
  enum { NAMES_SIZE = 208 + 20 };
  set(longer + NAMES_SIZE, get(longer + NAMES_SIZE, 4) + 1, 4);
  REQUIRE(!passes(&m->t, longer, size + 1));
  free(longer);
}
/* A text that is wrong itself, with the object that agrees with it. */
static bool agreed(const Text *t) {
  Object o;
  if (!write_macho(t, &o.bytes, &o.size))
    return false;
  const bool ok = passes(t, o.bytes, o.size);
  free_object(&o);
  return ok;
}
static void misled(Made *m) {
  Text t = m->t;
  REQUIRE(agreed(&t));
  /* Each call of the system goes to each other function of it, away, or to a
     function of the program. */
  Link *link = m->c.links;
  for (uint32_t k = 0; k < t.nlinks; k++) {
    const uint32_t was = link[k].target, is = LINK_EXTERNAL(0) - was;
    if (is >= EXTERNALS) {
      link[k].target = LINK_EXTERNAL(EXTERNAL_WRITE);
      REQUIRE(!agreed(&t)); /* only a runtime calls the system */
    } else
      for (uint32_t to = 0; to <= EXTERNALS; to++)
        if (to != is) {
          link[k].target = to < EXTERNALS ? LINK_EXTERNAL(to) : 0;
          REQUIRE(!agreed(&t));
        }
    link[k].target = was;
  }
  /* A call of the runtime that no link speaks of. */
  t.nlinks--;
  for (uint32_t k = 0; k <= t.nlinks; k++) {
    Link kept[1] = {link[k]};
    if (kept->at < t.entry)
      continue;
    memmove(link + k, link + k + 1, (t.nlinks - k) * sizeof *link);
    REQUIRE(!agreed(&t));
    memmove(link + k + 1, link + k, (t.nlinks - k) * sizeof *link);
    link[k] = *kept;
  }
  t.nlinks++;
  /* Each byte of the runtime, and the bytes before it that nothing enters, if
     the last function does not end where it starts. */
  for (uint32_t at = m->end[t.nf + t.nexported - 1]; at < t.size; at++) {
    m->c.text[at] ^= 0x10;
    REQUIRE(!agreed(&t));
    m->c.text[at] ^= 0x10;
  }
  /* A routine that there is, but not in this runtime. */
  uint32_t routine[ROUTINES], to;
  REQUIRE(witness_runtime(&t, routine));
  Link *call = NULL;
  for (uint32_t k = 0; k < t.nlinks && !call; k++)
    if (LINK_TRAP - link[k].target < ROUTINES)
      call = &link[k];
  for (unsigned k = 0; k < ROUTINES; k++) {
    REQUIRE(witness_target(&t, routine, LINK_ROUTINE(k), &to) == !!routine[k]);
    if (routine[k] || !call)
      continue;
    const uint32_t was = call->target;
    call->target = LINK_ROUTINE(k);
    REQUIRE(!agreed(&t));
    call->target = was;
    absent++;
  }
  t.system = OS_LINUX;
  REQUIRE(!passes(&t, m->object.bytes, m->object.size));
  REQUIRE(!witness_object(&m->t, m->object.bytes, m->object.size));
  t = m->t;
  t.mode = t.mode == MODE_RESULT ? MODE_APPLICATION : MODE_RESULT;
  REQUIRE(!agreed(&t));
  REQUIRE(agreed(&m->t));
}
/* No instruction of ours enters the kernel, and the object names just what it
   calls. The bytes 0f 05 do not occur by chance in these programs either. */
static void quiet(const Made *m) {
  const bool arm64 = m->t.isa == ISA_AARCH64;
  for (uint32_t at = 0; arm64 && at < m->t.size; at += 4)
    REQUIRE((get(m->t.text + at, 4) & 0xffe0001f) != 0xd4000001);
  for (uint32_t at = 0; !arm64 && at + 1 < m->t.size; at++)
    REQUIRE(m->t.text[at] != 0x0f ||
            (m->t.text[at + 1] != 0x05 && m->t.text[at + 1] != 0x34));
  bool called[EXTERNALS] = {false};
  uint32_t kinds = 0;
  for (uint32_t k = 0; k < m->t.nlinks; k++) {
    const uint32_t is = LINK_EXTERNAL(0) - m->t.links[k].target;
    if (is < EXTERNALS && !called[is]) {
      called[is] = true;
      kinds++;
    }
  }
  REQUIRE(kinds && get(m->object.bytes + 232 + 28, 4) == kinds);
  const Needs *n = NULL;
  for (unsigned k = 0; k < PROGRAMS; k++)
    if (programs[k].source == now && programs[k].needs.mode == m->t.mode)
      n = &programs[k].needs;
  if (!n) /* a library neither ends the process nor writes */
    REQUIRE(!called[EXTERNAL_EXIT] && !called[EXTERNAL_WRITE] &&
            !called[EXTERNAL_SIGACTION] && !called[EXTERNAL_READ]);
  else
    REQUIRE(called[EXTERNAL_EXIT] && called[EXTERNAL_WRITE] &&
            called[EXTERNAL_OPENAT] == n->files &&
            called[EXTERNAL_SOCKET] == n->network &&
            called[EXTERNAL_CONNECT] == n->network);
}

/* The executables. */
enum { PAGE = 4096 };
static unsigned char *load(const char *dir, unsigned k, size_t *size) {
  char name[4096];
  REQUIRE((size_t)snprintf(name, sizeof name, "%s/%u", dir, k) < sizeof name);
  FILE *f = fopen(name, "rb");
  REQUIRE(f && !fseek(f, 0, SEEK_END));
  const long n = ftell(f);
  REQUIRE(n > 0 && !fseek(f, 0, SEEK_SET));
  unsigned char *b = malloc((size_t)n);
  REQUIRE(b && fread(b, 1, (size_t)n, f) == (size_t)n);
  fclose(f);
  *size = (size_t)n;
  return b;
}
static void save(const char *dir, unsigned k, const char *source) {
  char name[4096];
  REQUIRE((size_t)snprintf(name, sizeof name, "%s/%u.ery", dir, k) <
          sizeof name);
  FILE *f = fopen(name, "wb");
  REQUIRE(f && fputs(source, f) >= 0 && !fclose(f));
}
/* The driver has files and sockets only for an application. */
static bool driven(unsigned k) {
  const Needs *n = &programs[k].needs;
  return n->mode == MODE_APPLICATION || (!n->files && !n->network);
}
static bool linked(const Object *o, const unsigned char *b, size_t size) {
  const bool ok = matches_object(o, b, size);
  refused += !ok;
  return ok;
}
/* Where a load command of this kind is, the n-th of them. */
static size_t command(const unsigned char *b, uint32_t kind, unsigned n) {
  size_t at = 32;
  for (uint64_t k = get(b + 16, 4); k; k--, at += get(b + at + 4, 4))
    if (get(b + at, 4) == kind && !n--)
      return at;
  return 0;
}
enum {
  SEGMENT = 0x19,
  SYMBOLS = 2,
  MORE_SYMBOLS = 0xb,
  LIBRARY = 0xc,
  IDENTITY = 0x1b,
  SIGNATURE = 0x1d,
  SOURCE = 0x2a,
  VERSION = 0x32
};
#define FIXUPS 0x80000034u
#define EXPORTS 0x80000033u
/* The bytes that may say something else, since they are for tools and neither
   the kernel nor the loader follows them to code: symbols, what the program
   exports, which is nothing, the identity and versions. Two more change without
   another meaning: which part is the signature, whose digests only the kernel
   compares, how much empty room the table of pointers has behind it, and
   which of two forms its pointers have, which differ only for one that is no
   function of a library. */
static bool idle(const unsigned char *b, size_t at) {
  const size_t last = command(b, SEGMENT, 3), fixups = command(b, FIXUPS, 0),
               from = get(b + last + 40, 8), chain = get(b + fixups + 8, 4),
               ends = chain + get(b + fixups + 12, 4);
  const size_t starts = chain + get(b + chain + 4, 4),
               form = starts + get(b + starts + 4 + 4 * 2, 4) + 6;
  if (at >= from)
    return at < chain || at >= ends || at == form;
  /* Which entry of the indirect symbols is the first of the jumps, and of the
     pointers. */
  const size_t jumps = command(b, SEGMENT, 1) + 72 + 80 + 68,
               pointers = command(b, SEGMENT, 2) + 72 + 68;
  if ((at >= jumps && at < jumps + 4) || (at >= pointers && at < pointers + 4))
    return true;
  const struct {
    uint32_t kind;
    size_t from, to;
  } free_[] = {{SYMBOLS, 8, 24},   {MORE_SYMBOLS, 8, 80}, {LIBRARY, 12, 24},
               {EXPORTS, 8, 16},   {SIGNATURE, 8, 16},    {FIXUPS, 12, 16},
               {IDENTITY, 8, 24},  {SOURCE, 8, 16},       {VERSION, 16, 20},
               {VERSION, 24, 1024}};
  for (unsigned k = 0; k < sizeof free_ / sizeof *free_; k++) {
    const size_t c = command(b, free_[k].kind, 0);
    if (c && at >= c + free_[k].from && at < c + free_[k].to &&
        at < c + get(b + c + 4, 4))
      return true;
  }
  return false;
}
static void attack(const Object *o, unsigned char *b, size_t size,
                   unsigned step) {
  REQUIRE(linked(o, b, size));
  const size_t code = command(b, SEGMENT, 1), data = command(b, SEGMENT, 2),
               ends = 32 + get(b + 20, 4), text = get(b + code + 72 + 48, 4),
               stubs = get(b + code + 72 + 80 + 48, 4),
               pointers = get(b + data + 72 + 48, 4);
  unsigned long idled = 0;
  for (size_t at = 0; at < size; at++) {
    /* All bytes of what the loader reads, and some of the long empty parts. */
    const bool dense = at < ends || (at >= stubs && at < stubs + 256) ||
                       (at >= pointers && at < pointers + 256) ||
                       at >= get(b + command(b, SEGMENT, 3) + 40, 8);
    if (!dense && at % step)
      continue;
    const bool may = idle(b, at);
    for (unsigned bit = 0; bit < 8; bit++) {
      b[at] ^= (unsigned char)(1u << bit);
      const bool ok = linked(o, b, size);
      b[at] ^= (unsigned char)(1u << bit);
      if (ok && !may) {
        fprintf(stderr, "accepted: byte %zu bit %u\n", at, bit);
        exit(1);
      }
      idled += ok;
    }
  }
  for (size_t n = 0; n < size; n += n < ends ? 1 : step)
    REQUIRE(!linked(o, b, n));
  /* Two functions of the system exchanged: by their pointers, by the jumps to
     them, and by their names. */
  const unsigned count = (unsigned)(get(b + data + 72 + 40, 8) / 8);
  unsigned char kept[8], *one = b + pointers, *two = one + 8;
  REQUIRE(count >= 2);
  memcpy(kept, one, 3);
  memcpy(one, two, 3);
  memcpy(two, kept, 3);
  REQUIRE(!linked(o, b, size));
  memcpy(two, one, 3);
  memcpy(one, kept, 3);
  /* On ARM64 a jump has the page of its pointer, which is one page for all,
     and then the place there. */
  const bool arm64 = get(b + 4, 4) == 0x0100000c;
  const size_t near = stubs + (arm64 ? 4 : 2), far = near + (arm64 ? 12 : 6);
  const uint32_t first = (uint32_t)get(b + near, 4),
                 second = (uint32_t)get(b + far, 4);
  set(b + near, arm64 ? second : second + 6, 4);
  set(b + far, arm64 ? first : first - 6, 4);
  REQUIRE(first != second && !linked(o, b, size));
  set(b + near, first, 4);
  set(b + far, second, 4);
  const size_t chain = get(b + command(b, FIXUPS, 0) + 8, 4),
               imports = chain + get(b + chain + 8, 4);
  memcpy(kept, b + imports, 8);
  memcpy(b + imports, kept + 4, 4);
  memcpy(b + imports + 4, kept, 4);
  REQUIRE(!linked(o, b, size));
  memcpy(b + imports, kept, 8);
  /* Segments that can be written and run. */
  for (unsigned k = 1; k < 4; k++) {
    const size_t s = command(b, SEGMENT, k);
    memcpy(kept, b + s + 56, 8);
    set(b + s + 56, 7, 4);
    set(b + s + 60, 7, 4);
    REQUIRE(!linked(o, b, size));
    memcpy(b + s + 56, kept, 8);
  }
  /* The identity becomes something that the loader follows: another library, a
     place to look for them, variables for the loader, a second entry, a
     signature. */
  static const uint32_t more[] = {0xc,        0x80000018, 0x8000001c,
                                  0x27,       0x80000028, 0x1d,
                                  0x80000022, 0x5,        0x8000001f};
  const size_t identity = command(b, IDENTITY, 0);
  REQUIRE(identity);
  for (unsigned k = 0; k < sizeof more / sizeof *more; k++) {
    set(b + identity, more[k], 4);
    REQUIRE(!linked(o, b, size));
  }
  set(b + identity, IDENTITY, 4);
  /* Code where there was nothing. */
  REQUIRE(text > ends && !b[text - 1]);
  b[text - 1] = 0xc3;
  REQUIRE(!linked(o, b, size));
  b[text - 1] = 0;
  REQUIRE(idled && linked(o, b, size));
}
int main(int argc, char **argv) {
  static Made m;
  const bool writes = argc == 4 && !strcmp(argv[1], "write"),
             attacks = argc == 4 && !strcmp(argv[1], "attack"),
             arm64 = argc == 4 && !strcmp(argv[3], "aarch64-macos");
  REQUIRE(argc == 1 || writes || attacks);
  for (unsigned k = 0; k <= PROGRAMS; k++) {
    if (argc > 1 && (k == PROGRAMS || !driven(k)))
      continue;
    if (writes) {
      save(argv[2], k, programs[k].source);
      continue;
    }
    if (k < PROGRAMS)
      make(&m, programs[k].source, programs[k].needs, false, arm64);
    else
      make(&m, exports, (Needs){0}, true, false);
    if (attacks) {
      size_t size;
      unsigned char *b = load(argv[2], k, &size);
      attack(&m.object, b, size, k ? 61 : 1);
      free(b);
      /* No other program is this one. */
      b = load(argv[2], k ? 0 : 1, &size);
      REQUIRE(!linked(&m.object, b, size));
      free(b);
    } else {
      quiet(&m);
      changed(&m, k % PROGRAMS ? 17 : 1);
      misled(&m);
    }
    drop(&m);
  }
  for (unsigned k = 0; k <= PROGRAMS && argc == 1; k++) {
    if (k < PROGRAMS)
      make(&m, programs[k].source, programs[k].needs, false, true);
    else
      make(&m, exports, (Needs){0}, true, true);
    quiet(&m);
    changed(&m, k % PROGRAMS ? 17 : 1);
    misled(&m);
    drop(&m);
  }
  if (argc == 1)
    entered();
  REQUIRE(argc > 1 || absent);
  if (!writes)
    printf("files refused: %lu\n", refused);
  return 0;
}
