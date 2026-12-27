/* The program that machine code is compared with. A call of a short function
   that only calculates means what the function says, so the witness reads that
   function in its place. Which calls these are follows from EryIR alone, and
   the maker of the code finds them for itself. Where the two do not agree the
   code does not do what is read here, and is refused.

   Every function is expanded from what was validated, down to the last call,
   and never from what was expanded before. */
#include "backend/check/check.h"
#include <stdlib.h>
#include <string.h>
enum {
  LEAST = 1, /* a body gives something that is not a parameter */
  MOST = 12,
  NO = 0 /* a call of it stays */
};
typedef struct {
  const IR *p;
  IR *made;
  unsigned char *length; /* of the body of each function, or NO */
  uint32_t total; /* instructions of the program, with what came in so far */
} Reading;
/* Numbers and truth values go in and come out, one step after the other, and
   nothing is asked of storage, slots, the host or a function that stays. */
static unsigned length_of(const Reading *r, unsigned k) {
  const IR *p = r->p;
  const Function *f = &p->f[k];
  const unsigned body = f->first + f->arity;
  unsigned n = 0;
  if (f->arity == 0 || f->slot != f->slot_end || f->block + 1 != f->block_end ||
      !is_primitive(f->returns) || p->blocks[f->block].value < body)
    return NO;
  for (unsigned at = f->first; at < f->end; at++) {
    const Inst *i = &p->ins[at];
    if (!is_primitive(i->type) || (i->elem && !is_primitive(i->elem)))
      return NO;
    if (at < body)
      continue;
    switch (i->op) {
    case CONSTANT:
    case ADD:
    case SUB:
    case MUL:
    case DIV:
    case REM:
    case EQ:
    case NE:
    case LT:
    case LE:
    case GT:
    case GE:
    case NOT:
    case BAND:
    case BOR:
    case BXOR:
    case SHL:
    case SHR:
    case BNOT:
    case NEG:
    case WADD:
    case WSUB:
    case WMUL:
    case CAST:
      n++;
      break;
    case CALL:
      if (r->length[i->target] == NO || p->f[i->target].module != f->module)
        return NO;
      n += r->length[i->target];
      break;
    default:
      return NO;
    }
    if (n > MOST)
      return NO;
  }
  return n >= LEAST ? n : NO;
}
static bool read_in(const Reading *r, unsigned k, const Inst *i) {
  return i->op == CALL && r->length[i->target] != NO &&
         r->p->f[i->target].module == r->p->f[k].module;
}
/* A value that goes into a body: its register, and whether it is a number that
   is known. */
typedef struct {
  uint32_t reg;
  bool known;
  uint64_t number;
} Given;
/* Whether an unsigned step with known numbers has a result, and not a trap. */
static bool settled(const Inst *i, const Given of[2], uint64_t *is) {
  static const uint64_t top[PRIMITIVES] = {
      [U8] = 0xff, [U16] = 0xffff, [U32] = 0xffffffff, [U64] = UINT64_MAX};
  const uint64_t limit = i->type < PRIMITIVES ? top[i->type] : 0;
  if (!limit || i->elem || i->n != 2 || !of[0].known || !of[1].known)
    return false;
  const uint64_t x = of[0].number, y = of[1].number;
  switch (i->op) {
  case ADD:
    *is = x + y;
    return *is >= x && *is <= limit;
  case SUB:
    *is = x - y;
    return y <= x;
  case SHL:
  case SHR:
    if (y > 63 || !(limit >> y)) /* the width of the type, or more */
      return false;
    *is = i->op == SHR ? x >> y : x << y;
    return i->op == SHR || (*is >> y == x && *is <= limit);
  default:
    return false;
  }
}
/* What function k makes of these values, written behind what is there. Gives
   where its result is. Each level writes at least one instruction of at most
   MOST, which bounds how deep this goes. */
static Given body_of(const Reading *r, unsigned k, const Given *given) {
  const IR *p = r->p;
  const Function *f = &p->f[k];
  Given at[ARGS + MOST];
  for (unsigned n = 0; n < f->end - f->first; n++) {
    const Inst *i = &p->ins[f->first + n];
    if (n < f->arity) {
      at[n] = given[n];
      continue;
    }
    Given of[ARGS] = {{0}};
    for (unsigned a = 0; a < i->n; a++)
      of[a] = at[i->arg[a] - f->first];
    if (i->op == CALL) {
      at[n] = body_of(r, i->target, of);
      continue;
    }
    Inst *made = &r->made->ins[r->made->count];
    *made = *i;
    for (unsigned a = 0; a < i->n; a++)
      made->arg[a] = of[a].reg;
    at[n] = (Given){r->made->count++, i->op == CONSTANT, 0};
    if (at[n].known)
      at[n].number = i->value;
    else if (settled(i, of, &at[n].number)) {
      at[n].known = true;
      *made = (Inst){
          .at = i->at, .op = CONSTANT, .type = i->type, .value = at[n].number};
    }
  }
  return at[p->blocks[f->block].value - f->first];
}
/* How far into the body the result of function k is. */
static unsigned result_at(const Reading *r, unsigned k) {
  const Function *f = &r->p->f[k];
  const uint32_t value = r->p->blocks[f->block].value;
  unsigned n = 0;
  for (unsigned at = f->first + f->arity; at < value; at++) {
    const Inst *i = &r->p->ins[at];
    n += i->op == CALL ? r->length[i->target] : 1;
  }
  const Inst *last = &r->p->ins[value];
  return last->op == CALL ? n + result_at(r, last->target) : n;
}
/* Function k, whose registers get their numbers before anything is written, as
   one may be read above where it is given a value. */
static void read_function(Reading *r, unsigned k, uint32_t *number,
                          unsigned char *stays) {
  const IR *p = r->p;
  IR *made = r->made;
  const Function *f = &p->f[k];
  uint32_t next = made->count, size = f->end - f->first;
  made->f[k].first = next;
  for (unsigned b = f->block; b < f->block_end; b++)
    for (unsigned at = p->blocks[b].first; at < p->blocks[b].end; at++) {
      const Inst *i = &p->ins[at];
      unsigned takes = 1;
      stays[at] = true;
      if (read_in(r, k, i) && size + r->length[i->target] - 1 <= OPS &&
          r->total + r->length[i->target] - 1 <= PROGRAM_OPS) {
        takes = r->length[i->target];
        size += takes - 1;
        r->total += takes - 1;
        stays[at] = false;
      }
      number[at] = next + (stays[at] ? 0 : result_at(r, i->target));
      next += takes;
    }
  for (unsigned b = f->block; b < f->block_end; b++) {
    const Block *from = &p->blocks[b];
    Block *to = &made->blocks[b];
    to->first = made->count;
    for (unsigned at = from->first; at < from->end; at++) {
      const Inst *i = &p->ins[at];
      uint32_t of[ARGS] = {0};
      for (unsigned a = 0; i->op != MAKE && a < i->n; a++)
        of[a] = number[i->arg[a]];
      if (!stays[at]) {
        Given given[ARGS] = {{0}};
        for (unsigned a = 0; a < i->n; a++) {
          const Inst *source = &p->ins[i->arg[a]];
          given[a] = (Given){of[a], source->op == CONSTANT, 0};
          if (given[a].known)
            given[a].number = source->value;
        }
        body_of(r, i->target, given);
        continue;
      }
      Inst *copy = &made->ins[made->count++];
      *copy = *i;
      for (unsigned a = 0; i->op != MAKE && a < i->n; a++)
        copy->arg[a] = of[a];
      for (unsigned m = 0; i->op == MAKE && m < i->n; m++)
        made->operands[i->arg[0] + m] = number[p->operands[i->arg[0] + m]];
    }
    to->end = made->count;
    if (from->term == BRANCH || (from->term == RETURN && f->returns != UNIT))
      to->value = number[from->value];
  }
  made->f[k].end = made->count;
}
bool witness_reading(const IR *p, IR **reading) {
  Reading r = {.p = p, .total = p->count};
  bool some = false;
  *reading = NULL;
  r.length = calloc(p->nf ? p->nf : 1, 1);
  if (!r.length)
    return false;
  uint64_t most = 0;
  for (unsigned k = 0; k < p->nf; k++) {
    const Function *f = &p->f[k];
    uint64_t size = f->end - f->first;
    r.length[k] = (unsigned char)length_of(&r, k);
    for (unsigned at = f->first; at < f->end; at++)
      if (read_in(&r, k, &p->ins[at])) {
        some = true;
        size += r.length[p->ins[at].target] - 1u;
      }
    most += size < OPS ? size : OPS;
  }
  if (!some) {
    free(r.length);
    return true;
  }
  if (most > PROGRAM_OPS)
    most = PROGRAM_OPS;
  const size_t ir = (sizeof(IR) + 15) / 16 * 16,
               ins = (size_t)most * sizeof(Inst),
               blocks = p->nb * sizeof(Block), f = p->nf * sizeof(Function),
               operands = p->noperands * sizeof(uint32_t);
  unsigned char *at = malloc(ir + ins + blocks + f + operands);
  uint32_t *number = malloc(p->count * (sizeof *number + 1));
  if (at && number) {
    r.made = (IR *)(void *)at;
    *r.made = *p;
    r.made->ins = (Inst *)(void *)(at + ir);
    r.made->blocks = (Block *)(void *)(at + ir + ins);
    r.made->f = (Function *)(void *)(at + ir + ins + blocks);
    r.made->operands = (uint32_t *)(void *)(at + ir + ins + blocks + f);
    memcpy(r.made->blocks, p->blocks, blocks);
    memcpy(r.made->f, p->f, f);
    r.made->count = 0;
    for (unsigned k = 0; k < p->nf; k++)
      read_function(&r, k, number, (unsigned char *)(number + p->count));
    r.made->cap.ins = r.made->count;
    *reading = r.made;
    at = NULL;
  }
  free(at);
  free(number);
  free(r.length);
  return *reading;
}
