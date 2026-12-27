/* What each instruction and each branch says of the values of its block, and
   which checks, loads and divisions that makes unnecessary. */
#include "backend/native/facts.h"
#include <string.h>
static void leave_out(Inference *s, unsigned at, unsigned what) {
  s->w->leaves_out = true;
  s->w->omit[at - s->w->f->first] |= (unsigned char)what;
}

/* What each instruction adds. */
#define BIT(op) (UINT64_C(1) << (op))
static bool relevant(unsigned op) {
  const uint64_t these = BIT(ADD) | BIT(SUB) | BIT(DIV) | BIT(REM) | BIT(SHL) |
                         BIT(SHR) | BIT(BAND) | BIT(INDEX) | BIT(SET) |
                         BIT(SLICE) | BIT(BORROW);
  return op < 64 && (these >> op & 1);
}
static void plus(Inference *s, unsigned at, Ref a, Ref b) {
  uint32_t v = value_of(s->w, at);
  const Inst *i = &s->w->p->ins[at];
  if (i->type == U64 ? sums(s, a, b)
                     : sums_within(s, a, b, type_mask(i->type)))
    leave_out(s, at, OMIT_FIRST);
  Ref r = {v, 0};
  if (s->relevant <= RELEVANT && (numeral(a) || numeral(b))) {
    Ref n = numeral(a) ? a : b, other = numeral(a) ? b : a;
    if (other.add + n.add <= FAR)
      r = (Ref){other.node, other.add + n.add};
  }
  define(s, v, r, v);
  if (r.node == v) {
    order(s, a, 0, r, NOWHERE);
    order(s, b, 0, r, NOWHERE);
  }
}
static void minus(Inference *s, unsigned at, Ref a, Ref b) {
  uint32_t v = value_of(s->w, at);
  unsigned type = s->w->p->ins[at].type;
  if (!is_signed(type) && ordered(s, b, 0, a) &&
      (type == U64 || within(s, a, type_mask(type))))
    leave_out(s, at, OMIT_FIRST);
  Ref r = {v, 0};
  if (s->relevant <= RELEVANT && numeral(b) && a.add - b.add >= -FAR)
    r = (Ref){a.node, a.add - b.add};
  define(s, v, r, v);
  if (r.node == v) {
    order(s, r, 0, a, NOWHERE);
    order(s, b, 0, a, NOWHERE);
  }
}
/* The number that a sum or a difference with the same operands had. */
static void repeated(Inference *s, unsigned at) {
  const Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint64_t c, d;
  if (!constant_value(w, i->arg[1], &c))
    return;
  uint32_t x = same_of(s, value_of(w, i->arg[0])), v = value_of(w, at);
  enum { BACK = 24 };
  unsigned first = w->p->blocks[w->f->block + s->block].first;
  for (unsigned k = at, n = 0; k-- > first && n < BACK; n++) {
    const Inst *j = &w->p->ins[k];
    if (j->op == i->op && j->type == i->type &&
        same_of(s, value_of(w, j->arg[0])) == x &&
        constant_value(w, j->arg[1], &d) && c == d) {
      s->same[v] = same_of(s, value_of(w, k));
      return;
    }
  }
}
static bool agree(uint32_t a, uint64_t x, uint32_t b, uint64_t y) {
  return a == b && (a != NOWHERE || x == y);
}
/* A register as a number that is the same for the same value. */
static uint32_t identity(const Inference *s, unsigned reg, uint64_t *constant) {
  *constant = 0;
  return constant_value(s->w, reg, constant) ? NOWHERE
                                             : same_of(s, value_of(s->w, reg));
}
/* Whether an earlier instruction has done this division, or can. */
static bool divides_again(Inference *s, unsigned at) {
  Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint64_t constant;
  uint32_t x = same_of(s, value_of(w, i->arg[0])),
           d = identity(s, i->arg[1], &constant);
  uint64_t least;
  if (constant_value(w, i->arg[0], &least) ||
      (d == NOWHERE && !(constant & (constant - 1))))
    return false;
  for (uint32_t k = 0; k < s->divideds; k++) {
    Divided *q = &s->divided[k];
    const Inst *j = &w->p->ins[q->at];
    if (q->x != x || !agree(q->d, q->constant, d, constant) ||
        j->type != i->type)
      continue;
    if (j->op == i->op) {
      /* The very same. Only this block knows that its result is that. */
      if (w->home[value_of(w, q->at)] != s->block)
        return false;
      w->alias[value_of(w, at)] = value_of(w, q->at);
    } else if ((w->partner[q->at - w->f->first] != NOWHERE &&
                w->partner[q->at - w->f->first] != at) ||
               q->other != NOWHERE || (is_signed(i->type) && d == NOWHERE) ||
               (d == NOWHERE && q->fact != NOWHERE))
      return false;
    else {
      q->other = at;
      w->partner[q->at - w->f->first] = at;
      w->partner[at - w->f->first] = at;
    }
    needs_fact(s, q->fact);
    leave_out(s, at, OMIT_FIRST);
    return true;
  }
  if (s->divideds == KNOWNS)
    memmove(s->divided, s->divided + 1, --s->divideds * sizeof *s->divided);
  s->divided[s->divideds++] = (Divided){x, d, at, NOWHERE, NOWHERE, constant};
  return false;
}
static void division(Inference *s, unsigned at, Ref a, Ref b) {
  Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint32_t v = value_of(w, at);
  Ref r = {v, 0};
  fresh(s, v);
  if (!divides_again(s, at) && !numeral(b) && !is_signed(i->type) &&
      ordered(s, (Ref){ZERO, 0}, 1, b))
    leave_out(s, at, OMIT_FIRST);
  if (is_signed(i->type))
    return;
  order(s, (Ref){ZERO, 0}, 1, b, NOWHERE);
  if (i->op == REM)
    order(s, r, 1, b, NOWHERE);
  order(s, r, 0, a, NOWHERE);
}
/* A write leaves only what lies elsewhere: in another array of the frame, or
   at another distance from the same index. */
static void written(Inference *s, uint32_t base, bool array, Ref index) {
  uint32_t kept = 0;
  for (uint32_t k = 0; k < s->helds; k++) {
    const Held *h = &s->held[k];
    if (h->base == base ? h->at.node == index.node && h->at.add != index.add
                        : h->array && array)
      s->held[kept++] = *h;
  }
  s->helds = kept;
}
static void hold(Inference *s, Held h) {
  if (s->helds == KNOWNS)
    memmove(s->held, s->held + 1, --s->helds * sizeof *s->held);
  s->held[s->helds++] = h;
}
/* INDEX and SET. */
static void element(Inference *s, unsigned at) {
  Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  bool reads = i->op == INDEX, array = frame_array(&w->p->ins[i->arg[0]]);
  uint32_t base = value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], i->target);
  Ref index = operand(s, i->arg[1]),
      length = array ? whole(w->extent[i->arg[0] - w->f->first], base + 1)
                     : ref_of(s, base + 1);
  uint64_t constant;
  if (!(numeral(index) && numeral(length)) && ordered(s, index, 1, length))
    leave_out(s, at, OMIT_FIRST);
  order(s, index, 1, length, NOWHERE);
  Held h = {.base = base,
            .fact = NOWHERE,
            .at = index,
            .type = reads ? i->type : i->elem,
            .array = array};
  h.index = identity(s, i->arg[1], &h.constant);
  if (reads)
    fresh(s, value_of(w, at));
  if (s->relevant > RELEVANT) {
    s->helds = reads ? s->helds : 0;
    return;
  }
  if (!reads) {
    h.value = value_of(w, i->arg[2]);
    written(s, base, array, index);
    if (!constant_value(w, i->arg[2], &constant))
      hold(s, h);
    return;
  }
  h.value = value_of(w, at);
  for (uint32_t k = 0; k < s->helds; k++) {
    const Held *o = &s->held[k];
    if (o->base != base || o->type != h.type ||
        !agree(o->index, o->constant, h.index, h.constant))
      continue;
    define(s, h.value, ref_of(s, o->value), same_of(s, o->value));
    needs_fact(s, o->fact);
    w->alias[h.value] = o->value;
    leave_out(s, at, OMIT_ACCESS);
    return;
  }
  hold(s, h);
}
static void window(Inference *s, unsigned at) {
  Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint32_t base = value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], i->target),
           v = value_of(w, at);
  Ref low = operand(s, i->arg[1]), high = operand(s, i->arg[2]),
      length = frame_array(&w->p->ins[i->arg[0]])
                   ? whole(w->extent[i->arg[0] - w->f->first], base + 1)
                   : ref_of(s, base + 1);
  if (ordered(s, low, 0, high))
    leave_out(s, at, OMIT_FIRST);
  order(s, low, 0, high, NOWHERE);
  if (ordered(s, high, 0, length))
    leave_out(s, at, OMIT_SECOND);
  order(s, high, 0, length, NOWHERE);
  fresh(s, v);
  fresh(s, v + 1);
  if (s->relevant > RELEVANT)
    return;
  if (numeral(low) && high.add - low.add >= -FAR)
    define(s, v + 1, (Ref){high.node, high.add - low.add}, v + 1);
  else
    order(s, (Ref){v + 1, 0}, 0, high, NOWHERE);
}
/* A conversion that keeps the value whatever it is. */
bool converts_all(const Work *w, const Inst *i) {
  if (i->op != CAST || i->type >= TYPE_FIRST)
    return false;
  if (!is_integer(i->elem))
    return is_enum(w->p, i->elem);
  if (is_signed(i->elem) != is_signed(i->type))
    return !is_signed(i->elem) && type_bytes(i->type) > type_bytes(i->elem);
  return type_bytes(i->type) >= type_bytes(i->elem);
}
void infer_instruction(Inference *s, unsigned at) {
  Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint32_t v = value_of(w, at), slot;
  s->relevant += relevant(i->op);
  switch (i->op) {
  case PARAM:
  case CONSTANT:
  case SIZE_OF:
  case ALIGN_OF:
  case REGION_ENTER:
    return;
  case LOAD:
  case STORE:
    slot = slot_value(w, i);
    if ((i->op == LOAD ? i->type : i->elem) >= TYPE_FIRST &&
        parts_of(w, i->op == LOAD ? i->type : i->elem) > 1)
      return;
    if (i->op == LOAD)
      define(s, v, ref_of(s, slot), same_of(s, slot));
    else {
      uint32_t x = value_of(w, i->arg[0]);
      define(s, slot, operand(s, i->arg[0]), same_of(s, x));
    }
    return;
  case ADD:
  case SUB: {
    Ref a = operand(s, i->arg[0]), b = operand(s, i->arg[1]);
    if (is_signed(i->type))
      fresh(s, v);
    else if (i->op == ADD)
      plus(s, at, a, b);
    else
      minus(s, at, a, b);
    repeated(s, at);
    return;
  }
  case MUL:
    fresh(s, v);
    if (i->type == U64 &&
        multiplies(s, operand(s, i->arg[0]), operand(s, i->arg[1])))
      leave_out(s, at, OMIT_FIRST);
    return;
  case DIV:
  case REM:
    division(s, at, operand(s, i->arg[0]), operand(s, i->arg[1]));
    return;
  case SHL:
  case SHR: {
    Ref n = operand(s, i->arg[1]),
        bits = {ZERO, 8 * (int64_t)type_bytes(i->type)};
    fresh(s, v);
    if (!numeral(n) && ordered(s, n, 1, bits))
      leave_out(s, at, OMIT_FIRST);
    order(s, n, 1, bits, NOWHERE);
    if (i->op == SHR && !is_signed(i->type))
      order(s, (Ref){v, 0}, 0, operand(s, i->arg[0]), NOWHERE);
    return;
  }
  case BAND:
    fresh(s, v);
    if (!is_signed(i->type))
      for (unsigned k = 0; k < 2; k++)
        order(s, (Ref){v, 0}, 0, operand(s, i->arg[k]), NOWHERE);
    return;
  case CAST:
    fresh(s, v);
    if (converts_all(w, i)) {
      uint32_t x = value_of(w, i->arg[0]);
      define(s, v, operand(s, i->arg[0]), same_of(s, x));
      uint64_t constant;
      if (!constant_value(w, i->arg[0], &constant))
        w->alias[v] = x;
    }
    return;
  case LEN: {
    unsigned type = w->p->ins[i->arg[0]].type;
    if (frame_array(&w->p->ins[i->arg[0]]))
      return;
    uint32_t x =
        value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], i->target) + 1;
    define(s, v, ref_of(s, x), same_of(s, x));
    /* A window has one length as long as it lives, an owner may not. */
    if (reference(type) && type != HEAP)
      w->alias[v] = x;
    return;
  }
  case INDEX:
  case SET:
    element(s, at);
    return;
  case SLICE:
  case BORROW:
    window(s, at);
    return;
  case REFILL:
  case REPLACE:
    /* A value of a register changes, so whatever speaks of it is dropped, and
       every value is again only itself. */
    s->now++;
    s->nedges = s->helds = s->divideds = 0;
    s->fresh = false;
    return;
  case CALL:
    if (constant_call(w, i)) /* it does nothing */
      return;
    /* fallthrough */
  case MOVE:
  case REGION_EXIT:
  case ALLOC:
  case NEW:
  case ARRAY:
  case COPY:
  case DROP:
  case MAKE:
  case INSERT:
  case READ_IN:
  case WRITE_OUT: /* writes nothing, but the witness trusts no routine so far */
  case WRITE_ERR:
  case ARG_COUNT:
  case ARG_GET:
  case READ_FILE:
  case CREATE_FILE:
  case CLOCK:
  case NET_LISTEN:
  case NET_CONNECT:
  case NET_WAIT:
  case NET_READABLE:
  case NET_WRITABLE:
  case NET_ACCEPT:
  case NET_RECEIVE:
  case NET_SEND:
  case NET_CLOSE:
  case NETX_BIND:
  case NETX_CONNECT:
  case NETX_ACCEPT:
  case NETX_RECV:
  case NETX_SEND:
  case NETX_WAIT:
  case NETX_CTL:
  case NETX_TLS_CONFIG:
  case NETX_RESOLVE:
  case PUT_BYTES:
    /* Whatever may write, release, or give up storage. */
    s->helds = 0;
    /* fallthrough */
  case FIND_BYTE:
  case COUNT_BYTE:
  case EQUAL_BYTES:
  case PREFIX_BYTES:
  default: {
    Range to = writes_of(w, at);
    for (uint32_t k = to.first; k < to.first + to.n; k++)
      fresh(s, k);
  }
  }
}
/* What a branch that goes one way says. */
void infer_branch(Inference *s, const Block *b, bool taken) {
  const Work *w = s->w;
  const Inst *i = &w->p->ins[b->value];
  if (b->value < b->first || b->value >= b->end || i->op < EQ || i->op > GE ||
      is_signed(i->elem))
    return;
  Ref x = operand(s, i->arg[0]), y = operand(s, i->arg[1]);
  static const unsigned char opposite[] = {NE, EQ, GE, GT, LE, LT};
  unsigned op = taken ? i->op : opposite[i->op - EQ];
  if (op == LT || op == LE)
    order(s, x, op == LT, y, NOWHERE);
  else if (op == GT || op == GE)
    order(s, y, op == GT, x, NOWHERE);
  else if (op == EQ) {
    order(s, x, 0, y, NOWHERE);
    order(s, y, 0, x, NOWHERE);
  } else if (numeral(y) && !y.add)
    order(s, y, 1, x, NOWHERE);
  else if (numeral(x) && !x.add)
    order(s, x, 1, y, NOWHERE);
}
