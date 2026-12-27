/* What is known of the order of values: edges between nodes, and the best path
   along them. The number 0 is node 0, and no value is below it. */
#include "backend/native/facts.h"
static uint32_t numbered(const Inference *s, uint32_t node) {
  if (node == ZERO)
    return 0;
  uint32_t n = s->number[node];
  return n < s->nnodes && s->node[n] == node ? n : NODES;
}
static uint32_t number(Inference *s, uint32_t node) {
  uint32_t n = numbered(s, node);
  if (n == NODES && s->nnodes < NODES) {
    n = s->nnodes++;
    s->node[n] = node;
    s->first[n] = NOWHERE;
    s->number[node] = n;
  }
  return n;
}
void order(Inference *s, Ref x, int64_t k, Ref y, uint32_t fact) {
  int64_t by = k + x.add - y.add;
  if (x.node == y.node || by > FAR || by < -FAR || s->nedges == EDGES ||
      (numeral(x) && by <= 0) || s->relevant > RELEVANT)
    return;
  uint32_t from = number(s, x.node), to = number(s, y.node);
  s->fresh = false;
  if (from < NODES && to < NODES) {
    if (s->nedges < s->first[from])
      s->first[from] = s->nedges;
    s->edge[s->nedges++] = (Edge){by, from, to, fact};
  }
}
/* False if some value would be less than itself. Then no run gets here, and
   nothing is concluded. */
bool distances(Inference *s, uint32_t from) {
  if (s->fresh && s->from == from)
    return s->sound;
  s->from = from;
  s->fresh = s->sound = true;
  uint32_t start = numbered(s, from);
  s->alone = start == NODES || s->first[start] == NOWHERE;
  if (s->alone)
    return true;
  for (uint32_t n = 0; n < s->nnodes; n++)
    s->far[n] = UNREACHED;
  s->far[start] = 0;
  s->by[start] = NOWHERE;
  bool again = true;
  /* No way leaves the start before the first edge from it. */
  for (uint32_t round = 0, from_edge = s->first[start];
       again && round <= s->nnodes; round++, from_edge = 0) {
    again = false;
    for (uint32_t k = from_edge; k < s->nedges; k++) {
      const Edge *e = &s->edge[k];
      int64_t at = s->far[e->from] > s->far[0] ? s->far[e->from] : s->far[0];
      if (at == UNREACHED)
        continue;
      at += e->by;
      if (e->to == start && at > 0)
        return s->sound = false;
      if (at > s->far[e->to] && at >= -FAR && at <= FAR) {
        s->far[e->to] = at;
        s->by[e->to] = k;
        /* Edges that come later see it in this round. */
        again |= !e->to || s->first[e->to] <= k;
      }
    }
  }
  return s->sound = !again;
}
void needs_fact(Inference *s, uint32_t fact) {
  if (fact != NOWHERE && s->needs)
    *s->needs |= UINT32_C(1) << fact;
}
/* Marks what the way to a node rests on. Ways are short, and one that runs in
   a circle belongs to code that nothing reaches. */
static void rests(Inference *s, uint32_t n) {
  for (unsigned step = 0; step < NODES && s->needs && !s->alone; step++) {
    if (n && (s->far[n] == UNREACHED || s->far[n] < s->far[0]))
      n = 0; /* every value is at least the number 0 */
    if (s->by[n] == NOWHERE)
      return;
    const Edge *e = &s->edge[s->by[n]];
    needs_fact(s, e->fact);
    n = e->from;
  }
}
/* The best that is known to be at most a node, from where `distances` began. */
int64_t best(const Inference *s, uint32_t node) {
  if (s->alone)
    return node == s->from || s->from == ZERO ? 0 : UNREACHED;
  uint32_t n = numbered(s, node);
  int64_t zero = s->nnodes ? s->far[0] : UNREACHED;
  return n < NODES && s->far[n] > zero ? s->far[n] : zero;
}
void rests_on(Inference *s, uint32_t node) {
  uint32_t n = numbered(s, node);
  rests(s, n < NODES ? n : 0);
}
bool ordered(Inference *s, Ref x, int64_t k, Ref y) {
  k += x.add - y.add;
  if (x.node == y.node)
    return k <= 0;
  if (s->relevant > RELEVANT)
    return false;
  if (!distances(s, x.node))
    return false;
  int64_t at = best(s, y.node);
  if (at == UNREACHED || at < k)
    return false;
  rests_on(s, y.node);
  return true;
}
/* The least number that x is known not to exceed. */
static bool bounded(Inference *s, Ref x, uint64_t *most) {
  *most = 0;
  if (numeral(x)) {
    *most = (uint64_t)x.add;
    return x.add >= 0;
  }
  if (s->relevant > RELEVANT)
    return false;
  if (!distances(s, x.node) || s->alone || s->far[0] == UNREACHED ||
      s->far[0] > 0 || x.add < s->far[0])
    return false;
  *most = (uint64_t)(x.add - s->far[0]);
  rests(s, 0);
  return true;
}
/* Whether both have bounds. Neither is needed if the other has none. */
static bool both_bounded(Inference *s, Ref a, Ref b, uint64_t *x, uint64_t *y) {
  uint32_t *needs = s->needs;
  s->needs = NULL;
  bool both = bounded(s, a, x) && bounded(s, b, y);
  s->needs = needs;
  /* b first: it is what was looked at last. */
  return both && bounded(s, b, y) && bounded(s, a, x);
}
bool sums(Inference *s, Ref a, Ref b) {
  uint64_t x, y;
  if (both_bounded(s, a, b, &x, &y))
    return true;
  Ref c = numeral(a) ? a : b, other = numeral(a) ? b : a;
  if (!numeral(c) || s->relevant > RELEVANT)
    return false;
  if (other.add + c.add <= 0)
    return true;
  if (!distances(s, other.node) || s->alone)
    return false;
  for (uint32_t n = 0; n < s->nnodes; n++)
    if (s->far[n] != UNREACHED && s->far[n] >= other.add + c.add) {
      rests(s, n);
      return true;
    }
  return false;
}
bool sums_within(Inference *s, Ref a, Ref b, uint64_t limit) {
  uint64_t x, y;
  return both_bounded(s, a, b, &x, &y) && x <= limit - y;
}
bool within(Inference *s, Ref a, uint64_t limit) {
  uint64_t x;
  return bounded(s, a, &x) && x <= limit;
}
bool multiplies(Inference *s, Ref a, Ref b) {
  uint64_t x, y;
  return both_bounded(s, a, b, &x, &y) && (!x || y <= UINT64_MAX / x);
}
