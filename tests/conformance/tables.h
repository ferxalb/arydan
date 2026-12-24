#ifndef TABLES_H
#define TABLES_H
#include "ir/internal.h"
#include <string.h>
/* compile() leaves the records past each count unwritten and nothing in the
   compiler reads them. A test that raises a count exposes them to the
   validator, so it clears them first. Records below the counts are kept. */
static inline void clear_unused(IR *r) {
#define CLEAR(table, used)                                                     \
  memset((table) + (used), 0, sizeof(table) - (used) * sizeof *(table))
  CLEAR(r->types, r->nt);
  CLEAR(r->field_type, r->nfields);
  CLEAR(r->field_name, r->nfields);
  CLEAR(r->variant_name, r->nvariants);
  CLEAR(r->variant_value, r->nvariants);
#undef CLEAR
  if (r->cap.operands > r->noperands)
    memset(r->operands + r->noperands, 0,
           (r->cap.operands - r->noperands) * sizeof *r->operands);
}
#endif
