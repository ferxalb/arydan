/* Walks the blocks of a function in the order of their code. */
#include "backend/check/witness.h"
#include "backend/check/decode.h"
#include <stdlib.h>
bool refuse(Witness *w, const char *why) {
  if (!w->reason)
    w->reason = why;
  return false;
}
const char *witness_reason(const Witness *w) {
  return w->reason ? w->reason : "";
}
/* The most terms that one instruction of EryIR brings, with those of the code
   for it. Code that needs more is refused. */
enum { TERMS_EACH = 48, TERMS_BLOCK = 64 };
Witness *witness_open(const IR *p, const Layout *layout) {
  size_t values = 0, block = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    size_t n = (size_t)(f->end - f->first) + (f->slot_end - f->slot);
    values = n > values ? n : values;
  }
  for (unsigned b = 0; b < p->nb; b++) {
    size_t n = p->blocks[b].end - p->blocks[b].first;
    block = n > block ? n : block;
  }
  /* Validation bounds both counts by OPS and SLOTS. */
  size_t room = TERMS_EACH * block + TERMS_BLOCK + values, buckets = 64;
  while (buckets < room)
    buckets *= 2;
  size_t head = (sizeof(Witness) + 15) & ~(size_t)15;
  size_t nodes = (room + 1) * sizeof(Node),
         cells = (FRAME_WORDS + values + 1) * sizeof(Cell),
         words = (buckets + room + 1) * sizeof(uint32_t);
  unsigned char *at = calloc(1, head + nodes + cells + words);
  if (!at)
    return NULL;
  Witness *w = (Witness *)(void *)at;
  w->p = p;
  w->layout = layout;
  w->terms.node = (Node *)(void *)(at + head);
  w->frame = (Cell *)(void *)(at + head + nodes);
  w->value = w->frame + FRAME_WORDS;
  w->terms.bucket = (uint32_t *)(void *)(at + head + nodes + cells);
  w->terms.used = w->terms.bucket + buckets;
  w->terms.room = (uint32_t)room;
  w->terms.mask = (uint32_t)buckets - 1;
  return w;
}
void witness_close(Witness *w) { free(w); }
/* The code at an offset puts the trap in edi and esi and goes to the one call
   of the trap routine, which is the end of the function. */
bool traps(Witness *w, uint32_t to, unsigned code, Span at) {
  const Claim *c = w->c;
  Decoded d;
  uint32_t first = c->block[w->f->block_end - w->f->block], last = c->size - 6;
  if (to < first || c->size < 6 || to >= last)
    return refuse(w, "a check does not lead to a trap");
  /* A trap in a module that is not the root says which. */
  unsigned module =
      w->f->module + 1u < module_count(w->p) ? w->f->module + 1u : 0;
  uint64_t want[2] = {at.start | (uint64_t)code << 20,
                      at.end | (uint64_t)module << 20};
  for (unsigned k = 0; k < 2; k++) {
    unsigned n = decode(c->code + to, last - to, &d);
    if (!n || d.op != D_MOV || d.a.at != AT_REG ||
        d.a.reg != argument_register[k] || d.b.at != AT_VALUE ||
        d.b.value != want[k])
      return refuse(w, "a trap reports something else");
    to += n;
  }
  if (to == last)
    return true;
  unsigned n = decode(c->code + to, last - to, &d);
  if (!n || d.op != D_JMP || (int64_t)to + n + d.distance != last)
    return refuse(w, "a trap does not reach its routine");
  return true;
}
/* Every byte after the last block belongs to a trap, and the last of them are
   the call that ends the program. */
static bool trap_code(Witness *w) {
  const Claim *c = w->c;
  Decoded d;
  uint32_t at = c->block[w->f->block_end - w->f->block];
  if (at == c->size)
    return true;
  if (at > c->size || c->size - at < 6)
    return refuse(w, "the code of the traps is not complete");
  uint32_t last = c->size - 6;
  static const DecodedOp shape[] = {D_MOV, D_MOV, D_JMP};
  unsigned k = 0;
  while (at < last) {
    unsigned n = decode(c->code + at, last - at, &d);
    if (!n || d.op != shape[k])
      return refuse(w, "the code of the traps has another form");
    at += n;
    k = (k + 1) % 3;
  }
  /* The last trap may run into the call. */
  if (k == 1 || !decode(c->code + last, 5, &d) || d.op != D_CALL ||
      d.distance || c->code[last + 5] != 0xcc || w->link == c->nlinks ||
      c->links[w->link].at != last + 1 || c->links[w->link].target != LINK_TRAP)
    return refuse(w, "the call of the trap routine is not as it must be");
  w->link++;
  return true;
}
static bool expected(const Claim *c, unsigned block, uint32_t k) {
  return c->live[(size_t)block * c->words + k / 64] >> (k % 64) & 1;
}
/* Every value that a block expects is in its place when the code goes there. */
bool reaches(Witness *w, unsigned block) {
  const Claim *c = w->c;
  if (block == w->f->block)
    return refuse(w, "a branch enters the function again");
  for (uint32_t k = 0; k < c->nglobal; k++) {
    if (!expected(c, block - w->f->block, k))
      continue;
    const Cell *cell = &w->value[c->global[k]];
    const Term *place = place_of(w, c->place[c->global[k]]);
    if (!place || cell->stamp != w->stamp || !cell->term ||
        *place != cell->term)
      return refuse(w, "a value is not where the next block expects it");
  }
  return true;
}
/* Assumes what the claim says of a block. That is sound because `reaches` asks
   it of every way in, the first block has none, and no two values may claim one
   place. */
static bool enter(Witness *w, unsigned block) {
  const Claim *c = w->c;
  for (uint32_t k = 0; k < c->nglobal; k++) {
    if (!expected(c, block, k))
      continue;
    uint32_t v = c->global[k];
    Term *place = place_of(w, c->place[v]);
    if (!place || *place)
      return refuse(w, "a claim puts two values in one place, or none");
    *place = t_name(&w->terms, NAME_VALUE, v);
    w->value[v] = (Cell){*place, w->stamp};
  }
  return true;
}
/* The arguments of a function when it is called. */
static void arguments(Witness *w) {
  for (unsigned k = 0; k < w->f->arity; k++) {
    Term x = t_name(&w->terms, NAME_VALUE, k);
    w->value[k] = (Cell){x, w->stamp};
    if (k < 6)
      w->reg[argument_register[k]] = x;
  }
}
static void clear(Witness *w) {
  terms_clear(&w->terms);
  w->stamp++;
  for (unsigned r = 0; r < GENERAL; r++)
    w->reg[r] = 0;
  w->flags.by = F_NONE;
}
bool witness_function(Witness *w, unsigned k, const Claim *c) {
  const Function *f = &w->p->f[k];
  unsigned values = f->end - f->first + f->slot_end - f->slot;
  w->reason = NULL;
  w->c = c;
  w->f = f;
  w->at = w->link = 0;
  w->terms.full = false;
  if (c->nglobal > values || c->nglobal > 64 * (uint64_t)c->words)
    return refuse(w, "a claim names too many values");
  for (uint32_t n = 0; n < c->nglobal; n++)
    if (c->global[n] >= values)
      return refuse(w, "a claim names a value that does not exist");
  /* A frame word may only be claimed below, once the frame is known. */
  if (!prologue(w))
    return false;
  for (unsigned b = f->block; b < f->block_end; b++) {
    const Block *block = &w->p->blocks[b];
    w->at = c->block[b - f->block];
    w->end = c->block[b - f->block + 1];
    if (w->end < w->at || w->end > c->size)
      return refuse(w, "a block lies outside the function");
    clear(w);
    if (b == f->block) {
      for (uint32_t n = 0; n < c->words; n++)
        if (c->live[n])
          return refuse(w, "the first block expects something");
      arguments(w);
    } else if (!enter(w, b - f->block))
      return false;
    for (unsigned at = block->first; at < block->end; at++)
      if (!follow(w, at))
        return refuse(w, "an instruction is not carried out");
    if (!conclude(w, block))
      return refuse(w, "a block does not end as it must");
    if (w->terms.full)
      return refuse(w, "a block has too many terms");
  }
  if (!trap_code(w))
    return false;
  return w->link == c->nlinks || refuse(w, "a link belongs to no call");
}
