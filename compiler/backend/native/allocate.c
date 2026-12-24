/* A place for every value: linear scan over the intervals that live.c found.
   A value has one place for its whole life, so no code is ever needed to move
   it. When registers run out, the value that is touched least for the time it
   lives goes to the frame. The scan looks at most at every register for each
   value, and nothing depends on addresses or on the host. */
#include "backend/native/native.h"
#include <string.h>
enum { MACHINE = 16 };
typedef struct {
  Work *w;
  const Registers *r;
  uint32_t holds[MACHINE]; /* the value in each register, or NOWHERE */
} Scan;
static bool across_call(const Work *w, uint32_t v) {
  /* A call between the two positions, neither read by it last nor written by
     it first. */
  uint32_t low = w->from[v] / 2 - (w->from[v] % 2 == 0),
           high = (w->to[v] - 1) / 2;
  return high > low && w->calls[high] != w->calls[low];
}
static bool listed(const unsigned char *list, unsigned n, unsigned reg) {
  for (unsigned k = 0; k < n; k++)
    if (list[k] == reg)
      return true;
  return false;
}
static bool vacant(const Scan *s, unsigned reg, bool across) {
  return s->holds[reg] == NOWHERE &&
         (listed(s->r->kept, s->r->nkept, reg) ||
          (!across && listed(s->r->scratch, s->r->nscratch, reg)));
}
static void take(Scan *s, uint32_t v, unsigned reg) {
  s->holds[reg] = v;
  s->w->place[v] = PLACE_REG + reg;
}
static uint32_t owner(const Work *w, uint32_t v) {
  return w->role[v] == ROLE_SHARED ? w->same[v] : v;
}
static void place(Scan *s, uint32_t v) {
  Work *w = s->w;
  const Registers *r = s->r;
  bool across = across_call(w, v);
  if (w->near[v]) {
    uint32_t p = located(w, w->near[v] - 1);
    if (p >= PLACE_REG && p < PLACE_FRAME && vacant(s, p - PLACE_REG, across)) {
      take(s, v, p - PLACE_REG);
      return;
    }
  }
  if (w->hint[v] && vacant(s, w->hint[v] - 1, across)) {
    take(s, v, w->hint[v] - 1);
    return;
  }
  for (unsigned k = 0; !across && k < r->nscratch; k++)
    if (s->holds[r->scratch[k]] == NOWHERE) {
      take(s, v, r->scratch[k]);
      return;
    }
  for (unsigned k = 0; k < r->nkept; k++)
    if (s->holds[r->kept[k]] == NOWHERE) {
      take(s, v, r->kept[k]);
      return;
    }
  /* The cheapest to keep in the frame, this one included. */
  uint32_t least = v;
  unsigned from = MACHINE;
  for (unsigned reg = 0; reg < MACHINE; reg++) {
    uint32_t u = s->holds[reg];
    if (u == NOWHERE || (across && !listed(r->kept, r->nkept, reg)))
      continue;
    uint64_t a = w->to[u] - w->from[u] + UINT64_C(1),
             b = w->to[least] - w->from[least] + UINT64_C(1);
    if (w->weight[u] * b < w->weight[least] * a) {
      least = u;
      from = reg;
    }
  }
  w->place[least] = PLACE_FRAME;
  if (least != v)
    take(s, v, from);
}
/* Registers that save a move: the one of the first operand, and the one where
   a call wants its argument. */
static void wishes(Work *w, const Registers *r) {
  const Function *f = w->f;
  for (unsigned k = f->first; k < f->end; k++) {
    const Inst *i = &w->p->ins[k];
    uint32_t v = k - f->first;
    if (i->op == CALL) {
      for (unsigned n = 0; n < i->n && n < r->narguments; n++)
        w->hint[owner(w, i->arg[n] - f->first)] = r->argument[n] + 1u;
      continue;
    }
    if (i->op == PARAM && v < r->narguments && !w->hint[v])
      w->hint[v] = r->argument[v] + 1u;
    uint32_t to = owner(w, v), of;
    if (i->op == LOAD)
      of = w->registers + i->target - f->slot;
    else if (i->n)
      of = owner(w, i->arg[0] - f->first);
    else
      continue;
    if (i->op == STORE)
      to = w->registers + i->target - f->slot;
    if (to != of && !w->near[to])
      w->near[to] = of + 1;
  }
}
static void frame(Work *w, const Registers *r) {
  bool changed[MACHINE] = {false};
  w->spills = w->saved = w->outgoing = 0;
  for (uint32_t v = 0; v < w->values; v++)
    if (w->place[v] >= PLACE_REG && w->place[v] < PLACE_FRAME)
      changed[w->place[v] - PLACE_REG] = true;
  for (unsigned k = 0; k < r->nkept; k++)
    if (changed[r->kept[k]])
      w->pushed[w->saved++] = r->kept[k];
  for (uint32_t v = 0; v < w->values; v++)
    if (w->place[v] == PLACE_FRAME)
      w->place[v] = PLACE_FRAME + w->saved + w->spills++;
  for (unsigned k = w->f->first; k < w->f->end; k++) {
    const Inst *i = &w->p->ins[k];
    if (i->op == CALL && i->n > r->narguments &&
        i->n - r->narguments > w->outgoing)
      w->outgoing = i->n - r->narguments;
  }
  w->frame = w->saved + w->spills + w->outgoing;
  /* With the return address the stack stays aligned to two words. */
  w->frame += w->frame % 2 == 0;
}
void allocate(Work *w, const Registers *r) {
  Scan s = {.w = w, .r = r};
  for (unsigned reg = 0; reg < MACHINE; reg++)
    s.holds[reg] = NOWHERE;
  memset(w->hint, 0, w->values * sizeof *w->hint);
  memset(w->near, 0, w->values * sizeof *w->near);
  wishes(w, r);
  /* Values by where they start, the lower numbers first. */
  uint32_t last = 2 * w->registers + 2;
  memset(w->head, 0xff, (last + 1) * sizeof *w->head);
  for (uint32_t v = w->values; v-- > 0;)
    if (w->role[v] == ROLE_PLACE && w->from[v] <= last) {
      w->next[v] = w->head[w->from[v]];
      w->head[w->from[v]] = v;
    }
  for (uint32_t at = 0; at <= last; at++) {
    if (w->head[at] == NOWHERE)
      continue;
    for (unsigned reg = 0; reg < MACHINE; reg++)
      if (s.holds[reg] != NOWHERE && w->to[s.holds[reg]] < at)
        s.holds[reg] = NOWHERE;
    for (uint32_t v = w->head[at]; v != NOWHERE; v = w->next[v])
      place(&s, v);
  }
  frame(w, r);
}
