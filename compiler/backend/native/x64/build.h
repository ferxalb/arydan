#ifndef BUILD_H
#define BUILD_H
/* Small steps that select.c, call.c and storage.c share: appending an
   instruction, naming where a value is, and moving one. */
#include "backend/native/x64/x64.h"
static inline Operand reg(uint32_t r) {
  return (Operand){REGISTER, {.reg = r}};
}
static inline Operand number(uint64_t v) {
  return (Operand){NUMBER, {.value = v}};
}
static inline Operand stack(uint32_t offset) {
  return (Operand){STACK, {.offset = offset}};
}
static inline bool same_operand(Operand a, Operand b) {
  return a.kind == b.kind && (a.kind == REGISTER ? a.reg == b.reg
                              : a.kind == NUMBER ? a.value == b.value
                                                 : a.offset == b.offset);
}
/* Whether an instruction can carry the constant, which it extends by sign. */
static inline bool encodes(uint64_t v) {
  return v <= INT32_MAX || v >= UINT64_MAX - INT32_MAX;
}
/* Whether select.c shows that a product with this constant fits by comparing
   the other factor. */
static inline bool limits_product(uint64_t by) { return by > 1 && encodes(by); }
static inline void put(Selection *s, Machine m) {
  if (s->n == s->room)
    s->overflow = true;
  else
    s->code[s->n++] = m;
}
static inline void two(Selection *s, MachineOp op, Operand to, Operand from) {
  put(s, (Machine){.op = (unsigned char)op, .to = to, .from = from});
}
static inline void one(Selection *s, MachineOp op, Operand to) {
  put(s, (Machine){.op = (unsigned char)op, .to = to});
}
static inline void jump(Selection *s, unsigned cc, uint32_t label) {
  put(s, (Machine){.op = M_JUMP, .cc = (unsigned char)cc, .label = label});
}
static inline void extend(Selection *s, Operand to, Operand from,
                          unsigned type) {
  put(s, (Machine){.op = M_EXTEND,
                   .bytes = (unsigned char)type_bytes(type),
                   .sign = is_signed(type),
                   .to = to,
                   .from = from});
}
/* Any move. One that no single instruction makes goes through rax. */
static inline void move(Selection *s, Operand to, Operand from) {
  if (same_operand(to, from))
    return;
  if (from.kind == AREA) {
    Operand r = to.kind == REGISTER ? to : reg(RAX);
    two(s, M_LEA, r, stack(from.offset));
    from = r;
    if (to.kind == REGISTER)
      return;
  }
  if (to.kind == STACK &&
      (from.kind == STACK || (from.kind == NUMBER && !encodes(from.value)))) {
    two(s, M_MOV, reg(RAX), from);
    from = reg(RAX);
  }
  two(s, M_MOV, to, from);
}
static inline Operand at_place(const Selection *s, uint32_t place) {
  if (place < PLACE_FRAME)
    return reg(place - PLACE_REG);
  return stack(8 * (s->w->frame - 1 - (place - PLACE_FRAME)));
}
/* Where the value of a scalar register is. */
static inline Operand value(const Selection *s, unsigned r) {
  uint64_t v;
  if (constant_value(s->w, r, &v))
    return number(v);
  return at_place(s, located(s->w, value_of(s->w, r)));
}
/* Where one value of any register is. */
static inline Operand part(const Selection *s, unsigned r, unsigned k) {
  const Work *w = s->w;
  if (frame_array(&s->p->ins[r])) {
    if (k)
      return number(w->extent[r - w->f->first]);
    Operand o = at_place(s, located(w, value_of(w, r)));
    o.kind = AREA;
    return o;
  }
  return k ? at_place(s, located(w, value_of(w, r) + k)) : value(s, r);
}
/* A constant in a register: in the one that has it throughout a loop, or else
   in `spare`. */
static inline Operand in_register(Selection *s, uint64_t v, uint32_t spare) {
  const Work *w = s->w;
  for (uint32_t k = 0; k < w->nsteady; k++) {
    const Steady *c = &w->steady[k];
    if (c->value == v && s->block >= c->first && s->block <= c->last)
      return reg(c->reg);
  }
  two(s, M_MOV, reg(spare), number(v));
  return reg(spare);
}
/* The same as `value`, but in the given register if no instruction could carry
   it. */
static inline Operand usable(Selection *s, unsigned r, uint32_t spare) {
  Operand o = value(s, r);
  if (o.kind != NUMBER || encodes(o.value))
    return o;
  return in_register(s, o.value, spare);
}
/* The same, and never a constant. */
static inline Operand held(Selection *s, unsigned r, uint32_t spare) {
  Operand o = value(s, r);
  if (o.kind != NUMBER)
    return o;
  two(s, M_MOV, reg(spare), o);
  return reg(spare);
}
/* Where a value goes that an instruction makes, or rax if nothing reads it. */
static inline Operand target(const Selection *s, uint32_t v) {
  uint32_t place = located(s->w, v);
  return place ? at_place(s, place) : reg(RAX);
}
static inline Operand result(const Selection *s, unsigned at) {
  return target(s, value_of(s->w, at));
}
/* The register to compute in, which must not be where `other` still is. */
static inline Operand workplace(Operand to, Operand other) {
  return to.kind == REGISTER && !same_operand(to, other) ? to : reg(RAX);
}
/* What the trap routine and those that allocate are told of a place in the
   source. The first half takes the code of the trap besides. */
static inline struct TrapSite trap_site(const Selection *s, Span at) {
  const Function *f = s->w->f;
  uint32_t module = f->module + 1u < module_count(s->p) ? f->module + 1u : 0;
  return (struct TrapSite){{at.start, at.end | module << 20}};
}
/* A jump to a trap if the condition holds. */
static inline void trap(Selection *s, unsigned cc, unsigned code, Span at) {
  if (s->traps == s->trap_room) {
    s->overflow = true;
    return;
  }
  s->trap[s->traps] = trap_site(s, at);
  s->trap[s->traps].what[0] |= code << 20;
  jump(s, cc, s->w->blocks + s->traps++);
}

/* call.c. Moves that happen together, those to registers at the end. Every
   other one is made at once, so no source of a later one may be its target.
   Each target is another register, of which ARM64 lends 23. */
typedef struct {
  Selection *s;
  Operand to[31], from[31];
  unsigned n;
} Moves;
void x64_together(Moves *, Operand to, Operand from);
void x64_finish(Moves *);
void x64_start(Selection *);
void x64_return(Selection *, const Block *);
void x64_call(Selection *, const Inst *, unsigned at);
void x64_routine(Selection *, unsigned routine);
/* storage.c. An operation on storage, structs or enums, and how many
   instructions it takes at most. */
bool x64_storage(Selection *, const Inst *, unsigned at);
uint32_t x64_most(const Selection *, const Inst *);
void x64_runs(Selection *);
void x64_to_enum(Selection *, const Inst *, unsigned at);
#endif
