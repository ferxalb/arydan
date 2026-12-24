/* Owning structs in the interpreter. The scalars of such a register lie among
   the struct members, one word for each leaf, and its buffers in places of
   their own. A place without cells holds no buffer, so the places are the only
   record of what a struct owns, and a trap releases what it finds in them. */
#include "machine.h"
/* The buffers of an owning struct change hands, from one register or place to
   another that holds none. */
static void hand(Ref *to, Ref *from, unsigned n) {
  for (unsigned k = 0; k < n; k++)
    to[k] = give(&from[k]);
}
/* An owning struct moves as one value: its scalars, then its buffers. */
bool carry(Machine *m, unsigned to, unsigned from, unsigned type, Span at) {
  if (!move(m, m->members + m->offset[to], m->members + m->offset[from],
            members_of(m, type), at))
    return false;
  hand(m->part + m->first[to], m->part + m->first[from],
       buffers_in(m->p, m->layout, type));
  return true;
}
/* Buffers go in the reverse of the order in which they are declared. */
static void discard_all(Machine *m, Ref *part, unsigned n) {
  while (n > 0)
    discard(m, &part[--n]);
}
/* Puts what a register holds into a member: a scalar, a struct or a buffer.
   The place holds no buffer. */
static void place(Machine *m, unsigned type, uint64_t *to, Ref *part,
                  unsigned from) {
  unsigned n = members_of(m, type);
  if (type >= BUFFER)
    *part = give(&m->r[from]);
  else if (!n)
    *to = m->v[from];
  else {
    memcpy(to, m->members + m->offset[from], n * sizeof *to);
    unsigned buffers = buffers_in(m->p, m->layout, type);
    if (buffers)
      hand(part, m->part + m->first[from], buffers);
  }
}
/* Every instruction that makes, moves, changes or reaches into an owning
   struct. */
bool owning(Machine *m, const Inst *i, unsigned j) {
  const IR *p = m->p;
  const Layout *l = m->layout;
  uint64_t *v = m->v;
  if (i->op == MAKE) {
    const Type *d = &p->types[i->type - TYPE_FIRST];
    if (!spend(m, members_of(m, i->type), i->at))
      return false;
    for (unsigned k = 0; k < d->count; k++) {
      unsigned field = d->first + k;
      place(m, p->field_type[field], m->members + m->offset[j] + l->leaf[field],
            m->part + m->first[j] + l->buffer[field],
            p->operands[i->arg[0] + k]);
    }
    return true;
  }
  unsigned base = i->arg[0], type = p->ins[base].type;
  Ref *part = m->part + m->first[base];
  uint64_t *leaf = m->members + m->offset[base] + i->target;
  switch (i->op) {
  case MOVE:
    return carry(m, j, base, type, i->at);
  case REFILL:
    return carry(m, base, i->arg[1], type, i->at);
  case DROP:
    discard_all(m, part, buffers_in(p, l, type));
    return true;
  case EXTRACT: {
    unsigned n = members_of(m, i->type);
    if (n)
      return move(m, m->members + m->offset[j], leaf, n, i->at);
    v[j] = *leaf;
    return true;
  }
  case REPLACE: {
    Shape s = shape_of(p, l, i->elem);
    if (members_of(m, i->elem) && !spend(m, s.leaves, i->at))
      return false;
    Place where = {0};
    if (s.buffers && !find_member(p, l, type, i->target, i->elem, &where))
      return stop(m, 301, i->at, "invalid instruction");
    discard_all(m, part + where.buffer, s.buffers);
    place(m, i->elem, leaf, part + where.buffer, i->arg[1]);
    return true;
  }
  default:
    break;
  }
  const Ref *b = part + i->target;
  uint64_t x = i->n > 1 ? v[i->arg[1]] : 0;
  switch (i->op) {
  case LEN:
    v[j] = b->n;
    return true;
  case INDEX:
    if (x >= b->n)
      return stop(m, 403, i->at, "index out of bounds");
    v[j] = read_element(b->cells, x, i->type);
    return true;
  case SET:
    if (x >= b->n)
      return stop(m, 403, i->at, "index out of bounds");
    write_element(b->cells, x, i->elem, v[i->arg[2]]);
    return true;
  case SLICE:
  case BORROW: {
    uint64_t high = v[i->arg[2]];
    if (x > high || high > b->n)
      return stop(m, 404, i->at, "slice range out of bounds");
    m->r[j] =
        (Ref){(unsigned char *)b->cells + x * type_bytes(i->elem), high - x};
    return true;
  }
  default:
    return stop(m, 301, i->at, "invalid instruction");
  }
}
/* Finds the instructions on owning structs and gives each such register a place
   for its buffers. Returns how many places there are: at most the scalar
   members that validation bounds, since each is one of those too. */
unsigned owning_places(const IR *p, const Layout *l, unsigned char *code,
                       unsigned char mark, uint16_t *first) {
  unsigned parts = 0;
  for (unsigned j = 0; j < p->count; j++) {
    const Inst *i = &p->ins[j];
    unsigned n = buffers_in(p, l, i->type);
    first[j] = (uint16_t)parts;
    parts += n;
    if (i->op == MAKE)
      code[j] = n ? mark : code[j];
    else if (i->n &&
             (i->op == LEN || i->op == INDEX || i->op == SET ||
              i->op == SLICE || i->op >= BORROW) &&
             buffers_in(p, l, p->ins[i->arg[0]].type))
      code[j] = mark;
  }
  return parts;
}
