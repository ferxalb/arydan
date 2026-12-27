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
   for it, besides what it takes for each value that it hands over, each run of
   an enum and the words of a small array. Code that needs more is refused. */
/* A frame of scalars has at most this many words, of which spills are no more
   than there are values, and calls take ARGS of them. */
enum { NARROW_WORDS = OPS + SLOTS + ARGS + 32, BY_INSTRUCTION = 9 };
enum {
  TERMS_EACH = 48,
  TERMS_BLOCK = 64 + 9 * FACTS,
  TERMS_VALUE = 3,
  TERMS_RUN = 12
};
static size_t terms_of(const Witness *w, unsigned at) {
  const Inst *i = &w->p->ins[at];
  size_t n = TERMS_EACH;
  if (i->op == CALL) {
    for (unsigned k = 0; k < i->n; k++)
      n += TERMS_VALUE * (size_t)count_of(w, w->p->ins[i->arg[k]].type);
    if (i->type != UNIT)
      n += TERMS_VALUE * (size_t)count_of(w, i->type);
  } else if (i->op == CAST && is_enum(w->p, i->type))
    n += TERMS_RUN * (size_t)w->runs[i->type - TYPE_FIRST];
  return n;
}
/* What the largest function needs of each table. */
typedef struct {
  size_t instructions, slots, blocks, values, terms, arguments, rows, frame;
} Extent;
static void raise(size_t *most, size_t n) { *most = n > *most ? n : *most; }
static Extent extent(const Witness *w) {
  const IR *p = w->p;
  Extent most = {.blocks = 1, .slots = 1, .instructions = 1};
  bool wide = false;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    size_t values = 0, arguments = 0, arrays = 0,
           blocks = f->block_end - f->block;
    for (unsigned r = f->first; r < f->end; r++) {
      const Inst *i = &p->ins[r];
      size_t n = count_of(w, i->type);
      values += n;
      arguments += i->op == PARAM ? n : 0;
      arrays += i->op == ARRAY || i->op == COPY;
      wide |= n > 1;
    }
    for (unsigned s = f->slot; s < f->slot_end; s++)
      values += count_of(w, p->slots[s]);
    if (f->returns != UNIT)
      raise(&arguments, count_of(w, f->returns));
    raise(&most.instructions, f->end - f->first);
    raise(&most.slots, f->slot_end - f->slot);
    raise(&most.blocks, blocks);
    raise(&most.values, values);
    raise(&most.arguments, arguments);
    raise(&most.rows, blocks * ((arrays + 63) / 64) + (arrays + 63) / 64);
  }
  for (unsigned b = 0; b < p->nb; b++) {
    size_t n = 0;
    for (unsigned r = p->blocks[b].first; r < p->blocks[b].end; r++)
      n += terms_of(w, r);
    raise(&most.terms, n);
  }
  /* The names of what a block expects, twice what a return hands over. */
  most.terms += TERMS_BLOCK + most.values + 2 * most.arguments;
  most.frame = wide ? FRAME_WORDS : NARROW_WORDS;
  return most;
}
/* The operations that need the state of the runtime. */
static bool allocating(const IR *p) {
  for (unsigned k = 0; k < p->count; k++) {
    unsigned op = p->ins[k].op;
    if (op == REGION_ENTER || op == REGION_EXIT || op == ALLOC || op == NEW ||
        op == DROP || op == REPLACE || is_access(op) || is_net(op) ||
        is_netx(op))
      return true;
  }
  return false;
}
void witness_library(Witness *w) { w->stateful = true; }
void witness_arm64(Witness *w) { w->arm64 = true; }
Witness *witness_open(const IR *validated, const Layout *layout) {
  IR *reading;
  if (!witness_reading(validated, &reading))
    return NULL;
  const IR *p = reading ? reading : validated;
  Witness start = {.p = p, .layout = layout, .stateful = allocating(p)};
  all_runs(&start);
  Extent n = extent(&start);
  /* Validation bounds every count by a constant. */
  size_t buckets = 64;
  while (buckets < n.terms)
    buckets *= 2;
  size_t head = (sizeof(Witness) + 15) & ~(size_t)15,
         nodes = (n.terms + 1) * sizeof(Node),
         cells = (n.frame + n.values + n.arguments + 1) * sizeof(Cell),
         rows = (n.rows + 1) * sizeof(uint64_t),
         words =
             (buckets + 2 * (n.terms + 1) + BY_INSTRUCTION * n.instructions +
              2 * n.slots + 2 * n.blocks + n.values + n.frame) *
             sizeof(uint32_t);
  unsigned char *at =
      calloc(1, head + nodes + cells + rows + words + n.values + 2 * n.blocks);
  if (!at) {
    free(reading);
    return NULL;
  }
  Witness *w = (Witness *)(void *)at;
  *w = start;
  w->own = reading;
  w->room = (uint32_t)n.frame;
  w->terms.node = (Node *)(void *)(at + head);
  w->frame = (Cell *)(void *)(at + head + nodes);
  w->value = w->frame + n.frame;
  w->above = w->value + n.values;
  w->made = (uint64_t *)(void *)(at + head + nodes + cells);
  uint32_t *next = (uint32_t *)(void *)(at + head + nodes + cells + rows);
  w->terms.bucket = next;
  w->terms.used = next += buckets;
  next += n.terms + 1;
  w->numbered = next;
  next += n.terms + 1;
  uint32_t **table[BY_INSTRUCTION] = {&w->base,   &w->extent,  &w->root,
                                      &w->part,   &w->windows, &w->window,
                                      &w->listed, &w->rank,    &w->reads};
  for (unsigned k = 0; k < BY_INSTRUCTION; k++, next += n.instructions)
    *table[k] = next;
  w->slot = next;
  w->reading = next += n.slots;
  w->open = next += n.slots;
  w->position = next += n.blocks;
  w->crosses = next += n.blocks;
  w->area = next += n.values;
  w->address = (unsigned char *)(next + n.frame);
  w->ends = w->address + n.values;
  w->visited = w->ends + n.blocks;
  w->terms.room = (uint32_t)n.terms;
  w->terms.mask = (uint32_t)buckets - 1;
  return w;
}
void witness_close(Witness *w) {
  if (w)
    free(w->own);
  free(w);
}
void reported(const Witness *w, Span at, uint64_t half[2]) {
  /* A trap in a module that is not the root says which. */
  unsigned module =
      w->f->module + 1u < module_count(w->p) ? w->f->module + 1u : 0;
  half[0] = at.start;
  half[1] = at.end | (uint64_t)module << 20;
}
/* A constant in a register or a jump, of which the code of a trap is made. */
static unsigned piece(const Witness *w, uint32_t at, uint32_t end, Piece *p) {
  Decoded d;
  if (w->arm64)
    return piece_arm64(w->c->code + at, end - at, p);
  const unsigned n = decode(w->c->code + at, end - at, &d);
  *p = (Piece){.kind = P_OTHER};
  if (n && d.op == D_MOV && d.a.at == AT_REG && d.b.at == AT_VALUE)
    *p = (Piece){.kind = P_CONSTANT, .reg = d.a.reg, .value = d.b.value};
  else if (n && d.op == D_JMP)
    *p = (Piece){.kind = P_JUMP, .distance = d.distance};
  return n;
}
/* How many bytes the call of the trap routine has at the end of a function,
   with the instruction behind it that stops. */
static uint32_t tail_of(const Witness *w) { return w->arm64 ? 8 : 6; }
/* The code at an offset puts the trap in the registers of the first two
   arguments and goes to the one call of the trap routine, which is the end of
   the function. */
const char *misreports(const Witness *w, uint32_t to, unsigned code, Span at) {
  const Claim *c = w->c;
  Piece p;
  const uint32_t first = c->block[w->f->block_end - w->f->block],
                 tail = tail_of(w), last = c->size - tail;
  if (to < first || c->size < tail || to >= last)
    return "a check does not lead to a trap";
  uint64_t want[2];
  reported(w, at, want);
  want[0] |= (uint64_t)code << 20;
  for (unsigned k = 0; k < 2; k++) {
    unsigned n = piece(w, to, last, &p);
    if (!n || p.kind != P_CONSTANT || p.reg != argument_register[k] ||
        p.value != want[k])
      return "a trap reports something else";
    to += n;
  }
  if (to == last)
    return NULL;
  unsigned n = piece(w, to, last, &p);
  if (!n || p.kind != P_JUMP || (int64_t)to + n + p.distance != last)
    return "a trap does not reach its routine";
  return NULL;
}
/* A call that a link completes and an instruction that stops, up to the end. */
static bool stops(const Witness *w, uint32_t at) {
  Decoded d;
  const unsigned char *code = w->c->code + at;
  if (w->arm64)
    return stops_arm64(code);
  return decode(code, 5, &d) && d.op == D_CALL && !d.distance &&
         code[5] == 0xcc;
}
/* Every byte after the last block belongs to a trap, and the last of them are
   the call that ends the program. */
static bool trap_code(Witness *w) {
  const Claim *c = w->c;
  const uint32_t tail = tail_of(w);
  Piece p;
  uint32_t at = c->block[w->f->block_end - w->f->block];
  if (at == c->size)
    return true;
  if (at > c->size || c->size - at < tail)
    return refuse(w, "the code of the traps is not complete");
  uint32_t last = c->size - tail;
  w->link = c->nlinks - (c->nlinks > 0); /* it is behind every other call */
  static const unsigned char shape[] = {P_CONSTANT, P_CONSTANT, P_JUMP};
  unsigned k = 0;
  while (at < last) {
    unsigned n = piece(w, at, last, &p);
    if (!n || p.kind != shape[k])
      return refuse(w, "the code of the traps has another form");
    at += n;
    k = (k + 1) % 3;
  }
  /* The last trap may run into the call. */
  if (k == 1 || !stops(w, last) || w->link == c->nlinks ||
      c->links[w->link].at != last + !w->arm64 ||
      c->links[w->link].target != LINK_TRAP)
    return refuse(w, "the call of the trap routine is not as it must be");
  w->linked++;
  return true;
}
static bool expected(const Claim *c, unsigned block, uint32_t k) {
  return c->live[(size_t)block * c->words + k / 64] >> (k % 64) & 1;
}
/* The same for a value without a place, of which only facts speak. */
static bool spoken(const Claim *c, unsigned block, uint32_t k) {
  return c->known &&
         c->known[(size_t)block * c->words + k / 64] >> (k % 64) & 1;
}
bool expects(const Witness *w, unsigned block, uint32_t v) {
  return w->crosses[v] && expected(w->c, block, w->crosses[v] - 1);
}
/* The constants that a block may count on. `reaches` asks for them on every way
   in and `enter` takes them, and the first block has none. */
static bool lasts(const Steady *s, unsigned block) {
  return block >= s->first && block <= s->last;
}
static bool steady_there(Witness *w, unsigned block) {
  for (uint32_t k = 0; k < w->c->nsteady; k++) {
    const Steady *s = &w->c->steady[k];
    if (lasts(s, block) && (!usable(w, s->reg) ||
                            w->reg[s->reg] != t_constant(&w->terms, s->value)))
      return refuse(w, "a constant is not where the next block expects it");
  }
  return true;
}
static bool steady_here(Witness *w, unsigned block) {
  for (uint32_t k = 0; k < w->c->nsteady; k++) {
    const Steady *s = &w->c->steady[k];
    if (!lasts(s, block))
      continue;
    if (!usable(w, s->reg) || w->reg[s->reg])
      return refuse(w, "a claim puts a constant where something else is");
    w->reg[s->reg] = t_constant(&w->terms, s->value);
  }
  return true;
}
/* Every value that a block expects is in its place when the code goes there,
   and what is claimed of the block holds. */
bool reaches(Witness *w, unsigned block, Term taken) {
  const Claim *c = w->c;
  if (block == w->f->block)
    return refuse(w, "a branch enters the function again");
  for (uint32_t k = 0; k < c->nglobal; k++) {
    bool placed = expected(c, block - w->f->block, k);
    if (!placed && !spoken(c, block - w->f->block, k))
      continue;
    const Cell *cell = &w->value[c->global[k]];
    const Term *place = placed ? place_of(w, c->place[c->global[k]]) : NULL;
    if (cell->stamp != w->stamp || !cell->term ||
        (placed && (!place || *place != cell->term)))
      return refuse(w, "a value is not where the next block expects it");
  }
  return steady_there(w, block - w->f->block) &&
         facts_hold(w, block - w->f->block, taken);
}
/* Assumes what the claim says of a block. That is sound because `reaches` asks
   it of every way in, the first block has none, and no two values may claim one
   place. */
static bool enter(Witness *w, unsigned block) {
  const Claim *c = w->c;
  for (uint32_t k = 0; k < c->nglobal; k++) {
    bool placed = expected(c, block, k);
    if (!placed && !spoken(c, block, k))
      continue;
    uint32_t v = c->global[k];
    Term x = t_name(&w->terms, w->address[v] ? NAME_ADDRESS : NAME_VALUE, v);
    Term *place = placed ? place_of(w, c->place[v]) : NULL;
    if (placed && (!place || *place))
      return refuse(w, "a claim puts two values in one place, or none");
    if (placed)
      *place = x;
    w->value[v] = (Cell){x, w->stamp};
  }
  return steady_here(w, block) && begin_facts(w, block);
}
/* The arguments of a function when it is called, and how many words above the
   return address its caller has for them and for the result. */
static void arguments(Witness *w) {
  uint32_t v = 0;
  for (unsigned k = 0; k < w->f->arity; k++) {
    unsigned n = count_of(w, w->p->ins[w->f->first + k].type);
    for (unsigned j = 0; j < n; j++, v++) {
      Term x = t_name(&w->terms, w->address[v] ? NAME_ADDRESS : NAME_VALUE, v);
      set_value(w, v, x);
      if (v < ARGUMENTS)
        w->reg[argument_register[v]] = x;
      else
        w->above[v - ARGUMENTS] = (Cell){x, w->stamp};
    }
  }
}
static void count_words(Witness *w) {
  uint32_t words = 0,
           results = w->f->returns == UNIT ? 0 : count_of(w, w->f->returns);
  for (unsigned k = 0; k < w->f->arity; k++)
    words += count_of(w, w->p->ins[w->f->first + k].type);
  w->arriving = words > ARGUMENTS ? words - ARGUMENTS : 0;
  w->leaving = results > RESULTS ? results - RESULTS : 0;
}
static void clear(Witness *w) {
  terms_clear(&w->terms);
  w->stamp++;
  for (unsigned r = 0; r < GENERAL; r++)
    w->reg[r] = 0;
  w->flags.by = F_NONE;
  w->upper = 0;
}
/* Each block has to lie at one place, so that the code from the first to the
   last is that of the blocks and of nothing else. What comes before runs into
   the one that lies first, which therefore is the first of the function. */
static bool ordered(Witness *w) {
  const Claim *c = w->c;
  for (uint32_t b = 0; b < c->blocks; b++)
    w->position[b] = c->turn ? c->blocks : b;
  for (uint32_t n = 0; c->turn && n < c->blocks; n++) {
    const uint32_t b = c->turn[n];
    if (b >= c->blocks || w->position[b] != c->blocks || (!n && b))
      return refuse(w, "a claim puts the blocks in no order");
    w->position[b] = n;
  }
  return true;
}
/* The first link that is not before an offset. Every call has to be at the link
   that is next, and blocks do not overlap, so none is taken twice. */
static uint32_t link_from(const Claim *c, uint32_t at) {
  uint32_t low = 0, high = c->nlinks;
  while (low < high) {
    const uint32_t middle = low + (high - low) / 2;
    if (c->links[middle].at < at)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}
bool witness_function(Witness *w, unsigned k, const Claim *c) {
  const Function *f = &w->p->f[k];
  w->reason = NULL;
  w->c = c;
  w->f = f;
  uint32_t values = number_all(w);
  w->at = w->link = w->linked = 0;
  w->terms.full = false;
  if (c->values != values || c->blocks != f->block_end - f->block)
    return refuse(w, "a claim speaks of another function");
  if (!ordered(w))
    return false;
  if (c->nglobal > values || c->nglobal > 64 * (uint64_t)c->words)
    return refuse(w, "a claim names too many values");
  for (uint32_t n = 0; n < c->nglobal; n++)
    if (c->global[n] >= values)
      return refuse(w, "a claim names a value that does not exist");
  for (uint32_t v = 0; v < values; v++)
    w->crosses[v] = 0;
  for (uint32_t n = 0; n < c->nglobal; n++)
    w->crosses[c->global[n]] = n + 1;
  count_words(w);
  find_lifetimes(w);
  w->read_known = false;
  if (!regions_nest(w))
    return false;
  /* A frame word may only be claimed below, once the frame is known. */
  if (!claimed_facts(w) || !prologue(w) || !claim_areas(w))
    return false;
  for (unsigned b = f->block; b < f->block_end; b++) {
    const Block *block = &w->p->blocks[b];
    w->at = start_of(w, b);
    w->link = link_from(c, w->at);
    w->end = c->block[w->position[b - f->block] + 1];
    if (w->end < w->at || w->end > c->size)
      return refuse(w, "a block lies outside the function");
    clear(w);
    for (uint32_t n = 0; n < w->row; n++)
      w->now[n] = w->made[(size_t)(b - f->block) * w->row + n];
    if (b == f->block) {
      for (uint32_t n = 0; n < c->words; n++)
        if (c->live[n] || (c->known && c->known[n]))
          return refuse(w, "the first block expects something");
      for (uint32_t n = 0; n < c->nsteady; n++)
        if (!c->steady[n].first)
          return refuse(w, "the first block expects something");
      arguments(w);
      begin_facts(w, 0);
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
  return w->linked == c->nlinks || refuse(w, "a link belongs to no call");
}
