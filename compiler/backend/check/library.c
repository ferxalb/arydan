/* The entries of a library, read back, those for x86-64 here and those for
   ARM64 by library_arm64.c. Which functions have one is decided here again from
   EryIR. Then the bytes that an entry has to have follow from the types of its
   function alone, so they are written down once more, instruction by
   instruction, and compared. The code that makes them is not consulted, and
   docs/internals/native.md states what both follow. */
#include "backend/check/check.h"
#include <string.h>
typedef struct {
  const unsigned char *at;
  uint32_t left;
  bool ok;
} Reader;
/* The next bytes are these. */
static void is(Reader *r, uint32_t n, const unsigned char *want) {
  if (!r->ok || r->left < n || memcmp(r->at, want, n)) {
    r->ok = false;
    return;
  }
  r->at += n;
  r->left -= n;
}
#define IS(r, ...)                                                             \
  is(r, sizeof(unsigned char[]){__VA_ARGS__}, (unsigned char[]){__VA_ARGS__})
static void is32(Reader *r, uint32_t v) {
  is(r, 4,
     (unsigned char[]){(unsigned char)v, (unsigned char)(v >> 8),
                       (unsigned char)(v >> 16), (unsigned char)(v >> 24)});
}
/* Where C puts the integers of a call: six registers and then the stack. There
   they are 8 bytes each behind the return address, six saved registers and the
   312 bytes of the entry, which r15 is at the bottom of. */
enum { REGISTERS = 6, FIRST_ON_STACK = 312 + 48 + 8 };
static uint32_t on_stack(unsigned word) {
  return FIRST_ON_STACK + 8 * (word - REGISTERS);
}
/* What makes a whole register of an argument in one, by word. Empty if all 64
   bits count. */
typedef struct {
  unsigned char n, bytes[4];
} Short;
static Short in_register(unsigned type, unsigned word) {
  /* rdi rsi rdx rcx r8 r9: the byte that names one as both operands. */
  static const unsigned char both[REGISTERS] = {0xff, 0xf6, 0xd2,
                                                0xc9, 0xc0, 0xc9};
  const bool high = word >= 4, low = word < 2;
  const unsigned char m = both[word], x = high ? 0x45 : 0x40,
                      w = high ? 0x4d : 0x48;
  switch (type) {
  case U8:
    return high || low ? (Short){4, {x, 0x0f, 0xb6, m}}
                       : (Short){3, {0x0f, 0xb6, m}};
  case U16:
    return high ? (Short){4, {x, 0x0f, 0xb7, m}} : (Short){3, {0x0f, 0xb7, m}};
  case BOOL:
  case U32:
    return high ? (Short){3, {x, 0x8b, m}} : (Short){2, {0x8b, m}};
  case I8:
    return (Short){4, {w, 0x0f, 0xbe, m}};
  case I16:
    return (Short){4, {w, 0x0f, 0xbf, m}};
  case I32:
    return (Short){3, {w, 0x63, m}};
  default:
    return (Short){0};
  }
}
/* The same into rax for one on the stack, before its distance from r15. */
static Short to_rax(unsigned type) {
  switch (type) {
  case U8:
    return (Short){4, {0x41, 0x0f, 0xb6, 0x87}};
  case U16:
    return (Short){4, {0x41, 0x0f, 0xb7, 0x87}};
  case BOOL:
  case U32:
    return (Short){3, {0x41, 0x8b, 0x87}};
  case I8:
    return (Short){4, {0x49, 0x0f, 0xbe, 0x87}};
  case I16:
    return (Short){4, {0x49, 0x0f, 0xbf, 0x87}};
  case I32:
    return (Short){3, {0x49, 0x63, 0x87}};
  default:
    return (Short){3, {0x49, 0x8b, 0x87}};
  }
}
/* A distance that a link fills in, the next one there is. */
static void is_link(Reader *r, const Text *t, uint32_t *link, uint32_t target) {
  const Link *l = &t->links[*link];
  if (!r->ok || *link >= t->nlinks || l->target != target ||
      l->at != (uint32_t)(r->at - t->text))
    r->ok = false;
  is32(r, 0);
  ++*link;
}
static bool leads(const Text *t, uint32_t k, uint32_t *link) {
  const IR *p = t->p;
  const Function *f = &p->f[t->exported[k]];
  const uint32_t start = t->start[t->nf + k], end = t->end[t->nf + k];
  if (start > end || end > t->entry)
    return false;
  Reader r = {t->text + start, end - start, true};
  /* What each word is, and where the jump behind a check of a length has its
     distance. */
  unsigned char word[2 * ARGS + 1];
  const unsigned char *check[ARGS];
  unsigned words = 0, slices = 0;
  IS(&r, 0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57);
  IS(&r, 0x48, 0x81, 0xec, 0x38, 0x01, 0, 0); /* rsp -= 312 */
  IS(&r, 0x49, 0x89, 0xe7, 0x31, 0xc0);       /* r15 = rsp, rax = 0 */
  IS(&r, 0x49, 0x89, 0x07, 0x49, 0x89, 0x47, 8, 0x49, 0x89, 0x47, 16, 0x49,
     0x89, 0x47, 24, 0x49, 0x89, 0x47, 32);
  for (unsigned x = 0; x < f->arity; x++) {
    const unsigned type = p->ins[f->first + x].type;
    if (type != VIEW && type != LOAN) {
      word[words++] = (unsigned char)type;
      continue;
    }
    word[words] = word[words + 1] = U64;
    const unsigned length = words + 1;
    words += 2;
    /* A comparison with 1048576. */
    static const unsigned char names[REGISTERS][3] = {
        {0x48, 0x81, 0xff}, {0x48, 0x81, 0xfe}, {0x48, 0x81, 0xfa},
        {0x48, 0x81, 0xf9}, {0x49, 0x81, 0xf8}, {0x49, 0x81, 0xf9}};
    if (length < REGISTERS)
      is(&r, 3, names[length]);
    else {
      IS(&r, 0x49, 0x81, 0xbf);
      is32(&r, on_stack(length));
    }
    is32(&r, 1048576);
    IS(&r, 0x0f, 0x87); /* above, without a sign */
    if (r.left < 4)
      return false;
    check[slices++] = r.at;
    r.at += 4;
    r.left -= 4;
  }
  const bool result = f->returns != UNIT;
  if (result && words < REGISTERS) {
    static const unsigned char names[REGISTERS][3] = {
        {0x49, 0x89, 0xbf}, {0x49, 0x89, 0xb7}, {0x49, 0x89, 0x97},
        {0x49, 0x89, 0x8f}, {0x4d, 0x89, 0x87}, {0x4d, 0x89, 0x8f}};
    is(&r, 3, names[words]);
    is32(&r, 304);
  } else if (result) {
    IS(&r, 0x49, 0x8b, 0x87);
    is32(&r, on_stack(words));
    IS(&r, 0x49, 0x89, 0x87);
    is32(&r, 304);
  }
  if (words > REGISTERS && words % 2)
    IS(&r, 0x6a, 0);
  for (unsigned x = words; x > REGISTERS; x--) {
    const Short s = to_rax(word[x - 1]);
    is(&r, s.n, s.bytes);
    is32(&r, on_stack(x - 1));
    if (word[x - 1] == BOOL)
      IS(&r, 0x83, 0xe0, 1);
    IS(&r, 0x50);
  }
  for (unsigned x = 0; x < words && x < REGISTERS; x++) {
    const Short s = in_register(word[x], x);
    is(&r, s.n, s.bytes);
    static const unsigned char lowest[REGISTERS] = {0xe7, 0xe6, 0xe2,
                                                    0xe1, 0xe0, 0xe1};
    if (word[x] == BOOL && x >= 4)
      IS(&r, 0x41, 0x83, lowest[x], 1);
    else if (word[x] == BOOL)
      IS(&r, 0x83, lowest[x], 1);
  }
  IS(&r, 0xe8);
  is_link(&r, t, link, t->exported[k]);
  if (words > REGISTERS)
    IS(&r, 0x4c, 0x89, 0xfc); /* rsp = r15 */
  if (result) {
    IS(&r, 0x49, 0x8b, 0x8f, 0x30, 0x01, 0, 0);
    switch (f->returns) {
    case BOOL:
    case U8:
    case I8:
      IS(&r, 0x88, 0x01);
      break;
    case U16:
    case I16:
      IS(&r, 0x66, 0x89, 0x01);
      break;
    case U32:
    case I32:
      IS(&r, 0x89, 0x01);
      break;
    default:
      IS(&r, 0x48, 0x89, 0x01);
    }
  }
  IS(&r, 0xe9);
  is_link(&r, t, link, LINK_ROUTINE(ROUTINE_RETURN));
  if (!slices)
    return r.ok && !r.left;
  const unsigned char *refusal = r.at;
  IS(&r, 0xbf);
  is32(&r, 410u << 20);
  IS(&r, 0x31, 0xf6, 0xe9);
  is_link(&r, t, link, LINK_TRAP);
  for (unsigned x = 0; x < slices && r.ok; x++) {
    Reader jump = {check[x], 4, true};
    is32(&jump, (uint32_t)(refusal - check[x] - 4));
    r.ok = jump.ok;
  }
  return r.ok && !r.left;
}
/* Whether C can hand over a value of this type, alone or in a slice. */
static bool plain(unsigned type, bool slice) {
  return (type == BOOL && !slice) || is_integer(type);
}
static bool callable(const IR *p, const Function *f) {
  if (f->arity > ARGS || f->elem ||
      !(f->returns == UNIT || plain(f->returns, false)))
    return false;
  for (unsigned x = 0; x < f->arity; x++) {
    const Inst *i = &p->ins[f->first + x];
    const bool slice = i->type == VIEW || i->type == LOAN;
    if (i->op != PARAM || !plain(slice ? i->elem : i->type, slice))
      return false;
  }
  return true;
}
bool witness_exports(const Text *t) {
  const IR *p = t->p;
  if (!p || t->nf != p->nf || t->main_id != p->main_id)
    return false;
  /* No entry ends after the runtime begins, so with this none is read that lies
     outside of the text, whatever its place is said to be. */
  if (t->entry > t->size)
    return false;
  uint32_t have = 0, link = 0;
  while (link < t->nlinks && t->links[link].at < t->start[t->nf])
    link++;
  for (uint32_t k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    if (k == p->main_id || !f->shared || f->specialized ||
        f->module != p->f[p->main_id].module)
      continue;
    if (have >= t->nexported || t->exported[have] != k || !callable(p, f) ||
        f->name.start >= f->name.end || f->name.end > t->source_bytes ||
        !(t->isa == ISA_AARCH64 ? witness_entry_arm64 : leads)(t, have, &link))
      return false;
    have++;
  }
  /* Nothing is left but what the runtime calls, which witness_runtime knows. */
  return have == t->nexported &&
         (link == t->nlinks || t->links[link].at >= t->entry);
}
