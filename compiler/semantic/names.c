/* Name identities and the items of a module. */
#include "semantic/names.h"
#include <stdlib.h>
#include <string.h>
/* FNV-1a. A source can collide names on purpose, which costs at most a scan of
   the names the limits allow. */
static uint32_t hash(const unsigned char *s, unsigned n) {
  uint32_t h = UINT32_C(2166136261);
  for (unsigned i = 0; i < n; i++)
    h = (h ^ s[i]) * UINT32_C(16777619);
  return h;
}
static bool rehash(Names *t) {
  unsigned slots = t->slots ? 2 * t->slots : 64;
  uint32_t *index = calloc(slots, sizeof *index);
  if (!index)
    return false;
  for (unsigned k = 0; k < t->count; k++) {
    unsigned at = hash(t->name[k].text, t->name[k].length) & (slots - 1);
    while (index[at])
      at = (at + 1) & (slots - 1);
    index[at] = k + 1;
  }
  free(t->index);
  t->index = index;
  t->slots = slots;
  return true;
}
bool intern(Names *t, const unsigned char *text, unsigned length, unsigned *id,
            bool *full) {
  *full = false;
  if (2 * (t->count + 1) > t->slots && !rehash(t))
    return false;
  unsigned at = hash(text, length) & (t->slots - 1);
  for (; t->index[at]; at = (at + 1) & (t->slots - 1)) {
    const Name *n = &t->name[t->index[at] - 1];
    if (n->length == length && !memcmp(n->text, text, length)) {
      *id = t->index[at] - 1;
      return true;
    }
  }
  if (t->count == NAMES) {
    *full = true;
    return false;
  }
  if (!ir_grow((void **)&t->name, &t->cap, t->count + 1, sizeof *t->name))
    return false;
  t->name[t->count] = (Name){text, length};
  *id = t->count++;
  t->index[at] = t->count;
  return true;
}
struct Made {
  Made *next;
  char text[];
};
bool intern_copy(Names *t, const char *text, unsigned *id, bool *full) {
  const size_t length = strlen(text);
  const unsigned before = t->count;
  Made *m = malloc(sizeof *m + length + 1);
  *full = false;
  if (!m)
    return false;
  memcpy(m->text, text, length + 1);
  const bool ok = intern(t, (const unsigned char *)m->text, (unsigned)length,
                         id, full);
  if (!ok || t->count == before) { /* it was there, or cannot be */
    free(m);
    return ok;
  }
  m->next = t->made;
  t->made = m;
  return true;
}
void forget_names(Names *t) {
  while (t->made) {
    Made *next = t->made->next;
    free(t->made);
    t->made = next;
  }
  free(t->name);
  free(t->index);
}
const Item *find_item(const Scope *s, unsigned visible, unsigned name,
                      unsigned kinds) {
  for (unsigned k = 0; k < visible && k < s->count; k++)
    if (s->item[k].name == name && kinds >> s->item[k].kind & 1)
      return &s->item[k];
  return NULL;
}
