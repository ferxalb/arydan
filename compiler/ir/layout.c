#include "ir/internal.h"
#include <string.h>
/* Declaration-order layout with natural alignment. It never consults the host's
   struct layout, so every host computes the same numbers. */
Shape shape_of(const IR *p, const Layout *l, unsigned t) {
  const Type *d = declared(p, t);
  if (d && d->kind == STRUCT)
    return l->type[t - TYPE_FIRST];
  unsigned bytes = type_bytes(d ? d->backing : t);
  return (Shape){(uint16_t)bytes, 1, (unsigned char)bytes, 0};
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
  unsigned size = 0, leaves = 0, align = 1, depth = 1;
  for (unsigned j = t->first; j < (unsigned)t->first + t->count; j++) {
    unsigned type = p->field_type[j];
    /* Only earlier declarations, so no layout can contain itself. */
    if (!is_primitive(type) &&
        !(type >= TYPE_FIRST && type < TYPE_FIRST + k && declared(p, type)))
      return LAYOUT_FIELD;
    Shape s = shape_of(p, l, type);
    if (!s.size)
      return LAYOUT_FIELD;
    size = align_up(size, s.align);
    l->offset[j] = (uint16_t)size;
    l->leaf[j] = (uint16_t)leaves;
    size += s.size;
    leaves += s.leaves;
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
  l->type[k] = (Shape){(uint16_t)size, (uint16_t)leaves, (unsigned char)align,
                       (unsigned char)depth};
  return LAYOUT_OK;
}
void layout_all(const IR *p, Layout *l) {
  for (unsigned k = 0; k < p->nt; k++)
    if (layout_type(p, k, l) != LAYOUT_OK)
      memset(&l->type[k], 0, sizeof l->type[k]);
}
