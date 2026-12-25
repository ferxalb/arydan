/* The evaluator of compose.c. It shares no code with the compiler, and predicts
   values, traps, every allocation and the order of every release. */
#include "composed.h"
#include "ir/internal.h"
#include <string.h>
static uint64_t bit(unsigned x) { return UINT64_C(1) << x; }
static bool trap(State *s, unsigned code, unsigned at, unsigned end) {
  s->code = code;
  s->at = at;
  s->end = end;
  return false;
}
static bool allocate(State *s, uint64_t n, unsigned at, unsigned end) {
  if (s->live + n > HEAP_CELLS)
    return trap(s, 405, at, end);
  s->live += n;
  map_expected(&s->maps, n, at, end);
  if (n) {
    if (s->allocations == ALLOCATIONS)
      fatal("too many allocations");
    s->at_of[s->allocations] = at;
    s->end_of[s->allocations++] = end;
  }
  return true;
}
/* An empty buffer has no storage to release. */
static void free_(State *s, uint64_t n) {
  if (!n)
    return;
  s->live -= n;
  s->releases++;
  s->order = s->order * 31 + n;
}
/* The buffers of a value, last first. */
static void drop(State *s, unsigned type, const Value *v) {
  for (unsigned k = parts[type]; k > 0; k--)
    free_(s, v->part[k - 1].n);
}
static void discard(State *s, unsigned x) {
  if (s->held & bit(x))
    drop(s, s->type_of[x], &s->o[x]);
  s->held &= ~bit(x);
}
static Value give(State *s, unsigned x) {
  if (!(s->held & bit(x)))
    fatal("the generator lost count");
  s->held &= ~bit(x);
  return s->o[x];
}
static void hold(State *s, unsigned x, Value v) {
  discard(s, x);
  s->o[x] = v;
  s->held |= bit(x);
}
/* Ends a scope or a path: only these are still owned. Last declared, first
   released. */
void only(State *s, uint64_t keep) {
  for (unsigned x = OWNERS; x > 0; x--)
    if (!(keep & bit(x - 1)))
      discard(s, x - 1);
}
static uint64_t total(const Buffer *b) {
  uint64_t t = 0;
  for (uint64_t i = 0; i < b->n; i++)
    t += b->cell[i];
  return t;
}
static bool make(State *s, const Node *n, Value *v) {
  memset(v, 0, sizeof *v);
  for (unsigned k = 0; k < parts[n->type]; k++) {
    if (!allocate(s, n->size[k], n->at[k], n->end[k]))
      return false;
    v->part[k].n = n->size[k];
  }
  if (n->type != BUFFER_)
    v->number[0] = n->k;
  v->number[1] = 5;
  return true;
}
static bool position(State *s, const Node *n, uint64_t *out) {
  uint64_t count = s->o[n->x].part[n->part].n;
  if (!n->literal && !count)
    return trap(s, 402, n->rem, n->rem_end);
  *out = n->literal ? n->k : (s->t + n->k) % count;
  return *out < count || trap(s, 403, n->at[0], n->end[0]);
}
/* mix adds the second to the first and copies the result back. */
static uint64_t mix(uint64_t *a, uint64_t n, uint64_t *b, uint64_t m) {
  uint64_t i = 0;
  for (; i < n && i < m; i++) {
    a[i] = (a[i] + b[i] + 1) % 100;
    b[i] = a[i];
  }
  return i;
}
bool run(State *s, const Node *n) {
  for (; n && !s->done; n = n->next) {
    Value *x = &s->o[n->x], v;
    Buffer *b = &x->part[n->part];
    uint64_t i = 0;
    switch (n->kind) {
    case MAKE_:
    case RENEW:
      if (!make(s, n, &v))
        return false;
      hold(s, n->x, v);
      break;
    case TAKE:
    case PUT:
      hold(s, n->x, give(s, n->y));
      break;
    case WRAP:
      v = give(s, n->y);
      v.number[0] = n->type == LEAF ? n->k : v.number[0];
      v.number[1] = 5;
      if (n->type == PAIR) {
        v.part[2] = give(s, n->z).part[0];
        if (!allocate(s, n->size[1], n->at[1], n->end[1]))
          return false;
        v.part[1] = (Buffer){.n = n->size[1]};
      }
      hold(s, n->x, v);
      break;
    case REPLACE_:
      if (!allocate(s, n->size[n->part], n->at[n->part], n->end[n->part]))
        return false;
      free_(s, b->n);
      *b = (Buffer){.n = n->size[n->part]};
      break;
    case GIVE:
      v = give(s, n->y);
      free_(s, b->n);
      *b = v.part[0];
      break;
    case RETAG:
      v = give(s, n->y);
      v.number[0] = (v.number[0] + n->k) % 100;
      hold(s, n->x, v);
      break;
    case REFIT: {
      v = give(s, n->y);
      Value l = give(s, n->z);
      free_(s, v.part[0].n);
      v.part[0] = l.part[0];
      v.number[0] = l.number[0];
      hold(s, n->x, v);
      break;
    }
    case END:
      discard(s, n->x);
      break;
    case MEASURE:
      s->t = (s->t + x->number[0] * 3 + x->number[1] + total(&x->part[2])) % M;
      discard(s, n->x);
      break;
    case NUMBER:
      x->number[0] = s->t % 100;
      break;
    case READ_NUMBER:
      s->t = (s->t * 5 + x->number[n->part]) % M;
      break;
    case STORE_:
      if (!position(s, n, &i))
        return false;
      b->cell[i] = (s->t + 1) % 100;
      break;
    case READ:
      if (!position(s, n, &i))
        return false;
      s->t = (s->t * 31 + b->cell[i]) % M;
      break;
    case LENGTH:
      s->t = (s->t * 7 + b->n) % M;
      break;
    case SUM:
      s->t = (s->t + total(b)) % M;
      break;
    case MIX: {
      uint64_t cut = n->k + (n->literal ? 0 : s->t % 3), rest = cut + n->z;
      /* The first range that does not fit, as they are written. */
      if (rest > b->n) {
        bool high = cut > b->n && !n->y;
        return trap(s, 404, n->at[!high], n->end[!high]);
      }
      uint64_t *low = b->cell, *high = b->cell + rest;
      s->t += n->y ? mix(high, b->n - rest, low, cut)
                   : mix(low, cut, high, b->n - rest);
      s->t %= M;
      break;
    }
    case JOIN:
      s->t = (s->t + mix(x->part[0].cell, x->part[0].n, x->part[2].cell,
                         x->part[2].n)) %
             M;
      break;
    case EITHER:
      if (!run(s, s->t % 3 == n->k ? n->body : n->other))
        return false;
      if (!s->done)
        only(s, n->held);
      break;
    case LEAVE:
      if (s->t % 3 != n->k)
        break;
      if (!run(s, n->body))
        return false;
      if (!s->done)
        only(s, 0);
      s->done = true;
      break;
    case LOOP:
      for (; i < n->k && !s->done; i++) {
        if (!run(s, n->body))
          return false;
        if (!s->done)
          only(s, n->held);
      }
      break;
    case REGION:
      if (!allocate(s, n->size[0], n->at[0], n->end[0]))
        return false;
      s->t += n->size[0];
      if (!run(s, n->body))
        return false;
      if (!s->done)
        only(s, n->held);
      free_(s, n->size[0]);
      break;
    case PROBE:
      if (!allocate(s, n->size[0], n->at[0], n->end[0]))
        return false;
      free_(s, n->size[0]);
      break;
    default:
      if (!(s->t % 3))
        return trap(s, 402, n->at[0], n->end[0]);
      s->t = (s->t + 1) / (s->t % 3) % M;
      break;
    }
  }
  return true;
}
