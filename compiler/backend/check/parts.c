/* The values of a function as check.h counts them, worked out here from EryIR
   and its layout alone, and where each window comes from. */
#include "backend/check/witness.h"
#include <string.h>
unsigned wide_count(const Witness *w, unsigned type) {
  if (type >= BUFFER || reference(type))
    return 2;
  if (!is_struct(w->p, type))
    return 1;
  const Shape *s = &w->layout->type[type - TYPE_FIRST];
  return (unsigned)s->leaves + s->buffers;
}
/* A member of a struct: how many values lie before it. */
unsigned member_at(const Witness *w, unsigned type, unsigned member) {
  const Type *d = &w->p->types[type - TYPE_FIRST];
  unsigned n = 0;
  for (unsigned k = 0; k < member && k < d->count; k++)
    n += count_of(w, w->p->field_type[d->first + k]);
  return n;
}
/* The members that a path names, one inside the other. */
static unsigned path_at(const Witness *w, unsigned type, const Place *path) {
  unsigned n = 0;
  for (unsigned k = 0; k < path->n; k++) {
    n += member_at(w, type, path->member[k]);
    type = w->p->field_type[w->p->types[type - TYPE_FIRST].first +
                            path->member[k]];
  }
  return n;
}
bool buffer_at(const Witness *w, unsigned reg, unsigned buffer, uint32_t *v) {
  unsigned type = w->p->ins[reg].type;
  Place path = {0};
  *v = value_at(w, reg);
  if (reference(type))
    return !buffer;
  if (!is_struct(w->p, type) ||
      !find_buffer(w->p, w->layout, type, buffer, &path))
    return false;
  *v += path_at(w, type, &path);
  return true;
}
bool leaf_at(const Witness *w, unsigned reg, unsigned leaf, unsigned member,
             uint32_t *v, unsigned *buffer) {
  unsigned type = w->p->ins[reg].type;
  Place path;
  if (!is_struct(w->p, type) ||
      !find_member(w->p, w->layout, type, leaf, member, &path))
    return false;
  *v = value_at(w, reg) + path_at(w, type, &path);
  *buffer = path.buffer;
  return true;
}
/* Marks which of the values of a type are addresses. */
static void addresses(const Witness *w, unsigned type, unsigned char *is) {
  if (type >= BUFFER || reference(type)) {
    is[0] = 1;
    return;
  }
  if (!is_struct(w->p, type))
    return;
  const Type *d = &w->p->types[type - TYPE_FIRST];
  for (unsigned k = 0; k < d->count; k++) {
    unsigned field = w->p->field_type[d->first + k];
    addresses(w, field, is);
    is += count_of(w, field);
  }
}
/* The register that a window reaches into and which of its buffers. */
static void origin(Witness *w, unsigned r) {
  const Inst *i = &w->p->ins[r];
  uint32_t at = r - w->f->first;
  w->root[at] = at;
  w->window[at] = w->windows[at] = NO_WINDOW;
  if (i->op != SLICE && i->op != BORROW)
    return;
  uint32_t of = i->arg[0] - w->f->first;
  w->part[at] =
      w->p->ins[i->arg[0]].type >= TYPE_FIRST ? i->target : w->part[of];
  w->root[at] = w->root[of];
  w->window[at] = w->windows[w->root[at]];
  w->windows[w->root[at]] = at;
}
/* Every register and slot in order. An operand that is storage comes before its
   use, so what it is made from is known by then. */
uint32_t number_all(Witness *w) {
  const Function *f = w->f;
  uint32_t n = 0;
  w->owners = w->buffers = w->arrays = NO_WINDOW;
  for (unsigned r = f->first; r < f->end; r++) {
    const Inst *i = &w->p->ins[r];
    uint32_t at = r - f->first;
    w->base[at] = n;
    w->address[n] = 0;
    if (i->type <= BOOL) {
      n++;
      continue;
    }
    unsigned count = count_of(w, i->type);
    memset(w->address + n, 0, count);
    addresses(w, i->type, w->address + n);
    n += count;
    w->part[at] = 0;
    if (!reference(i->type) && !is_owner(w->p, w->layout, i->type))
      continue;
    origin(w, r);
    uint32_t *list = i->op == ARRAY || i->op == COPY         ? &w->arrays
                     : i->op == ALLOC                        ? &w->buffers
                     : reference(i->type) && i->type != HEAP ? NULL
                                                             : &w->owners;
    if (i->op == ARRAY || i->op == COPY)
      w->extent[at] =
          i->op == ARRAY ? (uint32_t)i->value : w->extent[i->arg[0] - f->first];
    if (list) {
      w->listed[at] = *list;
      *list = at;
    }
  }
  for (unsigned s = f->slot; s < f->slot_end; s++) {
    unsigned count = count_of(w, w->p->slots[s]);
    w->slot[s - f->slot] = n;
    memset(w->address + n, 0, count);
    n += count;
  }
  return n;
}
