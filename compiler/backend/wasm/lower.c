/* One function of EryIR as a table of numbers, without any pointer or name of
   the compiler, for the emitter that is written in Erydan:
     0 records        3 module, 0 for the root   6 where the blocks begin
     1 blocks         4 parameters               7 where the arguments begin
     2 slots          5 type of the result
   then 12 numbers for each record, 6 for each block and the arguments of all
   calls. A record is an operation, type, element type, target, three operands,
   its span, how many operands are registers, and two places that the emitter
   fills. A struct that owns nothing is its scalars, each with a record of its
   own, and one that a function gives back goes through a place in memory. */
#include "backend/wasm/unit.h"
#include <stdlib.h>
#include <string.h>
/* The operations of the emitter, by those of EryIR. What is not here is not in
   the profile, so one that is added to EryIR is refused. */
enum {
  W_CONSTANT = 1,
  W_ARRAY,
  W_COPY,
  W_CAST = 27,
  W_LOAD,
  W_STORE,
  W_CALL,
  W_TAKE = 40, /* a scalar of a struct that a call gave back */
  W_GIVE,
  W_VARIANT, /* a number that has to be one of the arguments, two for each */
  W_ENTER,
  W_EXIT,
  W_ALLOC
};
static const unsigned char form[OPCODES] = {
    [CONSTANT] = W_CONSTANT,
    [ARRAY] = W_ARRAY,
    [COPY] = W_COPY,
    [ADD] = 5,
    [SUB] = 6,
    [MUL] = 7,
    [DIV] = 8,
    [REM] = 9,
    [NEG] = 10,
    [BNOT] = 11,
    [BAND] = 12,
    [BOR] = 13,
    [BXOR] = 14,
    [SHL] = 15,
    [SHR] = 16,
    [WADD] = 17,
    [WSUB] = 18,
    [WMUL] = 19,
    [EQ] = 20,
    [NE] = 21,
    [LT] = 22,
    [LE] = 23,
    [GT] = 24,
    [GE] = 25,
    [NOT] = 26,
    [CAST] = W_CAST,
    [LOAD] = W_LOAD,
    [STORE] = W_STORE,
    [CALL] = W_CALL,
    [REGION_ENTER] = W_ENTER,
    [REGION_EXIT] = W_EXIT,
    [ALLOC] = W_ALLOC,
    [LEN] = 31,
    [INDEX] = 32,
    [SET] = 33,
    [SLICE] = 34,
    [BORROW] = 34,
    [PUT_BYTES] = 35,
    [FIND_BYTE] = 36,
    [COUNT_BYTE] = 37,
    [EQUAL_BYTES] = 38,
    [PREFIX_BYTES] = 39,
    /* Lowered to the above. */
    [SIZE_OF] = W_CONSTANT,
    [ALIGN_OF] = W_CONSTANT,
    [MAKE] = W_CAST,
    [FIELD] = W_CAST,
    [INSERT] = W_CAST};
uint32_t wasm_scalar(const IR *p, unsigned t) {
  if (is_enum(p, t))
    t = declared(p, t)->backing;
  if (!is_primitive(t))
    return 0;
  return type_bytes(t) | (is_signed(t) ? WASM_SIGNED : 0u) |
         (t == BOOL ? WASM_BOOL : 0u);
}
uint32_t wasm_value(const IR *p, const Inst *i) {
  if (i->type == OWN || i->type == VIEW || i->type == LOAN)
    return type_bytes(i->elem) | WASM_SLICE |
           (i->type == LOAN ? WASM_EXCLUSIVE : 0u);
  return wasm_scalar(p, i->type);
}
unsigned wasm_leaves(const Unit *u, unsigned t, uint32_t *types) {
  const IR *p = u->p;
  if (!is_struct(p, t)) {
    if (types)
      *types = wasm_scalar(p, t);
    return t != UNIT;
  }
  const Type *d = declared(p, t);
  for (unsigned k = 0; types && k < d->count; k++)
    types += wasm_leaves(u, p->field_type[d->first + k], types);
  return u->layout.type[t - TYPE_FIRST].leaves;
}
/* A scalar, or a struct of nothing else. */
static bool plain(const Unit *u, unsigned t) {
  return is_struct(u->p, t) ? !u->layout.type[t - TYPE_FIRST].buffers
                            : wasm_scalar(u->p, t) != 0;
}
bool wasm_takes(const Unit *u, const Inst *i) {
  if (i->op == PARAM)
    return wasm_value(u->p, i) || plain(u, i->type);
  if (!form[i->op])
    return false;
  if (i->op == REGION_ENTER || i->op == REGION_EXIT)
    return true;
  if (i->op == SET)
    return is_primitive(i->elem);
  if (i->op == STORE)
    return plain(u, i->elem);
  /* An owner that LEN and the others may name is no value here either, as
     whatever makes one is refused. */
  return wasm_value(u->p, i) || plain(u, i->type) ||
         (i->op == CALL && i->type == UNIT);
}
static const Inst *fixed_array(const IR *p, const Inst *i) {
  while (i->op == COPY)
    i = &p->ins[i->arg[0]];
  return i;
}
uint32_t wasm_storage(const IR *p, const Inst *i) {
  return ((uint32_t)fixed_array(p, i)->value * type_bytes(i->elem) + 7) / 8 * 8;
}
/* The records that an instruction becomes. */
static uint32_t records(const Unit *u, const Inst *i) {
  if (i->op == STORE)
    return wasm_leaves(u, i->elem, NULL);
  if (i->op == CALL)
    return is_struct(u->p, i->type) ? 1 + wasm_leaves(u, i->type, NULL) : 1;
  return is_struct(u->p, i->type) ? wasm_leaves(u, i->type, NULL) : 1;
}
static bool to_enum(const IR *p, const Inst *i) {
  return i->op == CAST && is_enum(p, i->type);
}
static uint32_t *record(const Unit *u, uint32_t k) {
  return u->table + HEAD + (size_t)k * STEP;
}
static uint32_t of(const Unit *u, const Function *f, uint32_t reg) {
  return u->first[reg - f->first];
}
/* Record k gives the value of another. */
static void same(const Unit *u, uint32_t k, uint32_t from, uint32_t type) {
  uint32_t *t = record(u, k);
  t[0] = W_CAST;
  t[1] = t[2] = type;
  t[4] = from;
  t[9] = 1;
}
static uint32_t member(const Unit *u, unsigned type, uint32_t target) {
  return u->layout.leaf[declared(u->p, type)->first + target];
}
/* MAKE, FIELD, INSERT and what moves a value between slots. */
static bool moved(const Unit *u, const Function *f, const Inst *i, uint32_t k) {
  const IR *p = u->p;
  uint32_t types[AGG_BYTES];
  const bool stores = i->op == STORE;
  const uint32_t n = wasm_leaves(u, stores ? i->elem : i->type, types);
  switch (i->op) {
  case PARAM:
    for (uint32_t x = 0; x < n; x++)
      record(u, k + x)[1] = types[x];
    return true;
  case LOAD:
  case STORE:
    for (uint32_t x = 0; x < n; x++) {
      uint32_t *t = record(u, k + x);
      t[0] = form[i->op];
      t[1] = stores ? 0 : types[x];
      t[2] = stores ? types[x] : 0;
      t[3] = u->slot[i->target - f->slot] + x;
      if (stores) {
        t[4] = of(u, f, i->arg[0]) + x;
        t[9] = 1;
      }
    }
    return true;
  case FIELD: {
    const uint32_t from = of(u, f, i->arg[0]) +
                          member(u, p->ins[i->arg[0]].type, i->target);
    for (uint32_t x = 0; x < n; x++)
      same(u, k + x, from + x, types[x]);
    return true;
  }
  case MAKE: {
    const Type *d = declared(p, i->type);
    for (uint32_t m = 0, x = 0; m < d->count; m++) {
      const uint32_t from = of(u, f, p->operands[i->arg[0] + m]);
      const uint32_t end =
          x + wasm_leaves(u, p->field_type[d->first + m], NULL);
      for (uint32_t low = x; x < end; x++)
        same(u, k + x, from + (x - low), types[x]);
    }
    return true;
  }
  case INSERT: {
    const uint32_t low = member(u, i->type, i->target);
    const uint32_t end =
        low + wasm_leaves(
                  u, p->field_type[declared(p, i->type)->first + i->target],
                  NULL);
    for (uint32_t x = 0; x < n; x++)
      same(u, k + x,
           x >= low && x < end ? of(u, f, i->arg[1]) + (x - low)
                               : of(u, f, i->arg[0]) + x,
           types[x]);
    return true;
  }
  default:
    return false;
  }
}
static void call(Unit *u, const Function *f, const Inst *i, uint32_t k) {
  uint32_t *t = record(u, k);
  const uint32_t from = u->table[7];
  t[0] = W_CALL;
  t[1] = is_struct(u->p, i->type) ? 0 : wasm_scalar(u->p, i->type);
  t[3] = u->position[i->target] - 1;
  t[4] = (uint32_t)u->size - from;
  for (unsigned x = 0; x < i->n; x++) {
    const Inst *a = &u->p->ins[i->arg[x]];
    const uint32_t n =
        is_struct(u->p, a->type) ? wasm_leaves(u, a->type, NULL) : 1;
    for (uint32_t y = 0; y < n; y++)
      u->table[u->size++] = of(u, f, i->arg[x]) + y;
    t[5] += n;
  }
  if (!is_struct(u->p, i->type))
    return;
  uint32_t types[AGG_BYTES];
  const uint32_t n = wasm_leaves(u, i->type, types);
  for (uint32_t x = 0; x < n; x++) {
    uint32_t *r = record(u, k + 1 + x);
    r[0] = W_TAKE;
    r[1] = types[x];
    r[3] = WASM_STATIC + 8 * x;
  }
}
static void lower(Unit *u, const Function *f, const Inst *i, uint32_t k,
                  uint32_t *fixed) {
  const IR *p = u->p;
  if (i->op == CALL) {
    call(u, f, i, k);
    return;
  }
  if ((i->op != PARAM || is_struct(p, i->type)) && moved(u, f, i, k))
    return;
  uint32_t *t = record(u, k);
  t[0] = form[i->op];
  t[1] = i->op == SET ? 0 : wasm_value(p, i);
  t[2] = wasm_scalar(p, i->elem);
  t[7] = i->at.start;
  t[8] = i->at.end;
  if (t[0] == W_CONSTANT) {
    uint64_t v = i->value;
    if (i->op != CONSTANT) {
      const Shape s = shape_of(p, &u->layout, i->target);
      v = i->op == SIZE_OF ? s.size : s.align;
    }
    t[4] = (uint32_t)v;
    t[5] = (uint32_t)(v >> 32);
    return;
  }
  if (i->op == ARRAY || i->op == COPY) {
    t[3] = *fixed;
    *fixed += wasm_storage(p, i);
    t[i->op == ARRAY ? 4 : 5] = (uint32_t)fixed_array(p, i)->value;
  }
  if (i->op == REGION_ENTER || i->op == REGION_EXIT)
    t[3] = u->marks + 16 * (i->target - 1);
  if (to_enum(p, i)) {
    const Type *d = declared(p, i->type);
    t[0] = W_VARIANT;
    t[5] = (uint32_t)u->size - u->table[7];
    t[6] = 2u * d->count;
    for (unsigned v = 0; v < d->count; v++) {
      const uint64_t one = p->variant_value[d->first + v];
      u->table[u->size++] = (uint32_t)one;
      u->table[u->size++] = (uint32_t)(one >> 32);
    }
  }
  if (i->op == PARAM || i->op == ARRAY)
    return;
  t[9] = i->n;
  for (unsigned x = 0; x < i->n; x++)
    t[4 + x] = of(u, f, i->arg[x]);
}
/* Where each instruction and slot goes. Gives how many records there are, and
   the arguments of all calls. */
static uint32_t place(Unit *u, const Function *f, uint32_t *arguments) {
  const IR *p = u->p;
  uint32_t n = 0;
  *arguments = 0;
  for (unsigned b = f->block; b < f->block_end; b++) {
    for (unsigned j = p->blocks[b].first; j < p->blocks[b].end; j++) {
      const Inst *i = &p->ins[j];
      /* What a call gives back as a struct lies behind the call. */
      u->first[j - f->first] = n + (i->op == CALL && is_struct(p, i->type));
      n += records(u, i);
      if (to_enum(p, i))
        *arguments += 2u * declared(p, i->type)->count;
      for (unsigned x = 0; i->op == CALL && x < i->n; x++) {
        const unsigned type = p->ins[i->arg[x]].type;
        *arguments += is_struct(p, type) ? wasm_leaves(u, type, NULL) : 1;
      }
    }
    if (p->blocks[b].term == RETURN && is_struct(p, f->returns))
      n += wasm_leaves(u, f->returns, NULL);
  }
  return n;
}
bool wasm_table(Unit *u, unsigned k, uint32_t *fixed) {
  const IR *p = u->p;
  const Function *f = &p->f[k];
  uint32_t arguments, slots = 0;
  const uint32_t n = place(u, f, &arguments), m = f->block_end - f->block;
  for (unsigned s = f->slot; s < f->slot_end; s++) {
    u->slot[s - f->slot] = slots;
    slots += wasm_leaves(u, p->slots[s], NULL);
  }
  free(u->table);
  u->table = calloc(HEAD + (size_t)n * STEP + (size_t)m * BLOCK + arguments,
                    sizeof *u->table);
  if (!u->table)
    return false;
  uint32_t *t = u->table;
  const bool gives = is_struct(p, f->returns);
  t[0] = n;
  t[1] = m;
  t[2] = slots;
  t[3] = module_source(u->program, f->module) ? f->module + 1u : 0;
  t[5] = gives ? 0 : wasm_scalar(p, f->returns);
  t[6] = HEAD + n * STEP;
  t[7] = t[6] + m * BLOCK;
  u->size = t[7];
  for (unsigned x = 0; x < f->arity; x++) {
    const unsigned type = p->ins[f->first + x].type;
    t[4] += is_struct(p, type) ? wasm_leaves(u, type, NULL) : 1;
  }
  uint32_t next = 0;
  for (uint32_t b = 0; b < m; b++) {
    const Block *x = &p->blocks[f->block + b];
    uint32_t *to = t + t[6] + b * BLOCK;
    to[0] = next;
    for (unsigned j = x->first; j < x->end; j++) {
      lower(u, f, &p->ins[j], next, fixed);
      next += records(u, &p->ins[j]);
    }
    if (x->term == RETURN && gives)
      for (uint32_t y = 0; y < wasm_leaves(u, f->returns, NULL); y++) {
        uint32_t *r = record(u, next++);
        r[0] = W_GIVE;
        r[3] = WASM_STATIC + 8 * y;
        r[4] = of(u, f, x->value) + y;
        r[9] = 1;
      }
    to[1] = next;
    to[2] = x->term == JUMP ? 1 : x->term == BRANCH ? 2 : 3;
    if (x->term == BRANCH || (x->term == RETURN && t[5]))
      to[3] = of(u, f, x->value);
    if (x->term != RETURN)
      to[4] = x->to - f->block;
    if (x->term == BRANCH)
      to[5] = x->other - f->block;
  }
  return true;
}
