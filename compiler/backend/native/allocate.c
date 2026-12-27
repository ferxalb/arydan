/* A place for every value: linear scan over the intervals that live.c found.
   A value has one place for its whole life, so no code is ever needed to move
   it. When registers run out, the value that is touched least for the time it
   lives goes to the frame. The scan looks at most at every register for each
   value, and nothing depends on addresses or on the host. */
#include "backend/native/native.h"
#include <string.h>
enum { MACHINE = 27 }; /* the most registers of any target */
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
  return w->role[v] == ROLE_SHARED || w->role[v] == ROLE_ALIAS ? w->same[v] : v;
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
  /* The cheapest to keep in the frame, this one included: prefer keeping
     higher loop-weighted values in registers, breaking ties by longer span so
     short-lived temporaries do not evict active loop variables. */
  uint32_t least = v;
  unsigned from = MACHINE;
  for (unsigned reg = 0; reg < MACHINE; reg++) {
    uint32_t u = s->holds[reg];
    if (u == NOWHERE || (across && !listed(r->kept, r->nkept, reg)))
      continue;
    uint64_t a = w->to[u] - w->from[u] + UINT64_C(1),
             b = w->to[least] - w->from[least] + UINT64_C(1);
    if (w->weight[u] < w->weight[least] ||
        (w->weight[u] == w->weight[least] && a > b)) {
      least = u;
      from = reg;
    }
  }
  w->place[least] = PLACE_FRAME;
  if (least != v)
    take(s, v, from);
}
/* Registers that save a move: the one of the first operand, the one a value is
   copied from, and the one where a call wants its argument. */
static void prefer(Work *w, uint32_t to, uint32_t of) {
  if (to != of && (!w->near[to] || w->weight[of] > w->weight[w->near[to] - 1]))
    w->near[to] = of + 1;
}
static void wish(Work *w, const Registers *r, unsigned word, uint32_t v) {
  if (word < r->narguments && !w->hint[owner(w, v)])
    w->hint[owner(w, v)] = r->argument[word] + 1u;
}
static void wishes(Work *w, const Registers *r) {
  const Function *f = w->f;
  unsigned word = 0;
  Copy c[COPIES];
  for (unsigned k = f->first; k < f->end; k++) {
    const Inst *i = &w->p->ins[k];
    uint32_t v = value_of(w, k);
    switch (i->op) {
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
    case PUT_BYTES:
    case FIND_BYTE:
    case COUNT_BYTE:
    case EQUAL_BYTES:
    case PREFIX_BYTES:
    case CALL: {
      Range a[READS];
      unsigned n = reads_of(w, k, a), at = 0;
      for (unsigned j = 0; j < n; j++)
        for (uint32_t part = 0; part < a[j].n; part++)
          wish(w, r, at++, a[j].first + part);
      break;
    }
    case LOAD:
    case STORE: {
      bool load = i->op == LOAD;
      uint32_t slot = w->slot_base[i->target - f->slot],
               x = load ? v : value_of(w, i->arg[0]);
      for (unsigned n = parts_of(w, load ? i->type : i->elem); n-- > 0;
           slot++, x++)
        if (load)
          prefer(w, x, slot);
        else
          prefer(w, slot, owner(w, x));
      break;
    }
    case PARAM:
      for (uint32_t part = 0; part < parts_of(w, i->type); part++, word++)
        if (word < r->narguments && !w->hint[v + part])
          w->hint[v + part] = r->argument[word] + 1u;
      break;
    case ALLOC:
    case NEW:
      wish(w, r, 0, value_of(w, i->arg[0]));
      prefer(w, v + 1, owner(w, value_of(w, i->arg[0])));
      break;
    case READ_IN:
    case WRITE_OUT:
    case WRITE_ERR:
      wish(w, r, 0, value_of(w, i->arg[0]));
      wish(w, r, 1, value_of(w, i->arg[0]) + 1);
      break;
    case DROP:
      wish(w, r, 0, value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], 0));
      break;
    case SLICE:
    case BORROW:
      prefer(w, v,
             owner(w, value_of(w, i->arg[0]) +
                          buffer_part(w, i->arg[0], i->target)));
      break;
    default:
      if (plain(i->op)) {
        if (i->n)
          prefer(w, owner(w, v), owner(w, value_of(w, i->arg[0])));
        break;
      }
      for (unsigned n = copies(w, k, c), j = 0; j < n; j++)
        for (uint32_t part = 0; part < c[j].n; part++)
          prefer(w, owner(w, c[j].to + part), owner(w, c[j].from + part));
    }
  }
}
/* The arrays of the frame, each in words of its own and one more, so that the
   address past its last element is its own too, below the words that hold
   registers of the caller. The place of one is its last word, which has the
   lowest address. */
static void areas(Work *w) {
  w->areas = 0;
  for (unsigned k = w->f->first; k < w->f->end; k++)
    if (frame_array(&w->p->ins[k])) {
      unsigned words = array_words(w, k);
      w->areas += words + 1;
      w->place[value_of(w, k)] = PLACE_FRAME + w->saved + w->areas - 1;
    }
}
static unsigned above(unsigned words, unsigned most) {
  return words > most ? words - most : 0;
}
void lay_out(Work *w, const Registers *r) {
  bool changed[MACHINE] = {false};
  w->spills = w->saved = w->outgoing = 0;
  for (uint32_t v = 0; v < w->values; v++)
    if (w->place[v] >= PLACE_REG && w->place[v] < PLACE_FRAME)
      changed[w->place[v] - PLACE_REG] = true;
  for (uint32_t k = 0; k < w->nsteady; k++)
    changed[w->steady[k].reg] = true;
  for (unsigned k = 0; k < r->nkept; k++)
    if (changed[r->kept[k]])
      w->pushed[w->saved++] = r->kept[k];
  areas(w);
  for (uint32_t v = 0; v < w->values; v++)
    if (w->role[v] == ROLE_PLACE && w->place[v] == PLACE_FRAME)
      w->place[v] = PLACE_FRAME + w->saved + w->areas + w->spills++;
  for (unsigned k = w->f->first; k < w->f->end; k++) {
    const Inst *i = &w->p->ins[k];
    if (i->op != CALL)
      continue;
    Words n = words_of(w, &w->p->f[i->target]);
    unsigned in = above(n.arguments, r->narguments),
             out = above(n.results, r->nresults);
    in = in > out ? in : out;
    w->outgoing = in > w->outgoing ? in : w->outgoing;
  }
  w->frame = w->saved + w->areas + w->spills + w->outgoing;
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
  uint32_t last = 2 * w->instructions + 2;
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
}
