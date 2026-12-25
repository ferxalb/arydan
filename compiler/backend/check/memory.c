/* Memory as the code reaches it. An address is a term with a name at its root:
   an array of the frame, or an address that a value is or a call returned. So a
   number can never become one, and which storage an address points into is
   known for as long as the address is. */
#include "backend/check/witness.h"
Term area_name(Witness *w, unsigned reg) {
  return t_name(&w->terms, NAME_AREA, value_at(w, reg));
}
static unsigned words_in(const Witness *w, uint32_t array) {
  uint64_t bytes = (uint64_t)w->extent[array] *
                   type_bytes(w->p->ins[w->f->first + array].elem);
  return (unsigned)((bytes + 7) / 8);
}
/* Each array has whole words of the frame that nothing else uses, with one more
   above them, so that the address after its last element is its own as well. */
bool claim_areas(Witness *w) {
  while (w->marked)
    w->area[--w->marked] = 0;
  if (w->arrays == NO_WINDOW)
    return true;
  w->marked = w->depth;
  for (uint32_t k = w->arrays; k != NO_WINDOW; k = w->listed[k]) {
    uint32_t place = w->c->place[w->base[k]], words = words_in(w, k) + 1;
    if (place < PLACE_FRAME || place - PLACE_FRAME >= w->depth ||
        place - PLACE_FRAME + 1 < w->saved + words)
      return refuse(w, "an array lies outside the frame");
    for (uint32_t n = 0; n < words; n++) {
      uint32_t *word = &w->area[place - PLACE_FRAME - n];
      if (*word)
        return refuse(w, "two arrays share a part of the frame");
      *word = k + 1;
    }
  }
  return true;
}
/* The array that a distance from rsp lies in, or 0, and how far into it. */
static Term area_at(Witness *w, int32_t offset, uint64_t *into) {
  if (offset < 0 || (uint32_t)offset / 8 >= w->marked)
    return 0;
  uint32_t k = w->area[w->depth - 1 - (uint32_t)offset / 8];
  if (!k--)
    return 0;
  uint32_t lowest = w->c->place[w->base[k]] - PLACE_FRAME;
  *into = (uint32_t)offset - 8 * (uint64_t)(w->depth - 1 - lowest);
  return area_name(w, w->f->first + k);
}
bool element_at(Witness *w, const Where *at, Term *address) {
  uint64_t distance = (uint64_t)(int64_t)at->offset;
  Term base = 0, index = 0;
  *address = 0;
  if (at->at == AT_STACK) {
    base = area_at(w, at->offset, &distance);
    if (!base)
      return false;
  } else if (at->at != AT_MEMORY)
    return false;
  else if (at->reg == R_SP)
    base = area_at(w, at->offset, &distance);
  else
    base = at->reg < GENERAL ? w->reg[at->reg] : 0;
  if (at->scale) {
    index = w->reg[at->index];
    if (!index) {
      refuse(w, "an index is not known");
      return true;
    }
  }
  *address = t_at(&w->terms, base, index, at->scale, distance);
  if (!*address)
    refuse(w, "memory is reached through something that is no address");
  return true;
}
