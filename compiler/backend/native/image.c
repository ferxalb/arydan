/* A static ELF64 executable for x86-64 Linux, without a linker: the headers on
   a page of their own, which is not mapped, and the text on whole pages from
   0x401000, every link resolved, with int3 to the end of the last page. There
   are no sections, symbols or data. Like the object it is written byte by byte
   and says nothing of the host. check/object.c compares each byte of it with
   the object. */
#include "backend/native/native.h"
#include <stdlib.h>
#include <string.h>
enum { PAGE = 4096, BASE = 0x401000, EHDR = 64, PHDR = 56 };
static void put(unsigned char *at, uint64_t v, unsigned bytes) {
  for (unsigned k = 0; k < bytes; k++)
    at[k] = (unsigned char)(v >> (8 * k));
}
bool write_image(const Text *t, unsigned char **out, size_t *size) {
  /* The text is below 2^28 bytes. */
  const uint32_t pages = (t->size + PAGE - 1) / PAGE * PAGE;
  unsigned char *bytes = calloc(1, (size_t)PAGE + pages);
  if (!bytes)
    return false;
  static const unsigned char ident[16] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
  memcpy(bytes, ident, sizeof ident);
  put(bytes + 16, 2, 2);  /* it runs where it says */
  put(bytes + 18, 62, 2); /* x86-64 */
  put(bytes + 20, 1, 4);
  put(bytes + 24, BASE + (uint64_t)t->entry, 8);
  put(bytes + 32, EHDR, 8);
  put(bytes + 52, EHDR, 2);
  put(bytes + 54, PHDR, 2);
  put(bytes + 56, 2, 2);
  unsigned char *code = bytes + EHDR, *stack = code + PHDR;
  put(code, 1, 4);     /* mapped, */
  put(code + 4, 5, 4); /* to be read and run, */
  put(code + 8, PAGE, 8);
  put(code + 16, BASE, 8);
  put(code + 24, BASE, 8);
  put(code + 32, pages, 8);
  put(code + 40, pages, 8);
  put(code + 48, PAGE, 8);
  put(stack, 0x6474e551, 4); /* and a stack that does not run */
  put(stack + 4, 6, 4);
  put(stack + 48, 16, 8);
  unsigned char *text = bytes + PAGE;
  memcpy(text, t->text, t->size);
  memset(text + t->size, 0xcc, pages - t->size);
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    const uint32_t to = l->target < t->nf ? t->start[l->target]
                                          : t->routine[UINT32_MAX - l->target];
    put(text + l->at, (uint64_t)to - l->at - 4, 4);
  }
  *out = bytes;
  *size = (size_t)PAGE + pages;
  return true;
}
