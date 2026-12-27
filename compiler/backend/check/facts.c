/* Why a check may be missing. A claim says which checks the code leaves out,
   which loads it answers from a value it has, and what holds where a block
   starts. None of that is believed. A check that is left out is shown here to
   pass, from what the block has established before it, and what is claimed of a
   block is shown on every way into it, those back from a loop among them. So a
   claim about a loop is an induction, and one that does not carry itself round
   the loop is refused.

   Orders are x + k <= y between terms, as whole numbers of any size and not
   modulo 2^64. A chain of them is an order again, and the question is always
   for the best chain between two terms. */
#include "backend/check/witness.h"
/* Constants and distances up to this size take part. Sums of two of them fit in
   64 bits with a sign. */
#define FAR (INT64_C(1) << 61)
#define UNREACHED INT64_MIN
/* A term as a node of the orders and a distance from it. Constants are at a
   distance from the number 0, but for those that are too large. */
typedef struct {
  Term node;
  int64_t past;
  bool known;
} Point;
static Point point(Witness *w, Term x) {
  if (!x || is_address(&w->terms, x))
    return (Point){0, 0, false};
  if (!is_constant(&w->terms, x))
    return (Point){x, 0, true};
  uint64_t v = w->terms.node[x].value;
  return v <= (uint64_t)FAR ? (Point){w->nodes[0], (int64_t)v, true}
                            : (Point){x, 0, true};
}
/* The number of a node, or ORDER_NODES if no order names it. */
static uint32_t numbered(const Witness *w, Term x) {
  uint32_t n = w->numbered[x];
  return n < w->nnodes && w->nodes[n] == x ? n : ORDER_NODES;
}
static uint32_t number(Witness *w, Term x) {
  uint32_t n = numbered(w, x);
  if (n == ORDER_NODES && w->nnodes < ORDER_NODES) {
    n = w->nnodes++;
    w->nodes[n] = x;
    w->numbered[x] = n;
    w->far_from = 0;
    /* A constant with a node of its own is more than FAR. */
    if (is_constant(&w->terms, x) && n && w->norders < ORDERS)
      w->order[w->norders++] = (Order){FAR, 0, n};
  }
  return n;
}
/* Whether x + k <= y, for two constants of any size. */
static bool constants(const Witness *w, Term x, int64_t k, Term y) {
  uint64_t low = w->terms.node[x].value, high = w->terms.node[y].value;
  return k < 0 ? low <= high || low - high <= (uint64_t)-k
               : low <= high && high - low >= (uint64_t)k;
}
/* Takes x + k <= y as shown. What there is no room for is not known later. If
   it cannot be, a check before this point always traps, and nothing after it in
   the block is ever reached. */
static void order(Witness *w, Term x, int64_t k, Term y) {
  Point a = point(w, x), b = point(w, y);
  if (!a.known || !b.known)
    return;
  int64_t by = a.past - b.past + k;
  if (is_constant(&w->terms, x) && is_constant(&w->terms, y)) {
    w->dead |= !constants(w, x, k, y);
    return;
  }
  if (a.node == b.node) {
    w->dead |= by > 0;
    return;
  }
  if (by > FAR || by < -FAR || (a.node == w->nodes[0] && by <= 0) ||
      w->norders == ORDERS)
    return;
  uint32_t from = number(w, a.node), to = number(w, b.node);
  w->far_from = 0;
  /* A constant among them may have taken the last place. */
  if (from < ORDER_NODES && to < ORDER_NODES && w->norders < ORDERS)
    w->order[w->norders++] = (Order){by, from, to};
}
/* The best distance from a node to every other. Nothing is below 0, so a node
   is at least as far as the number 0 is. A distance that still grows after as
   many rounds as there are nodes grows round a circle, which says that some
   value is less than itself. Then no run of the program gets here, whatever is
   asked holds, and the answer is false. */
static bool distances(Witness *w, Term from) {
  int64_t *far = w->far;
  if (w->far_from == from) /* and no order came or went */
    return w->far_sound;
  w->far_from = from;
  w->far_sound = true;
  for (uint32_t n = 0; n < w->nnodes; n++)
    far[n] = UNREACHED;
  uint32_t start = numbered(w, from);
  if (start == ORDER_NODES)
    return true;
  far[start] = 0;
  bool again = true;
  for (uint32_t round = 0; again && round <= w->nnodes; round++) {
    again = false;
    for (uint32_t k = 0; k < w->norders; k++) {
      const Order *o = &w->order[k];
      int64_t at = far[o->from] > far[0] ? far[o->from] : far[0];
      if (at == UNREACHED)
        continue;
      at += o->by;
      at = at > FAR ? FAR : at;
      if (at >= -FAR && at > far[o->to]) {
        far[o->to] = at;
        again = true;
      }
    }
  }
  /* One that grew as far as it can has stopped, but then 0 is too far as well:
     the value would be less than 0. */
  return w->far_sound = !again && far[0] <= 0;
}
/* Whether x + k <= y. */
static bool ordered(Witness *w, Term x, int64_t k, Term y) {
  Point a = point(w, x), b = point(w, y);
  if (w->dead)
    return true;
  if (!a.known || !b.known)
    return false;
  int64_t by = k;
  k += a.past - b.past;
  if (is_constant(&w->terms, b.node))
    number(w, b.node);
  if ((a.node == b.node && k <= 0) ||
      (is_constant(&w->terms, x) && is_constant(&w->terms, y) &&
       constants(w, x, by, y)))
    return true;
  if (!distances(w, a.node))
    return true;
  if (a.node == b.node)
    return false;
  uint32_t n = numbered(w, b.node);
  int64_t zero = a.node == w->nodes[0] ? 0 : w->far[0],
          at = n < ORDER_NODES ? w->far[n] : UNREACHED;
  at = at > zero ? at : zero;
  return at != UNREACHED && at >= k;
}
/* The least number that x is shown not to exceed. */
static bool bounded(Witness *w, Term x, uint64_t *most) {
  if (is_constant(&w->terms, x)) {
    *most = w->terms.node[x].value;
    return true;
  }
  Point a = point(w, x);
  if (!a.known)
    return false;
  if (!distances(w, a.node)) {
    *most = 0;
    return true;
  }
  if (w->far[0] == UNREACHED)
    return false;
  *most = (uint64_t)-w->far[0];
  return true;
}
/* How much more than a node still is a number below 2^64, up to FAR. */
static int64_t room(const Witness *w, uint32_t n) {
  Term x = w->nodes[n];
  uint64_t left =
      is_constant(&w->terms, x) ? UINT64_MAX - w->terms.node[x].value : 0;
  return left < (uint64_t)FAR ? (int64_t)left : FAR;
}
/* Whether a + b stays below 2^64: both have bounds, or a known part more than
   one of them is no more than some value. */
static bool no_carry(Witness *w, Term a, Term b) {
  uint64_t x, y;
  if (bounded(w, a, &x) && bounded(w, b, &y))
    return x <= UINT64_MAX - y;
  for (unsigned k = 0; k < 2; k++) {
    Point c = point(w, k ? a : b);
    if (!c.known || c.node != w->nodes[0])
      continue;
    if (!c.past)
      return true;
    if (!distances(w, k ? b : a))
      return true;
    for (uint32_t n = 0; n < w->nnodes; n++)
      if (w->far[n] != UNREACHED && w->far[n] + room(w, n) >= c.past)
        return true;
  }
  return false;
}
static bool no_excess(Witness *w, Term a, Term b) {
  uint64_t x, y;
  return bounded(w, a, &x) && bounded(w, b, &y) && !upper_product(x, y);
}
bool narrow_fits(Witness *w, unsigned op, unsigned type, Term a, Term b) {
  if (w->dead)
    return true;
  if (is_signed(type) || !is_integer(type) || type_bytes(type) >= 8)
    return false;
  uint64_t x, y, limit = type_mask(type);
  if (op == ADD)
    return bounded(w, a, &x) && bounded(w, b, &y) && x <= limit - y;
  if (op == SUB)
    return ordered(w, b, 0, a) && bounded(w, a, &x) && x <= limit;
  return false;
}
void assume(Witness *w, Term c) {
  if (!w->learns || !is_condition(&w->terms, c))
    return;
  const Node *n = &w->terms.node[c];
  Term a = n->a, b = n->b;
  switch (n->kind - T_IS) {
  case IS_BELOW:
    order(w, a, 1, b);
    break;
  case IS_BELOW + 1:
    order(w, b, 0, a);
    break;
  case IS_EQUAL:
    order(w, a, 0, b);
    order(w, b, 0, a);
    break;
  case IS_EQUAL + 1: {
    Point x = point(w, a), y = point(w, b);
    if (y.node == w->nodes[0] && !y.past)
      order(w, b, 1, a);
    else if (x.node == w->nodes[0] && !x.past)
      order(w, a, 1, b);
    break;
  }
  default:
    break;
  }
}
/* Whether a condition is false whatever this block may be reached with. */
static bool refuted(Witness *w, Term c) {
  if (!is_condition(&w->terms, c))
    return false;
  if (w->dead || t_never(&w->terms, c))
    return true;
  const Node *n = &w->terms.node[c];
  Term a = n->a, b = n->b;
  switch (n->kind - T_IS) {
  case IS_BELOW:
    return ordered(w, b, 0, a);
  case IS_BELOW + 1:
    return ordered(w, a, 1, b);
  case IS_EQUAL:
    return ordered(w, a, 1, b) || ordered(w, b, 1, a);
  case IS_CARRY:
    return no_carry(w, a, b);
  case IS_HIGH:
    return no_excess(w, a, b);
  default:
    return false;
  }
}
bool omits(const Witness *w, const Inst *i, unsigned what) {
  return w->c->omit && w->c->omit[i - w->p->ins - w->f->first] & what;
}
bool passes(Witness *w, const Inst *i, unsigned which, Term bad,
            unsigned code) {
  if (omits(w, i, which)) {
    if (!refuted(w, bad))
      return refuse(w, "a check is left out that is not shown to pass");
  } else if (!guard(w, bad, code, i->at))
    return false;
  if (w->learns)
    assume(w, t_not(&w->terms, bad));
  return true;
}
/* What the result of an operation that did not trap says by itself. */
void learn(Witness *w, unsigned op, Term r, Term a, Term b) {
  if (!w->learns)
    return;
  Point x = point(w, a), y = point(w, b);
  bool left = x.node == w->nodes[0], right = y.node == w->nodes[0];
  switch (op) {
  case ADD:
    if (left || right) {
      Term other = left ? b : a;
      int64_t by = left ? x.past : y.past;
      order(w, other, by, r);
      order(w, r, -by, other);
    } else {
      order(w, a, 0, r);
      order(w, b, 0, r);
    }
    break;
  case SUB:
    order(w, r, right ? y.past : 0, a);
    if (right)
      order(w, a, -y.past, r);
    else
      order(w, b, 0, a);
    break;
  case REM:
    order(w, r, 1, b);
    order(w, r, 0, a);
    break;
  case BAND:
    order(w, r, 0, a);
    order(w, r, 0, b);
    break;
  case DIV:
  case SHR:
    order(w, r, 0, a);
    break;
  default:
    break;
  }
}
/* Elements whose value is known. A write may reach every one that is not shown
   to lie elsewhere. */
void forget_elements(Witness *w) { w->nelements = 0; }
static Term root_of(const Terms *t, Term x) {
  while (t->node[x].kind != T_NAME)
    x = t->node[x].a;
  return x;
}
/* Two elements that no write can both reach: they belong to different arrays of
   the frame, or lie at a fixed distance in the same storage. Both have passed
   their checks, so the distance is not that of a wrapped index. */
static bool disjoint(const Terms *t, Term p, Term q, unsigned bytes) {
  Term a = root_of(t, p), b = root_of(t, q);
  if (a != b)
    return t->node[a].value >> 32 == NAME_AREA &&
           t->node[b].value >> 32 == NAME_AREA;
  uint64_t distance[2] = {0, 0};
  Term base[2] = {p, q}, index[2] = {0, 0};
  uint32_t scale[2] = {0, 0};
  for (unsigned k = 0; k < 2; k++) {
    const Node *n = &t->node[base[k]];
    if (n->kind == T_NAME)
      continue;
    base[k] = n->a;
    index[k] = n->b;
    distance[k] = n->value;
    if (!index[k])
      continue;
    scale[k] = n->kind - T_AT;
    for (;;) {
      const Node *i = &t->node[index[k]];
      if (i->kind == T_SUB && is_constant(t, i->b)) {
        distance[k] -= t->node[i->b].value << scale[k];
        index[k] = i->a;
      } else if (i->kind == T_ADD && is_constant(t, i->a)) {
        distance[k] += t->node[i->a].value << scale[k];
        index[k] = i->b;
      } else if (i->kind == T_ADD && is_constant(t, i->b)) {
        distance[k] += t->node[i->b].value << scale[k];
        index[k] = i->a;
      } else
        break;
    }
  }
  uint64_t apart = distance[0] - distance[1];
  return base[0] == base[1] && index[0] == index[1] && scale[0] == scale[1] &&
         apart >= bytes && apart <= 0 - (uint64_t)bytes;
}
void remember_element(Witness *w, Term where, unsigned type, Term value,
                      bool wrote) {
  if (!w->learns)
    return;
  uint32_t kept = 0;
  for (uint32_t k = 0; k < w->nelements; k++) {
    const Element *e = &w->element[k];
    unsigned bytes = type_bytes(e->type) > type_bytes(type)
                         ? type_bytes(e->type)
                         : type_bytes(type);
    if (e->where != where &&
        (!wrote || disjoint(&w->terms, e->where, where, bytes)))
      w->element[kept++] = *e;
  }
  /* The oldest goes when there is no room. */
  if (kept == ELEMENTS) {
    for (uint32_t k = 1; k < kept; k++)
      w->element[k - 1] = w->element[k];
    kept--;
  }
  w->element[kept++] = (Element){where, value, type};
  w->nelements = kept;
}
Term known_element(const Witness *w, Term where, unsigned type) {
  for (uint32_t k = 0; k < w->nelements; k++)
    if (w->element[k].where == where && w->element[k].type == type)
      return w->element[k].value;
  return 0;
}

/* What a claim says of the start of a block. */
static Term current(Witness *w, uint32_t v) {
  if (v == NO_VALUE)
    return t_constant(&w->terms, 0);
  if (w->value[v].stamp == w->stamp && w->value[v].term)
    return w->value[v].term;
  /* A constant and an array of the frame are known without a cell. The register
     is the last that starts at this value or before it. */
  uint32_t low = 0, high = w->f->end - w->f->first;
  while (high - low > 1) {
    uint32_t middle = low + (high - low) / 2;
    if (w->base[middle] <= v)
      low = middle;
    else
      high = middle;
  }
  unsigned reg = w->f->first + low;
  uint32_t k = v - w->base[low];
  return high && k < count_of(w, w->p->ins[reg].type) ? part_of(w, reg, k) : 0;
}
static Term element_of(Witness *w, const Fact *f) {
  Term index = f->c == NO_VALUE ? t_constant(&w->terms, (uint64_t)f->k)
                                : current(w, f->c);
  Term base = f->b == NO_VALUE ? 0 : current(w, f->b);
  return base && index ? t_at(&w->terms, base, index, type_bytes(f->type), 0)
                       : 0;
}
/* The division that a register is, for the operands a claim names: its quotient
   and the result itself. */
static Term divided_by(Witness *w, const Fact *f, Term *quotient) {
  const Inst *i = &w->p->ins[w->f->first + f->a];
  Terms *t = &w->terms;
  Term x = current(w, f->b), y = current(w, f->c);
  bool sign = is_signed(i->type);
  *quotient = x && y ? t_make(t, sign ? T_SDIV : T_UDIV, x, y) : 0;
  if (!*quotient || i->op == DIV)
    return *quotient;
  return t_make(t, sign ? T_SREM : T_UREM, x, y);
}
bool claimed_facts(Witness *w) {
  const Claim *c = w->c;
  uint32_t n = w->f->end - w->f->first;
  w->learned = c->nfacts != 0;
  /* A call that is left out needs no reason but its function. */
  for (uint32_t k = 0; c->omit && k < n && !w->learned; k++)
    w->learned = c->omit[k] & ~OMIT_CALL;
  for (uint32_t k = 0; k < c->nfacts; k++) {
    const Fact *f = &c->facts[k];
    bool values = (f->b < c->values || f->b == NO_VALUE) &&
                  (f->c < c->values || f->c == NO_VALUE);
    if (!f->block || f->block >= c->blocks ||
        (k && f->block < c->facts[k - 1].block) ||
        (k >= FACTS && f->block == c->facts[k - FACTS].block) || f->k > FAR ||
        f->k < -FAR)
      return refuse(w, "a fact belongs to no block");
    if (f->kind == FACT_ORDER)
      values &= f->a < c->values || f->a == NO_VALUE;
    else if (f->kind == FACT_ELEMENT)
      values &= f->a < c->values && is_primitive(f->type);
    else if (f->kind == FACT_DONE)
      values &= f->a < n && (w->p->ins[w->f->first + f->a].op == DIV ||
                             w->p->ins[w->f->first + f->a].op == REM);
    else
      return refuse(w, "a fact is of no known kind");
    if (!values)
      return refuse(w, "a fact names a value that does not exist");
  }
  return true;
}
static uint32_t facts_from(const Claim *c, uint32_t block) {
  uint32_t low = 0, high = c->nfacts;
  while (low < high) {
    uint32_t middle = low + (high - low) / 2;
    if (c->facts[middle].block < block)
      low = middle + 1;
    else
      high = middle;
  }
  return low;
}
static bool has_facts(const Claim *c, uint32_t block) {
  uint32_t k = facts_from(c, block);
  return k < c->nfacts && c->facts[k].block == block;
}
/* Whether anything in a block or on a way out of it has to be shown. What is
   claimed of the block is of no use otherwise. */
static bool must_learn(const Witness *w, uint32_t block) {
  const Claim *c = w->c;
  const Block *b = &w->p->blocks[w->f->block + block];
  if (!w->learned)
    return false;
  for (unsigned k = b->first; c->omit && k < b->end; k++)
    if (c->omit[k - w->f->first] & ~OMIT_CALL)
      return true;
  return (b->term != RETURN && has_facts(c, b->to - w->f->block)) ||
         (b->term == BRANCH && has_facts(c, b->other - w->f->block));
}
/* Starts a block with what is claimed of it. */
bool begin_facts(Witness *w, uint32_t block) {
  const Claim *c = w->c;
  Terms *t = &w->terms;
  w->norders = w->nelements = w->nnodes = 0;
  w->far_from = 0;
  w->learns = must_learn(w, block);
  w->dead = false;
  if (!w->learns)
    return true;
  number(w, t_constant(t, 0));
  for (uint32_t k = facts_from(c, block);
       k < c->nfacts && c->facts[k].block == block; k++) {
    const Fact *f = &c->facts[k];
    Term x, y;
    switch (f->kind) {
    case FACT_ORDER:
      x = current(w, f->a);
      y = current(w, f->b);
      if (!x || !y)
        return refuse(w, "a fact is claimed of a value that is not there");
      order(w, x, f->k, y);
      break;
    case FACT_ELEMENT:
      x = element_of(w, f);
      y = current(w, f->a);
      if (!x || !y)
        return refuse(w, "a fact is claimed of a value that is not there");
      remember_element(w, x, f->type, y, false);
      break;
    default: {
      Term *place = place_of(w, c->place[w->base[f->a]]);
      y = divided_by(w, f, &x);
      if (!y)
        return refuse(w, "a fact is claimed of a value that is not there");
      if (!place || *place)
        return refuse(w, "a claim puts two values in one place, or none");
      *place = y;
      /* Shown on every way in, as the result is. */
      t->node[x].divides = true;
    }
    }
  }
  return true;
}
bool facts_hold(Witness *w, uint32_t block, Term taken) {
  const Claim *c = w->c;
  uint32_t k = facts_from(c, block), orders = w->norders;
  bool dead = w->dead;
  if (k == c->nfacts || c->facts[k].block != block)
    return true;
  if (taken)
    assume(w, taken);
  bool ok = true;
  for (; ok && k < c->nfacts && c->facts[k].block == block; k++) {
    const Fact *f = &c->facts[k];
    if (f->kind == FACT_ORDER) {
      Term x = current(w, f->a), y = current(w, f->b);
      ok = x && y && ordered(w, x, f->k, y);
    } else if (f->kind == FACT_ELEMENT) {
      Term x = element_of(w, f), y = current(w, f->a);
      ok = x && y && known_element(w, x, f->type) == y;
    } else {
      const Term *place = place_of(w, c->place[w->base[f->a]]);
      Term q, y = divided_by(w, f, &q);
      ok = y && place && *place == y && w->terms.node[q].divides;
    }
  }
  w->norders = orders;
  w->far_from = 0;
  w->dead = dead;
  return ok || refuse(w, "a fact does not hold on a way into its block");
}
