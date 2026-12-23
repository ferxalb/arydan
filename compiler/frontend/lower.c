/* Append-only construction of blocks. Exactly one block is open at a time, so
   each owns a contiguous instruction range. Forward targets are patched. */
#include "frontend/parser.h"
bool push(Parser *p, Inst i, uint16_t *out) {
  if (p->ir->count == OPS)
    return fail(p, 2, i.at, "instruction limit");
  if (out)
    *out = (uint16_t)p->ir->count;
  p->ir->ins[p->ir->count++] = i;
  return true;
}
bool open_block(Parser *p, Span at) {
  if (p->ir->nb == BLOCKS)
    return fail(p, 2, at, "block limit");
  p->block = p->ir->nb++;
  /* Every field is defined, so nothing relies on a cleared program. */
  p->ir->blocks[p->block] = (Block){.first = p->ir->count};
  return true;
}
void close_block(Parser *p, unsigned term, unsigned value, Span at) {
  Block *b = &p->ir->blocks[p->block];
  b->end = p->ir->count;
  b->term = (unsigned char)term;
  b->value = (uint16_t)value;
  b->at = at;
}
bool initialized(const Parser *p, unsigned s) {
  return (p->init.bits[s / 64] >> (s % 64)) & 1;
}
void initialize(Parser *p, unsigned s) {
  p->init.bits[s / 64] |= UINT64_C(1) << (s % 64);
}
bool new_slot(Parser *p, unsigned char t, Span at, uint16_t *out) {
  if (p->ir->ns == SLOTS)
    return fail(p, 2, at, "slot limit");
  *out = (uint16_t)p->ir->ns;
  p->ir->slots[p->ir->ns++] = t;
  return true;
}
bool store(Parser *p, uint16_t slot, uint16_t value, Span at) {
  Inst i = {.op = STORE, .at = at, .n = 1, .target = slot};
  i.arg[0] = value;
  return push(p, i, NULL);
}
