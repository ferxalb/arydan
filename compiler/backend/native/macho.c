/* A Mach-O relocatable file for macOS on x86-64 or ARM64: one section of text,
   a relocation for each call of the system, a symbol for the entry or for each
   function that a library exports, and one for each function of libSystem that
   is called. Calls within the text are complete here, since a section without
   MH_SUBSECTIONS_VIA_SYMBOLS stays in one piece. Written byte by byte, so the
   host's order and layout do not matter, and without a date or a path. The
   names of exported functions are the only ones from the source. */
#include "backend/native/native.h"
#include <stdlib.h>
#include <string.h>
enum {
  HEADER = 32,
  SEGMENT = 72 + 80, /* with its one section */
  VERSION = 24,
  SYMTAB = 24,
  DYSYMTAB = 80,
  COMMANDS = SEGMENT + VERSION + SYMTAB + DYSYMTAB,
  RELOCATION = 8,
  SYMBOL = 16,
  LEAST_SYSTEM = 13 << 16 /* macOS 13 */
};
static const char *const system_name[EXTERNALS] = {
    [EXTERNAL_READ] = "_read",
    [EXTERNAL_WRITE] = "_write",
    [EXTERNAL_CLOSE] = "_close",
    [EXTERNAL_EXIT] = "__exit",
    [EXTERNAL_ERRNO] = "___error",
    [EXTERNAL_SIGACTION] = "_sigaction",
    [EXTERNAL_MMAP] = "_mmap",
    [EXTERNAL_MUNMAP] = "_munmap",
    [EXTERNAL_OPENAT] = "_openat",
    [EXTERNAL_FSTAT] = "_fstat$INODE64",
    [EXTERNAL_CLOCK] = "_clock_gettime",
    [EXTERNAL_FCNTL] = "_fcntl",
    [EXTERNAL_SOCKET] = "_socket",
    [EXTERNAL_ACCEPT] = "_accept",
    [EXTERNAL_SETSOCKOPT] = "_setsockopt",
    [EXTERNAL_BIND] = "_bind",
    [EXTERNAL_LISTEN] = "_listen",
    [EXTERNAL_GETSOCKNAME] = "_getsockname",
    [EXTERNAL_CONNECT] = "_connect",
    [EXTERNAL_POLL] = "_poll",
    [EXTERNAL_GETSOCKOPT] = "_getsockopt",
    [EXTERNAL_KQUEUE] = "_kqueue",
    [EXTERNAL_KEVENT] = "_kevent",
    [EXTERNAL_NETX_BIND] = "_ery_netx_bind",
    [EXTERNAL_NETX_CONNECT] = "_ery_netx_connect",
    [EXTERNAL_NETX_ACCEPT] = "_ery_netx_accept",
    [EXTERNAL_NETX_RECV] = "_ery_netx_recv",
    [EXTERNAL_NETX_SEND] = "_ery_netx_send",
    [EXTERNAL_NETX_WAIT] = "_ery_netx_wait",
    [EXTERNAL_NETX_CTL] = "_ery_netx_ctl",
    [EXTERNAL_NETX_TLS_CONFIG] = "_ery_netx_tls_config",
    [EXTERNAL_NETX_RESOLVE] = "_ery_netx_resolve"};
static const char process[] = "_main", stem[] = "_ery_", local[] = "_ery_f";
/* One function has two forms on x86-64, and the older one is not wanted. */
static const char *name_of(uint32_t external, bool arm64) {
  return external == EXTERNAL_FSTAT && arm64 ? "_fstat" : system_name[external];
}
enum { STEM = sizeof stem - 1, LOCAL = sizeof local - 1 };
_Static_assert(STEM == EXPORT_PREFIX + 1, "ery_ as C has it on macOS");
typedef struct {
  unsigned char *at;
} Out;
static void put(Out *o, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    *o->at++ = (unsigned char)(v >> (8 * k));
}
static void name16(Out *o, const char *name) {
  memcpy(o->at, name, strlen(name)); /* the rest is 0 already */
  o->at += 16;
}
/* One in the section: 0x0e for this file alone, 0x0f for all. */
static void symbol(Out *o, uint32_t name, unsigned type, uint32_t value) {
  put(o, name, 4);
  put(o, type, 1);
  put(o, 1, 1);
  put(o, 0, 2);
  put(o, value, 8);
}
static uint64_t aligned(uint64_t n) { return (n + 15) & ~UINT64_C(15); }
bool write_macho(const Text *t, unsigned char **out, size_t *size) {
  const bool arm64 = t->isa == ISA_AARCH64;
  uint32_t rank[EXTERNALS] = {0}, relocations = 0, undefined = 0;
  bool used[EXTERNALS] = {false};
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const uint32_t external = LINK_EXTERNAL(0) - t->links[k].target;
    if (external < EXTERNALS) {
      used[external] = true;
      relocations++;
    }
  }
  const uint32_t defined = t->nexported ? t->nexported : 1;
  uint32_t locals = t->nf; /* every function, then the routines there are */
  /* The text is below 2^28 bytes and every link takes some of it, so all of
     these stay below 2^32. */
  uint64_t strings = 1 + (t->nexported ? 0 : sizeof process);
  for (uint32_t k = 0; k < t->nexported; k++) {
    const Span name = t->p->f[t->exported[k]].name;
    strings += STEM + name.end - name.start + 1;
  }
  for (uint32_t k = 0; k < t->nf; k++)
    strings += LOCAL + digits(k) + 1;
  for (uint32_t k = 0; k < ROUTINES; k++)
    if (t->routine[k]) {
      strings += 1 + strlen(routine_name[k]) + 1;
      locals++;
    }
  for (uint32_t k = 0; k < EXTERNALS; k++)
    if (used[k]) {
      rank[k] = locals + defined + undefined++;
      strings += strlen(name_of(k, arm64)) + 1;
    }
  const uint64_t text_at = aligned(HEADER + COMMANDS),
                 links_at = aligned(text_at + t->size),
                 symbols_at = links_at + relocations * RELOCATION,
                 symbols = (uint64_t)locals + defined + undefined,
                 strings_at = symbols_at + symbols * SYMBOL,
                 whole = strings_at + strings;
  unsigned char *bytes = calloc(1, (size_t)whole);
  if (!bytes)
    return false;
  Out o = {bytes};
  put(&o, 0xfeedfacf, 4);
  put(&o, arm64 ? 0x0100000c : 0x01000007, 4);
  put(&o, arm64 ? 0 : 3, 4); /* every one of them */
  put(&o, 1, 4);             /* relocatable */
  put(&o, 4, 4);
  put(&o, COMMANDS, 4);
  put(&o, 0, 8);
  put(&o, 0x19, 4); /* a segment without a name */
  put(&o, SEGMENT, 4);
  name16(&o, "");
  put(&o, 0, 8);
  put(&o, t->size, 8);
  put(&o, text_at, 8);
  put(&o, t->size, 8);
  put(&o, 7, 4);
  put(&o, 7, 4);
  put(&o, 1, 4);
  put(&o, 0, 4);
  name16(&o, "__text");
  name16(&o, "__TEXT");
  put(&o, 0, 8);
  put(&o, t->size, 8);
  put(&o, text_at, 4);
  put(&o, 4, 4); /* at a multiple of 16 */
  put(&o, relocations ? links_at : 0, 4);
  put(&o, relocations, 4);
  put(&o, 0x80000400, 4); /* nothing but instructions */
  put(&o, 0, 8);
  put(&o, 0, 4);
  put(&o, 0x32, 4); /* what it is built for */
  put(&o, VERSION, 4);
  put(&o, 1, 4);
  put(&o, LEAST_SYSTEM, 4);
  put(&o, LEAST_SYSTEM, 4);
  put(&o, 0, 4);
  put(&o, 2, 4); /* the symbols */
  put(&o, SYMTAB, 4);
  put(&o, symbols_at, 4);
  put(&o, symbols, 4);
  put(&o, strings_at, 4);
  put(&o, strings, 4);
  put(&o, 0xb, 4); /* and which of them are what */
  put(&o, DYSYMTAB, 4);
  put(&o, 0, 4);
  put(&o, locals, 4);
  put(&o, locals, 4);
  put(&o, defined, 4);
  put(&o, locals + defined, 4);
  put(&o, undefined, 4);
  memcpy(bytes + text_at, t->text, t->size);
  Out r = {bytes + links_at};
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    const uint32_t external = LINK_EXTERNAL(0) - l->target;
    if (external < EXTERNALS) {
      put(&r, l->at, 4);
      /* a call of a symbol, by its distance. It is the same for both */
      put(&r, 0x2d000000 | rank[external], 4);
      continue;
    }
    const uint32_t to = l->target < t->nf ? t->start[l->target]
                                          : t->routine[UINT32_MAX - l->target];
    o.at = bytes + text_at + l->at;
    if (arm64)
      put(&o, 0x94000000 | ((to - l->at) / 4 & 0x3ffffff), 4);
    else
      put(&o, (uint64_t)to - l->at - 4, 4);
  }
  o.at = bytes + symbols_at;
  char *text = (char *)bytes + strings_at;
  uint32_t name = 1;
  for (uint32_t k = 0; k < t->nf; k++) {
    symbol(&o, name, 0x0e, t->start[k]);
    memcpy(text + name, local, LOCAL);
    name += LOCAL + write_number(text + name + LOCAL, k) + 1;
  }
  for (uint32_t k = 0; k < ROUTINES; k++)
    if (t->routine[k]) {
      const size_t n = strlen(routine_name[k]) + 1;
      symbol(&o, name, 0x0e, t->routine[k]);
      text[name] = '_';
      memcpy(text + name + 1, routine_name[k], n);
      name += 1 + (uint32_t)n;
    }
  for (uint32_t k = 0; k < defined; k++) {
    symbol(&o, name, 0x0f, t->nexported ? t->start[t->nf + k] : t->entry);
    if (!t->nexported) {
      memcpy(text + name, process, sizeof process);
      name += sizeof process;
      continue;
    }
    const Span at = t->p->f[t->exported[k]].name;
    memcpy(text + name, stem, STEM);
    memcpy(text + name + STEM, t->source + at.start, at.end - at.start);
    name += STEM + at.end - at.start + 1;
  }
  for (uint32_t k = 0; k < EXTERNALS; k++) {
    if (!used[k])
      continue;
    const char *system = name_of(k, arm64);
    const size_t n = strlen(system) + 1;
    put(&o, name, 4);
    put(&o, 0x01, 1); /* from elsewhere */
    put(&o, 0, 3);
    put(&o, 0, 8);
    memcpy(text + name, system, n);
    name += (uint32_t)n;
  }
  *out = bytes;
  *size = (size_t)whole;
  return true;
}
