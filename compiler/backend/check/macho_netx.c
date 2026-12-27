/* Independent Mach-O executable verifier for macOS programs, on x86-64 and on
   ARM64, that link the precompiled std::netx runtime library (libery_netx.a).
   Preserves all strict invariants for non-netx programs (which stay in
   macho.c) while verifying:
   - Exact Mach-O 64-bit executable header and flags of the object's processor.
   - A code signature on ARM64, which the kernel checks and nothing here reads.
   - Strict load-command allowlist (no LC_RPATH, no weak/reexport dylibs).
   - Strict dylib allowlist (libSystem, CoreFoundation, Security only).
   - Contiguous page-aligned segments with NO writable+executable segment.
   - LC_MAIN entry matches _main inside unit.o's verified text.
   - unit.o's __text bytes match byte-for-byte outside relocation slots.
   - Every libSystem relocation calls a __stubs entry bound to the exact symbol
     name in libSystem.B.dylib via chained fixups.
   - Every NETX relocation calls strictly inside the runtime's __text range AND
     matches the exact n_value of its symbol name in LC_SYMTAB. */
#include "backend/check/check.h"
#include <string.h>

typedef struct {
  const unsigned char *at;
  size_t n;
} File;

static uint64_t uget(const File *f, uint64_t at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)f->at[at + k] << (8 * k);
  return v;
}
static bool uwithin(const File *f, uint64_t at, uint64_t n) {
  return at <= f->n && n <= f->n - at;
}
static bool uempty(const File *f, uint64_t at, uint64_t end) {
  for (; at < end; at++)
    if (f->at[at])
      return false;
  return true;
}
static bool ucalled(const File *f, uint64_t at, const char *want) {
  const size_t n = strlen(want);
  return !memcmp(f->at + at, want, n) && uempty(f, at + n, at + 16);
}
static bool ustring(const File *f, uint64_t at, uint64_t limit, uint64_t *end) {
  while (at < limit && f->at[at])
    at++;
  *end = at + 1;
  return at < limit;
}

static const char *ext_name(uint32_t external, bool arm64) {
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
    return arm64 ? "_fstat" : "_fstat$INODE64";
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

static bool approved_dylib(const char *path, int *is_libsystem) {
  static const char sys[] = "/usr/lib/libSystem.B.dylib";
  static const char cf[] =
      "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/"
      "CoreFoundation";
  static const char sec[] =
      "/System/Library/Frameworks/Security.framework/Versions/A/Security";
  *is_libsystem = 0;
  if (!strcmp(path, sys)) {
    *is_libsystem = 1;
    return true;
  }
  return !strcmp(path, cf) || !strcmp(path, sec);
}

/* Minimal relocatable Mach-O reader for unit.o. */
enum {
  HDR = 32,
  SEG = 72,
  SECT = 80,
  RELOC = 8,
  SYM = 16,
  PTR = 8
};
typedef struct {
  File f;
  uint64_t text, size, links, symbols, strings;
  uint32_t nlinks, local, defined, undefined;
  uint32_t external[EXTERNALS];
  bool arm64;
} Obj;

static bool read_obj(Obj *o, const unsigned char *bytes, size_t size) {
  enum { CMDS = SEG + SECT + 24 + 24 + 80, TEXT = 320 };
  *o = (Obj){.f = {bytes, size}, .text = TEXT};
  const File *f = &o->f;
  if (size < TEXT || size > UINT32_MAX)
    return false;
  o->arm64 = uget(f, 4, 4) == 0x0100000c;
  if (uget(f, 0, 4) != 0xfeedfacf ||
      uget(f, 4, 4) != (o->arm64 ? 0x0100000c : 0x01000007) ||
      uget(f, 8, 4) != (o->arm64 ? 0 : 3) || uget(f, 12, 4) != 1 || uget(f, 16, 4) != 4 ||
      uget(f, 20, 4) != CMDS)
    return false;
  const uint64_t part = HDR + SEG, symtab = part + SECT + 24,
                 dysymtab = symtab + 24;
  o->size = uget(f, HDR + 32, 8);
  if (!uwithin(f, TEXT, o->size))
    return false;
  o->nlinks = (uint32_t)uget(f, part + 60, 4);
  o->local = (uint32_t)uget(f, dysymtab + 12, 4);
  o->defined = (uint32_t)uget(f, dysymtab + 20, 4);
  o->undefined = (uint32_t)uget(f, dysymtab + 28, 4);
  if (o->nlinks > o->size || o->local > PROGRAM_FUNCS + ROUTINES ||
      o->defined != 1 || o->undefined > EXTERNALS)
    return false;
  const uint64_t count = (uint64_t)o->local + o->defined + o->undefined,
                 end = TEXT + o->size;
  o->links = (end + 15) / 16 * 16;
  o->symbols = o->links + (uint64_t)o->nlinks * RELOC;
  o->strings = o->symbols + count * SYM;
  if (o->strings >= size || bytes[o->strings])
    return false;
  uint64_t name = o->strings + 1;
  for (uint32_t k = 0; k < count; k++) {
    const uint64_t s = o->symbols + (uint64_t)k * SYM;
    const bool here = k < o->local + o->defined;
    uint64_t past;
    if (uget(f, s, 4) != name - o->strings || !ustring(f, name, size, &past))
      return false;
    if (!here) {
      const uint32_t j = k - o->local - o->defined;
      uint32_t e = j ? o->external[j - 1] + 1 : 0;
      while (e < EXTERNALS && strcmp(ext_name(e, o->arm64), (const char *)bytes + name))
        e++;
      if (e == EXTERNALS)
        return false;
      o->external[j] = e;
    }
    name = past;
  }
  return name == size;
}

static bool find_sym_value(const File *f, uint64_t symoff, uint32_t nsyms,
                           uint64_t stroff, uint64_t strsize, const char *want,
                           uint64_t *val) {
  if (!uwithin(f, symoff, (uint64_t)nsyms * SYM) ||
      !uwithin(f, stroff, strsize))
    return false;
  for (uint32_t k = 0; k < nsyms; k++) {
    const uint64_t s = symoff + (uint64_t)k * SYM;
    const uint64_t strx = uget(f, s, 4);
    const unsigned type = (unsigned)uget(f, s + 4, 1);
    if ((type & 0x0e) != 0x0e || strx >= strsize)
      continue;
    uint64_t past;
    if (!ustring(f, stroff + strx, stroff + strsize, &past))
      continue;
    if (!strcmp((const char *)f->at + stroff + strx, want)) {
      *val = uget(f, s + 8, 8);
      return true;
    }
  }
  return false;
}

typedef struct {
  uint64_t vmaddr, fileoff, vmsize, filesize;
  uint32_t maxprot, initprot, nsects, flags;
} SegInfo;

static bool lookup_fixup_import(const File *f, uint64_t fix_at, uint64_t fix_sz,
                                uint64_t slot_val, uint32_t n_dylibs,
                                uint32_t *lib_ord, const char **name) {
  if (!uwithin(f, fix_at, fix_sz) || fix_sz < 28)
    return false;
  const uint32_t imp_off = (uint32_t)uget(f, fix_at + 8, 4),
                 sym_off = (uint32_t)uget(f, fix_at + 12, 4),
                 imp_cnt = (uint32_t)uget(f, fix_at + 16, 4),
                 imp_fmt = (uint32_t)uget(f, fix_at + 20, 4);
  if (imp_fmt != 1 || imp_off > fix_sz || sym_off >= fix_sz ||
      imp_cnt > (fix_sz - imp_off) / 4)
    return false;
  /* Chained bind (DYLD_CHAINED_PTR_64 / _OFFSET): bit 63 = bind. Bits 24 to 50
     are what the loader adds to the address, and nothing: 0. */
  if (!(slot_val >> 63) || slot_val >> 24 & 0x7ffffff)
    return false;
  const uint32_t ordinal = (uint32_t)(slot_val & 0xffffffu);
  if (ordinal >= imp_cnt)
    return false;
  const uint32_t rec = (uint32_t)uget(f, fix_at + imp_off + 4 * ordinal, 4);
  const uint32_t lib = rec & 0xffu;
  const uint32_t name_off = rec >> 9;
  if (lib == 0 || lib > n_dylibs || name_off >= fix_sz - sym_off)
    return false;
  uint64_t past;
  if (!ustring(f, fix_at + sym_off + name_off, fix_at + fix_sz, &past))
    return false;
  *lib_ord = lib;
  *name = (const char *)f->at + fix_at + sym_off + name_off;
  return true;
}

/* Where the call of the system or of the runtime at `at` leads in the file, if
   the instruction there is one. A field of x86-64 is a distance behind the
   opcode, which is a byte of the object, and ARM64 has the whole of a bl. */
static bool call_target(const File *f, bool arm64, uint64_t at, uint64_t *to) {
  const uint32_t field = (uint32_t)uget(f, at, 4);
  if (!arm64) {
    *to = (uint64_t)((int64_t)at + 4 + (int32_t)field);
    return true;
  }
  int64_t words = field & 0x3ffffff;
  if (words >> 25)
    words -= 1 << 26;
  *to = (uint64_t)((int64_t)at + 4 * words);
  return field >> 26 == 0x25 && at % 4 == 0;
}
/* The address of the pointer that the jump at `at` goes through, if there is
   one: jmp *distance(%rip), or adrp x16; ldr x16, [x16, offset]; br x16. */
static bool jump_pointer(const File *f, bool arm64, uint64_t at,
                         uint64_t address, uint64_t *to) {
  if (!arm64) {
    *to = (uint64_t)((int64_t)address + 6 + (int32_t)uget(f, at + 2, 4));
    return uget(f, at, 2) == 0x25ff;
  }
  const uint32_t page = (uint32_t)uget(f, at, 4),
                 load = (uint32_t)uget(f, at + 4, 4);
  int64_t pages = (int64_t)((page >> 5 & 0x7ffff) << 2 | (page >> 29 & 3));
  if (pages >> 20)
    pages -= 1 << 21;
  *to = (uint64_t)((int64_t)(address & ~UINT64_C(0xfff)) + pages * 4096 +
                   (int64_t)(load >> 10 & 0xfff) * 8);
  return (page & 0x9f00001f) == 0x90000010 &&
         (load & 0xffc003ff) == 0xf9400210 &&
         uget(f, at + 8, 4) == 0xd61f0200;
}

bool witness_macho_netx_image(const unsigned char *object, size_t object_size,
                              const unsigned char *bytes, size_t size) {
  Obj o;
  if (!read_obj(&o, object, object_size))
    return false;
  const uint32_t PAGE = o.arm64 ? 16384 : 4096, STUB = o.arm64 ? 12 : 6;
  const uint64_t entry_off =
      uget(&o.f, o.symbols + (uint64_t)o.local * SYM + 8, 8);
  const uint64_t entry_str =
      o.strings + uget(&o.f, o.symbols + (uint64_t)o.local * SYM, 4);
  if (entry_str >= object_size ||
      strcmp((const char *)object + entry_str, "_main") != 0)
    return false;

  const File f = {bytes, size};
  if (size < HDR || size > UINT32_MAX || uget(&f, 0, 4) != 0xfeedfacf ||
      uget(&f, 4, 4) != (o.arm64 ? 0x0100000c : 0x01000007) ||
      uget(&f, 8, 4) != (o.arm64 ? 0 : 3) ||
      uget(&f, 12, 4) != 2 || uget(&f, 24, 4) != 0x200085 ||
      uget(&f, 28, 4) != 0)
    return false;

  const uint64_t ncmds = uget(&f, 16, 4), cmd_end = HDR + uget(&f, 20, 4);
  if (ncmds > 64 || cmd_end > size)
    return false;

  SegInfo segs[8];
  unsigned nsegs = 0;
  /* Where the kernel maps the code and the pointers. */
  const SegInfo *code = NULL, *consts = NULL;
  uint64_t text_at = 0, text_sz = 0, text_vm = 0;
  uint64_t stubs_at = 0, stubs_sz = 0;
  uint64_t got_at = 0, got_sz = 0, got_vm = 0;
  uint64_t fix_at = 0, fix_sz = 0;
  uint64_t sym_off = 0, str_off = 0, str_sz = 0;
  uint32_t nsyms = 0;
  uint64_t main_off = 0;
  bool have_main = false, have_dylinker = false, have_fixups = false;
  bool have_symtab = false, have_signature = false;
  uint32_t n_dylibs = 0, libsystem_ord = 0;
  uint64_t linkedit_off = 0, linkedit_end = 0;
  uint64_t link_ranges[8][2];
  unsigned nlink_ranges = 0;

  uint64_t at = HDR;
  for (uint64_t k = 0; k < ncmds; k++) {
    if (cmd_end - at < 8)
      return false;
    const uint32_t cmd = (uint32_t)uget(&f, at, 4),
                   len = (uint32_t)uget(&f, at + 4, 4);
    if (len < 16 || len % 8 || len > cmd_end - at)
      return false;
    switch (cmd) {
    case 0x19: { /* LC_SEGMENT_64 */
      if (nsegs >= 8 || len < SEG)
        return false;
      SegInfo s = {.vmaddr = uget(&f, at + 24, 8),
                   .vmsize = uget(&f, at + 32, 8),
                   .fileoff = uget(&f, at + 40, 8),
                   .filesize = uget(&f, at + 48, 8),
                   .maxprot = (uint32_t)uget(&f, at + 56, 4),
                   .initprot = (uint32_t)uget(&f, at + 60, 4),
                   .nsects = (uint32_t)uget(&f, at + 64, 4),
                   .flags = (uint32_t)uget(&f, at + 68, 4)};
      if (len != SEG + (uint64_t)s.nsects * SECT)
        return false;
      /* Never allow writable + executable memory in any segment. */
      if ((s.initprot & 6) == 6 || (s.maxprot & 6) == 6)
        return false;
      if (s.vmsize % PAGE || (s.filesize && !uwithin(&f, s.fileoff, s.filesize)))
        return false;
      if (ucalled(&f, at + 8, "__PAGEZERO")) {
        if (s.vmaddr != 0 || s.filesize != 0 || s.initprot || s.maxprot)
          return false;
      } else if (ucalled(&f, at + 8, "__TEXT")) {
        if (code || s.initprot != 5 || s.maxprot != 5 || s.fileoff != 0)
          return false;
        code = &segs[nsegs];
        for (uint32_t j = 0; j < s.nsects; j++) {
          const uint64_t c = at + SEG + (uint64_t)j * SECT;
          if (ucalled(&f, c, "__text")) {
            text_vm = uget(&f, c + 32, 8);
            text_sz = uget(&f, c + 40, 8);
            text_at = uget(&f, c + 48, 4);
          } else if (ucalled(&f, c, "__stubs")) {
            stubs_sz = uget(&f, c + 40, 8);
            stubs_at = uget(&f, c + 48, 4);
          }
        }
      } else if (ucalled(&f, at + 8, "__DATA_CONST")) {
        if (consts || s.initprot != 3 || s.maxprot != 3 || s.flags != 0x10)
          return false;
        consts = &segs[nsegs];
        for (uint32_t j = 0; j < s.nsects; j++) {
          const uint64_t c = at + SEG + (uint64_t)j * SECT;
          if (ucalled(&f, c, "__got")) {
            got_vm = uget(&f, c + 32, 8);
            got_sz = uget(&f, c + 40, 8);
            got_at = uget(&f, c + 48, 4);
          }
        }
      } else if (ucalled(&f, at + 8, "__DATA")) {
        if (s.initprot != 3 || s.maxprot != 3)
          return false;
      } else if (ucalled(&f, at + 8, "__LINKEDIT")) {
        if (s.initprot != 1 || s.maxprot != 1)
          return false;
        linkedit_off = s.fileoff;
        linkedit_end = s.fileoff + s.filesize;
      } else
        return false;
      segs[nsegs++] = s;
      break;
    }
    case 0xe: { /* LC_LOAD_DYLINKER */
      const uint32_t off = (uint32_t)uget(&f, at + 8, 4);
      uint64_t past;
      if (have_dylinker || off < 12 || off >= len ||
          !ustring(&f, at + off, at + len, &past) ||
          strcmp((const char *)bytes + at + off, "/usr/lib/dyld") != 0)
        return false;
      have_dylinker = true;
      break;
    }
    case 0xc: { /* LC_LOAD_DYLIB */
      const uint32_t off = (uint32_t)uget(&f, at + 8, 4);
      uint64_t past;
      int is_sys = 0;
      if (len < 24 || off < 24 || off >= len ||
          !ustring(&f, at + off, at + len, &past) ||
          !approved_dylib((const char *)bytes + at + off, &is_sys))
        return false;
      n_dylibs++;
      if (is_sys) {
        if (libsystem_ord)
          return false;
        libsystem_ord = n_dylibs;
      }
      break;
    }
    case 0x80000028u: /* LC_MAIN */
      if (have_main || len != 24 || uget(&f, at + 16, 8) != 0)
        return false;
      main_off = uget(&f, at + 8, 8);
      have_main = true;
      break;
    case 0x80000034u: /* LC_DYLD_CHAINED_FIXUPS */
      if (have_fixups || len != 16)
        return false;
      fix_at = uget(&f, at + 8, 4);
      fix_sz = uget(&f, at + 12, 4);
      if (nlink_ranges < 8) {
        link_ranges[nlink_ranges][0] = fix_at;
        link_ranges[nlink_ranges++][1] = fix_sz;
      }
      have_fixups = true;
      break;
    case 2: /* LC_SYMTAB */
      if (have_symtab || len != 24)
        return false;
      sym_off = uget(&f, at + 8, 4);
      nsyms = (uint32_t)uget(&f, at + 12, 4);
      str_off = uget(&f, at + 16, 4);
      str_sz = uget(&f, at + 20, 4);
      if (nlink_ranges < 8) {
        link_ranges[nlink_ranges][0] = sym_off;
        link_ranges[nlink_ranges++][1] = (uint64_t)nsyms * SYM;
      }
      if (nlink_ranges < 8) {
        link_ranges[nlink_ranges][0] = str_off;
        link_ranges[nlink_ranges++][1] = str_sz;
      }
      have_symtab = true;
      break;
    case 0x80000033u: /* LC_DYLD_EXPORTS_TRIE */
    case 0x26:        /* LC_FUNCTION_STARTS */
    case 0x29:        /* LC_DATA_IN_CODE */
    case 0x1d:        /* LC_CODE_SIGNATURE */
      if (len != 16 || (cmd == 0x1d && have_signature))
        return false;
      have_signature |= cmd == 0x1d;
      if (nlink_ranges < 8) {
        link_ranges[nlink_ranges][0] = uget(&f, at + 8, 4);
        link_ranges[nlink_ranges++][1] = uget(&f, at + 12, 4);
      }
      break;
    case 0xb:  /* LC_DYSYMTAB */
    case 0x1b: /* LC_UUID */
    case 0x32: /* LC_BUILD_VERSION */
    case 0x2a: /* LC_SOURCE_VERSION */
      break;
    default:
      return false;
    }
    at += len;
  }
  if (at != cmd_end || !have_dylinker || !have_main || !have_fixups ||
      !have_symtab || (o.arm64 && !have_signature) || !libsystem_ord || !text_at || !text_sz || !linkedit_off)
    return false;
  /* All linkedit data commands must lie strictly within __LINKEDIT. */
  for (unsigned k = 0; k < nlink_ranges; k++)
    if (link_ranges[k][0] < linkedit_off ||
        link_ranges[k][0] > linkedit_end ||
        link_ranges[k][1] > linkedit_end - link_ranges[k][0])
      return false;
  /* Segments must be contiguous and non-overlapping in virtual memory. */
  for (unsigned k = 1; k < nsegs; k++)
    if (segs[k].vmaddr != segs[k - 1].vmaddr + segs[k - 1].vmsize)
      return false;
  /* What a section says of its address is for tools. It has to be where the
     segment puts these bytes. */
  if (!code || !consts || text_vm != code->vmaddr + text_at ||
      text_at > code->filesize || text_sz > code->filesize - text_at ||
      stubs_at > code->filesize || stubs_sz > code->filesize - stubs_at ||
      got_at < consts->fileoff || got_at - consts->fileoff > consts->filesize ||
      got_sz > consts->filesize - (got_at - consts->fileoff) ||
      got_vm != consts->vmaddr + (got_at - consts->fileoff))
    return false;
  if (text_sz < o.size || text_at < cmd_end || !uwithin(&f, text_at, text_sz) ||
      main_off != text_at + entry_off)
    return false;
  if (!uwithin(&f, stubs_at, stubs_sz) || stubs_sz % STUB ||
      !uwithin(&f, got_at, got_sz) || got_sz % PTR)
    return false;

  /* Verify unit.o's __text matches byte-for-byte outside relocation slots,
     and every relocation targets its exact approved import or netx symbol. */
  const uint64_t text_base = text_vm - text_at;
  uint32_t done = 0;
  for (uint32_t k = 0; k < o.nlinks; k++) {
    const uint64_t r = o.links + (uint64_t)k * RELOC;
    const uint32_t rel_at = (uint32_t)uget(&o.f, r, 4);
    const uint64_t what = uget(&o.f, r + 4, 4);
    const uint32_t sym_idx = (uint32_t)what & 0xffffffu;
    if (what >> 24 != 0x2d || sym_idx < o.local + o.defined ||
        sym_idx - o.local - o.defined >= o.undefined || o.size < 4 ||
        rel_at > o.size - 4 || rel_at < done ||
        uget(&o.f, o.text + rel_at, 4) != (o.arm64 ? 0x94000000 : 0) ||
        memcmp(object + o.text + done, bytes + text_at + done, rel_at - done))
      return false;
    done = rel_at + 4;
    const uint32_t ext = o.external[sym_idx - o.local - o.defined];
    uint64_t target, got_vm_to;
    const char *want = ext_name(ext, o.arm64);
    if (!want || !call_target(&f, o.arm64, text_at + rel_at, &target))
      return false;
    if (is_external_netx(ext)) {
      /* Must jump strictly into the linked runtime's __text range and match
         the exact symbol address from LC_SYMTAB. */
      uint64_t sym_val = 0;
      if (target < text_at + o.size || target >= text_at + text_sz ||
          !find_sym_value(&f, sym_off, nsyms, str_off, str_sz, want,
                          &sym_val) ||
          sym_val != text_base + target)
        return false;
    } else {
      /* Must call a __stubs entry jumping through __got to libSystem.B.dylib
         bound to the exact expected symbol name. */
      if (target < stubs_at || target - stubs_at >= stubs_sz ||
          (target - stubs_at) % STUB ||
          !jump_pointer(&f, o.arm64, target, text_base + target, &got_vm_to))
        return false;
      if (got_vm_to < got_vm || got_vm_to - got_vm >= got_sz ||
          (got_vm_to - got_vm) % PTR)
        return false;
      const uint64_t slot_off = got_at + (got_vm_to - got_vm);
      const uint64_t slot_val = uget(&f, slot_off, PTR);
      uint32_t ord = 0;
      const char *imp_name = NULL;
      if (!lookup_fixup_import(&f, fix_at, fix_sz, slot_val, n_dylibs, &ord,
                               &imp_name) ||
          ord != libsystem_ord || strcmp(imp_name, want) != 0)
        return false;
    }
  }
  return !memcmp(object + o.text + done, bytes + text_at + done, o.size - done);
}
