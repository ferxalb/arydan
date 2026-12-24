#include "ir/internal.h"
#include <string.h>
/* Declaration-order layout with natural alignment. It never consults the host's
   struct layout, so every host computes the same numbers. */
Shape shape_of(const IR *p, const Layout *l, unsigned t) {
  const Type *d = declared(p, t);
  if (d && d->kind == STRUCT)
    return l->type[t - TYPE_FIRST];
  if (t >= BUFFER)
    return (Shape){.size = is_primitive(t - BUFFER) ? HANDLE_BYTES : 0,
                   .leaves = 1,
                   .align = 8,
                   .buffers = 1};
  unsigned bytes = type_bytes(d ? d->backing : t);
  return (Shape){
      .size = (uint16_t)bytes, .leaves = 1, .align = (unsigned char)bytes};
}
static unsigned align_up(unsigned n, unsigned align) {
  return (n + align - 1) / align * align;
}
LayoutFault layout_type(const IR *p, unsigned k, Layout *l) {
  const Type *t = &p->types[k];
  if (t->kind != STRUCT) {
    l->type[k] = shape_of(p, l, TYPE_FIRST + k);
    return LAYOUT_OK;
  }
  if (t->count > MEMBERS || t->first + t->count > FIELDS)
    return LAYOUT_FIELD;
  unsigned size = 0, leaves = 0, align = 1, depth = 1, buffers = 0;
  for (unsigned j = t->first; j < (unsigned)t->first + t->count; j++) {
    unsigned type = p->field_type[j];
    /* Only earlier declarations, so no layout can contain itself. */
    if (type < BUFFER && !is_primitive(type) &&
        !(type >= TYPE_FIRST && type < TYPE_FIRST + k && declared(p, type)))
      return LAYOUT_FIELD;
    Shape s = shape_of(p, l, type);
    if (!s.size)
      return LAYOUT_FIELD;
    size = align_up(size, s.align);
    l->offset[j] = (uint16_t)size;
    l->leaf[j] = (uint16_t)leaves;
    l->buffer[j] = (unsigned char)buffers;
    size += s.size;
    leaves += s.leaves;
    buffers += s.buffers;
    if (s.align > align)
      align = s.align;
    if (s.depth + 1u > depth)
      depth = s.depth + 1u;
    /* Checked at every step, so no sum can grow past the bound and a field. */
    if (size > AGG_BYTES)
      return LAYOUT_SIZE;
  }
  size = align_up(size, align);
  if (size > AGG_BYTES)
    return LAYOUT_SIZE;
  if (depth > TYPE_NEST)
    return LAYOUT_DEPTH;
  l->type[k] = (Shape){.size = (uint16_t)size,
                       .leaves = (uint16_t)leaves,
                       .align = (unsigned char)align,
                       .depth = (unsigned char)depth,
                       .buffers = (unsigned char)buffers};
  return LAYOUT_OK;
}
void layout_all(const IR *p, Layout *l) {
  for (unsigned k = 0; k < p->nt; k++)
    if (layout_type(p, k, l) != LAYOUT_OK)
      memset(&l->type[k], 0, sizeof l->type[k]);
}
/* Descends by leaf, or by buffer, to the member that `type` names, or to the
   buffer itself. A level is at most TYPE_NEST deep in a laid out type. */
static bool descend(const IR *p, const Layout *l, unsigned t, unsigned at,
                    bool by_buffer, unsigned want, Place *out) {
  *out = (Place){0};
  while (is_struct(p, t) && out->n < TYPE_NEST) {
    const Type *d = &p->types[t - TYPE_FIRST];
    unsigned k = 0, j = d->first;
    for (; k < d->count; k++, j++) {
      Shape s = shape_of(p, l, p->field_type[j]);
      unsigned first = by_buffer ? l->buffer[j] : l->leaf[j];
      if (at >= first && at - first < (by_buffer ? s.buffers : s.leaves)) {
        at -= first;
        break;
      }
    }
    if (k == d->count)
      return false;
    t = p->field_type[j];
    out->member[out->n++] = (unsigned char)k;
    out->buffer += l->buffer[j];
    out->type = t;
    if (by_buffer ? t >= BUFFER : !at && t == want)
      return true;
  }
  return false;
}
bool find_member(const IR *p, const Layout *l, unsigned type, unsigned leaf,
                 unsigned member_type, Place *out) {
  return descend(p, l, type, leaf, false, member_type, out);
}
bool find_buffer(const IR *p, const Layout *l, unsigned type, unsigned index,
                 Place *out) {
  return descend(p, l, type, index, true, 0, out);
}
