/* Short functions in the place of their calls. The backend works on its own
   copy of EryIR, in which such a call has become the instructions of the
   function, with their places in the source, so that a trap is still theirs.
   What qualifies is a function of one block that takes and returns numbers and
   truth values, and only calculates. No order, trap or effect is another one
   then. The witness finds the same calls by itself and puts in the same
   instructions: see check/inline.c. */
#include "backend/native/native.h"
#include <stdlib.h>
#include <string.h>
/* The instructions of a function that may be put in, its parameters not
   counted. A call takes about as many to pass values, keep registers and
   return. */
enum { SHORT = 12 };
static bool calculates(const Inst *i) {
  switch (i->op) {
  case CONSTANT:
  case NOT:
  case CAST:
    break;
  default:
    if (!(i->op >= ADD && i->op <= GE) && !(i->op >= BAND && i->op <= WMUL))
      return false;
  }
  return is_primitive(i->type) && (!i->elem || is_primitive(i->elem));
}
/* Function k as it is after its own calls were replaced. */
static bool brief(const IR *p, unsigned k) {
  const Function *f = &p->f[k];
  const uint32_t gives = p->blocks[f->block].value;
  if (!f->arity || f->block_end != f->block + 1 || f->slot_end != f->slot ||
      f->end - f->first > f->arity + SHORT || f->end == f->first + f->arity ||
      !is_primitive(f->returns) || gives < f->first + f->arity)
    return false;
  for (unsigned n = f->first; n < f->first + f->arity; n++)
    if (!is_primitive(p->ins[n].type))
      return false;
  for (unsigned n = f->first + f->arity; n < f->end; n++)
    if (!calculates(&p->ins[n]))
      return false;
  return true;
}
/* A trap names the module of the function that it is in. */
static bool replaced(const IR *p, unsigned k, const Inst *i) {
  return i->op == CALL && p->f[i->target].module == p->f[k].module &&
         brief(p, i->target);
}
/* Whether any call goes, from the original alone: the first one that goes calls
   a function without calls. */
static bool any(const IR *p) {
  for (unsigned k = 0; k < p->nf; k++)
    for (unsigned n = p->f[k].first; n < p->f[k].end; n++)
      if (replaced(p, k, &p->ins[n]))
        return true;
  return false;
}
typedef struct {
  const IR *from;
  IR *to;
  uint32_t *now;  /* where each instruction of the original is */
  uint32_t spare; /* how many instructions the program may still gain */
} Insertion;
/* An instruction with other registers. A register can be one that is written
   further down, since blocks are not in the order in which they run. */
static void put(const Insertion *c, uint32_t at, const Inst *i) {
  Inst *to = &c->to->ins[at];
  *to = *i;
  if (i->op == MAKE)
    for (unsigned n = 0; n < i->n; n++)
      c->to->operands[i->arg[0] + n] = c->now[c->from->operands[i->arg[0] + n]];
  else
    for (unsigned n = 0; n < i->n; n++)
      to->arg[n] = c->now[i->arg[n]];
}
/* A step of a function that is put in, if the call gave it constants and it
   does not trap with them. */
static void fold(Inst *i, const Inst *a, const Inst *b) {
  if (i->n != 2 || a->op != CONSTANT || b->op != CONSTANT ||
      is_signed(i->type) || !is_integer(i->type) || i->elem)
    return;
  const uint64_t x = a->value, y = b->value, most = type_mask(i->type);
  uint64_t v;
  switch (i->op) {
  case ADD:
    if (y > most - x)
      return;
    v = x + y;
    break;
  case SUB:
    if (x < y)
      return;
    v = x - y;
    break;
  case SHL:
    if (y >= 8 * type_bytes(i->type) || x > most >> y)
      return;
    v = x << y;
    break;
  case SHR:
    if (y >= 8 * type_bytes(i->type))
      return;
    v = x >> y;
    break;
  default:
    return;
  }
  *i = (Inst){.at = i->at, .op = CONSTANT, .type = i->type, .value = v};
}
/* The function a call goes to, which was copied before, in place of the call.
 */
static void put_function(const Insertion *c, uint32_t at, const Inst *call) {
  const Function *g = &c->to->f[call->target];
  const uint32_t body = g->first + g->arity;
  for (uint32_t n = body; n < g->end; n++) {
    Inst *to = &c->to->ins[at + (n - body)];
    *to = c->to->ins[n];
    const Inst *of[ARGS] = {to, to};
    for (unsigned a = 0; a < to->n; a++) {
      const uint32_t r = to->arg[a];
      if (r < body) {
        const uint32_t given = call->arg[r - g->first];
        of[a] = &c->from->ins[given];
        to->arg[a] = c->now[given];
      } else {
        to->arg[a] = at + (r - body);
        of[a] = &c->to->ins[to->arg[a]];
      }
    }
    fold(to, of[0], of[1]);
  }
}
/* Function k from `at` on: first where each of its instructions will be, then
   with `write` the instructions. Gives where it ends. */
static uint32_t copy_function(Insertion *c, unsigned k, uint32_t at,
                              bool write) {
  const IR *p = c->from;
  const Function *f = &p->f[k];
  uint32_t left = f->end - f->first; /* its length, with what was added */
  uint32_t spare = c->spare;
  for (unsigned b = f->block; b < f->block_end; b++) {
    const Block *from = &p->blocks[b];
    Block *to = &c->to->blocks[b];
    to->first = at;
    for (unsigned n = from->first; n < from->end; n++) {
      const Inst *i = &p->ins[n];
      if (replaced(c->to, k, i)) {
        const Function *g = &c->to->f[i->target];
        const uint32_t body = g->first + g->arity, size = g->end - body;
        if (left - 1 + size <= OPS && size - 1 <= spare) {
          left += size - 1;
          spare -= size - 1;
          c->now[n] = at + (c->to->blocks[g->block].value - body);
          if (write)
            put_function(c, at, i);
          at += size;
          continue;
        }
      }
      c->now[n] = at;
      if (write)
        put(c, at, i);
      at++;
    }
    to->end = at;
    if (write &&
        (from->term == BRANCH || (from->term == RETURN && f->returns != UNIT)))
      to->value = c->now[from->value];
  }
  if (write)
    c->spare = spare;
  return at;
}
bool inline_calls(const IR *p, IR **out) {
  *out = NULL;
  if (!any(p))
    return true;
  /* Each function stays within its limit, and so does the whole. */
  uint64_t room = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    uint64_t n = p->f[k].end - p->f[k].first;
    for (unsigned i = p->f[k].first; i < p->f[k].end; i++)
      n += p->ins[i].op == CALL ? SHORT : 0;
    room += n < OPS ? n : OPS;
  }
  if (room > PROGRAM_OPS)
    room = PROGRAM_OPS;
  const size_t head = (sizeof(IR) + 15) & ~(size_t)15,
               ins = (size_t)room * sizeof(Inst),
               blocks = p->nb * sizeof(Block), f = p->nf * sizeof(Function),
               operands = p->noperands * sizeof(uint32_t),
               now = p->count * sizeof(uint32_t);
  unsigned char *at = malloc(head + ins + blocks + f + operands + now);
  if (!at)
    return false;
  IR *to = (IR *)(void *)at;
  *to = *p;
  to->ins = (Inst *)(void *)(at += head);
  to->blocks = (Block *)(void *)(at += ins);
  to->f = (Function *)(void *)(at += blocks);
  to->operands = (uint32_t *)(void *)(at += f);
  Insertion c = {p, to, (uint32_t *)(void *)(at += operands),
                 PROGRAM_OPS - p->count};
  memcpy(to->blocks, p->blocks, blocks);
  memcpy(to->f, p->f, f);
  to->count = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    copy_function(&c, k, to->count, false);
    to->f[k].first = to->count;
    to->f[k].end = to->count = copy_function(&c, k, to->count, true);
  }
  to->cap.ins = to->count;
  *out = to;
  return true;
}
