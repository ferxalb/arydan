/* Append-only construction of blocks. Exactly one block is open at a time, so
   each owns a contiguous instruction range. Forward targets are patched. The
   tables grow, so no pointer into them outlives an append. */
#include "frontend/parser.h"
static bool room(Parser *p, void **table, unsigned *cap, unsigned need,
                 size_t size, Span at) {
  return ir_grow(table, cap, need, size) ||
         fail(p, 4, at, "allocation failed");
}
/* Struct registers and slots share one budget of scalar members. */
static bool members(Parser *p, unsigned type, Span at) {
  if (!is_struct(p->ir, type))
    return true;
  unsigned n = p->layout.type[type - TYPE_FIRST].leaves;
  if (p->front->members + n > AGG_CELLS)
    return fail(p, 2, at, "aggregate storage limit");
  p->front->members += n;
  return true;
}
bool push(Parser *p, Inst i, uint32_t *out) {
  IR *r = p->ir;
  if (r->count - p->fn->first == OPS || r->count == PROGRAM_OPS)
    return fail(p, 2, i.at, "instruction limit");
  if (i.type >= TYPE_FIRST && !members(p, i.type, i.at))
    return false;
  if (!room(p, (void **)&r->ins, &r->cap.ins, r->count + 1, sizeof *r->ins,
            i.at))
    return false;
  if (out)
    *out = r->count;
  r->ins[r->count++] = i;
  return true;
}
bool open_block(Parser *p, Span at) {
  IR *r = p->ir;
  if (r->nb - p->fn->block == BLOCKS || r->nb == PROGRAM_BLOCKS)
    return fail(p, 2, at, "block limit");
  if (!room(p, (void **)&r->blocks, &r->cap.blocks, r->nb + 1, sizeof *r->blocks,
            at))
    return false;
  p->block = r->nb++;
  /* Every field is defined, so nothing relies on a cleared program. */
  r->blocks[p->block] = (Block){.first = r->count};
  return true;
}
void close_block(Parser *p, unsigned term, unsigned value, Span at) {
  Block *b = &p->ir->blocks[p->block];
  b->end = p->ir->count;
  b->term = (unsigned char)term;
  b->value = value;
  b->at = at;
}
bool initialized(const Parser *p, unsigned s) {
  s -= p->fn->slot;
  return (p->init.bits[s / 64] >> (s % 64)) & 1;
}
void initialize(Parser *p, unsigned s) {
  s -= p->fn->slot;
  p->init.bits[s / 64] |= UINT64_C(1) << (s % 64);
}
bool new_slot(Parser *p, unsigned char t, Span at, uint32_t *out) {
  IR *r = p->ir;
  if (r->ns - p->fn->slot == SLOTS || r->ns == PROGRAM_SLOTS)
    return fail(p, 2, at, "slot limit");
  if (!members(p, t, at))
    return false;
  if (!room(p, (void **)&r->slots, &r->cap.slots, r->ns + 1, 1, at))
    return false;
  *out = r->ns;
  r->slots[r->ns++] = t;
  return true;
}
bool store(Parser *p, uint32_t slot, uint32_t value, Span at) {
  Inst i = {.op = STORE,
            .at = at,
            .n = 1,
            .elem = p->ir->slots[slot],
            .target = slot};
  i.arg[0] = value;
  return push(p, i, NULL);
}
