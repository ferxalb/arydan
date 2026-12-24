/* Where EryIR lives. While a program is built each large table grows on its own.
   The result is one allocation of exactly the size of what was built, so that
   a caller releases it with one free and no consumer finds spare room. */
#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
bool ir_grow(void **table, unsigned *cap, unsigned need, size_t size) {
  if (need <= *cap)
    return true;
  unsigned next = *cap ? *cap : 16;
  while (next < need)
    next = next > UINT32_MAX / 2 ? need : next * 2;
  if (next > SIZE_MAX / size)
    return false;
  void *grown = malloc(next * size);
  if (!grown)
    return false;
  if (*cap)
    memcpy(grown, *table, *cap * size);
  free(*table);
  *table = grown;
  *cap = next;
  return true;
}
static size_t aligned(size_t n) { return (n + 15) & ~(size_t)15; }
Program *ir_compact(const IR *b) {
  /* Every count is bounded by a program limit, so no sum can overflow. */
  size_t head = aligned(sizeof(Program)),
         ins = aligned(b->count * sizeof *b->ins),
         f = aligned(b->nf * sizeof *b->f),
         blocks = aligned(b->nb * sizeof *b->blocks),
         operands = aligned(b->noperands * sizeof *b->operands);
  unsigned char *at = malloc(head + ins + f + blocks + operands + b->ns + 1);
  if (!at)
    return NULL;
  Program *p = (Program *)(void *)at;
  p->ir = *b;
  p->ir.ins = (Inst *)(void *)(at + head);
  p->ir.f = (Function *)(void *)(at + head + ins);
  p->ir.blocks = (Block *)(void *)(at + head + ins + f);
  p->ir.operands = (uint32_t *)(void *)(at + head + ins + f + blocks);
  p->ir.slots = at + head + ins + f + blocks + operands;
  p->ir.cap.ins = b->count;
  p->ir.cap.f = b->nf;
  p->ir.cap.blocks = b->nb;
  p->ir.cap.operands = b->noperands;
  p->ir.cap.slots = b->ns;
  if (b->count)
    memcpy(p->ir.ins, b->ins, b->count * sizeof *b->ins);
  if (b->nf)
    memcpy(p->ir.f, b->f, b->nf * sizeof *b->f);
  if (b->nb)
    memcpy(p->ir.blocks, b->blocks, b->nb * sizeof *b->blocks);
  if (b->noperands)
    memcpy(p->ir.operands, b->operands, b->noperands * sizeof *b->operands);
  if (b->ns)
    memcpy(p->ir.slots, b->slots, b->ns);
  return p;
}
void ir_discard(IR *b) {
  free(b->ins);
  free(b->f);
  free(b->blocks);
  free(b->operands);
  free(b->slots);
}
