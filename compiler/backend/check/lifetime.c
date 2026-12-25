/* Which storage exists where, by the witness's own account. Inside a block a
   value whose storage is gone is forgotten. Between blocks the claim says what
   the next one expects, and `reaches` finds nothing for what was forgotten. So
   no use of a buffer that was moved, released or closed is ever followed, nor
   one of a window that a write has made stale. */
#include "backend/check/witness.h"
#include <string.h>
bool owner_type(const Witness *w, unsigned type) {
  return is_owner(w->p, w->layout, type);
}
static unsigned buffers_of(const Witness *w, unsigned reg) {
  unsigned type = w->p->ins[reg].type;
  return type == HEAP ? 1 : buffers_in(w->p, w->layout, type);
}
static void forget(Witness *w, unsigned reg) {
  unsigned n = count_of(w, w->p->ins[reg].type);
  for (uint32_t k = 0; k < n; k++)
    set_value(w, value_at(w, reg) + k, 0);
}
void forget_windows(Witness *w, unsigned reg, uint32_t buffer) {
  for (uint32_t k = w->windows[reg - w->f->first]; k != NO_WINDOW;
       k = w->window[k])
    if (buffer == ALL_BUFFERS || w->part[k] == buffer)
      forget(w, w->f->first + k);
}
void changed(Witness *w, unsigned reg, uint32_t buffer) {
  uint32_t at = reg - w->f->first;
  if (w->p->ins[reg].type < TYPE_FIRST)
    buffer = w->part[at];
  forget_windows(w, w->f->first + w->root[at], buffer);
}
void give_up(Witness *w, unsigned reg) {
  forget(w, reg);
  forget_windows(w, reg, ALL_BUFFERS);
  forget_elements(w);
}
void close_region(Witness *w, unsigned region) {
  for (uint32_t k = w->buffers; k != NO_WINDOW; k = w->listed[k])
    if (w->p->ins[w->f->first + k].target == region)
      give_up(w, w->f->first + k);
}
static bool here(const Witness *w, uint32_t v) {
  return w->value[v].stamp == w->stamp && w->value[v].term;
}
bool holds_owner(Witness *w, unsigned reg) {
  uint32_t v;
  unsigned n = buffers_of(w, reg);
  for (unsigned k = 0; k < n; k++)
    if (buffer_at(w, reg, k, &v) && here(w, v))
      return true;
  return false;
}
/* An address that is known here and that the next block does not expect would
   never be released, unless nothing after it returns. Nobody is told of memory
   that a program which never ends has lost. */
bool keeps(Witness *w, unsigned block) {
  if (!w->ends[block - w->f->block])
    return true;
  for (uint32_t k = w->owners; k != NO_WINDOW; k = w->listed[k]) {
    unsigned reg = w->f->first + k, n = buffers_of(w, reg);
    uint32_t v;
    for (unsigned b = 0; b < n; b++)
      if (buffer_at(w, reg, b, &v) && here(w, v) &&
          !expects(w, block - w->f->block, v))
        return refuse(w, "a buffer is lost on the way to the next block");
  }
  return true;
}
bool keeps_nothing(Witness *w) {
  for (uint32_t k = w->owners; k != NO_WINDOW; k = w->listed[k])
    if (holds_owner(w, w->f->first + k))
      return refuse(w, "a function returns and leaves a buffer behind");
  return true;
}
static unsigned after(const Witness *w, unsigned b, unsigned next[2]) {
  const Block *block = &w->p->blocks[w->f->block + b];
  if (block->term == RETURN)
    return 0;
  next[0] = block->to - w->f->block;
  next[1] = block->term == BRANCH ? block->other - w->f->block : next[0];
  return 2;
}
/* The blocks that a return can follow: the least set that has the returns and
   whatever leads into it. */
static void find_ends(Witness *w) {
  unsigned n = w->f->block_end - w->f->block, next[2];
  for (unsigned b = 0; b < n; b++)
    w->ends[b] = !after(w, b, next);
  for (bool again = true; again;) {
    again = false;
    for (unsigned b = n; b-- > 0;)
      if (!w->ends[b] && after(w, b, next) &&
          (w->ends[next[0]] || w->ends[next[1]]))
        w->ends[b] = again = true;
  }
}
/* The arrays that every way to a block has made: the greatest sets of which
   each holds only what each block before it has or makes, and the first is
   empty. */
static void find_made(Witness *w) {
  const Function *f = w->f;
  unsigned n = f->block_end - f->block, next[2];
  uint32_t count = 0;
  for (uint32_t k = w->arrays; k != NO_WINDOW; k = w->listed[k])
    w->rank[k] = count++;
  w->row = (count + 63) / 64;
  w->now = w->made + (size_t)n * w->row;
  memset(w->made, 0, w->row * sizeof *w->made);
  memset(w->made + w->row, 0xff, (size_t)(n - 1) * w->row * sizeof *w->made);
  for (bool again = true; again;) {
    again = false;
    for (unsigned b = 0; b < n; b++) {
      const Block *block = &w->p->blocks[f->block + b];
      memcpy(w->now, w->made + (size_t)b * w->row, w->row * sizeof *w->now);
      for (unsigned r = block->first; r < block->end; r++)
        if (w->p->ins[r].op == ARRAY || w->p->ins[r].op == COPY) {
          uint32_t at = w->rank[r - f->first];
          w->now[at / 64] |= UINT64_C(1) << at % 64;
        }
      unsigned edges = after(w, b, next);
      for (unsigned e = 0; e < edges; e++)
        for (uint32_t k = 0; k < w->row; k++) {
          uint64_t *in = &w->made[(size_t)next[e] * w->row + k];
          again |= (*in & w->now[k]) != *in;
          *in &= w->now[k];
        }
    }
  }
}
void find_lifetimes(Witness *w) {
  w->row = 0;
  if (w->owners != NO_WINDOW)
    find_ends(w);
  if (w->arrays != NO_WINDOW)
    find_made(w);
}
