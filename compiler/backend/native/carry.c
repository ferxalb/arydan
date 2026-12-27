/* Which checks need no code, which loads and divisions repeat one whose result
   is at hand, and what has to be known where a block starts for that. The
   witness has to agree without being told more than the claim says, so whatever
   is concluded here has to be something that it can show as well. It keeps the
   same kinds of orders for every instruction that is `relevant`, and more room
   for them than is used here.

   A value is a node and a whole number more, or the number 0 and that number
   more. An edge says that one node and a distance are at most another. Blocks
   are walked in order. What holds at the end of the first way into a block is
   taken for its start, and every other way in strikes out what it cannot show,
   until nothing changes. A block with one way in takes what that shows now. So
   what is left holds on all of them. A walk decides as it goes, and what it
   decided is undone when a block is walked again because less holds at its
   start. Only what a decision rests on stays in the claim, and that is followed
   backwards through the blocks. */
#include "backend/native/facts.h"
#include <string.h>
size_t inference_size(size_t values, size_t blocks) {
  return sizeof(Inference) + blocks * sizeof(Entry) +
         values * (sizeof(Ref) + 3 * sizeof(uint32_t));
}
Inference *inference_at(void *at, size_t values, size_t blocks) {
  Inference *s = at;
  s->entry = (Entry *)(void *)(s + 1);
  s->ref = (Ref *)(void *)(s->entry + blocks);
  s->same = (uint32_t *)(void *)(s->ref + values);
  s->stamp = s->same + values;
  s->number = s->stamp + values;
  s->now = 0;
  memset(s->stamp, 0, 2 * values * sizeof *s->stamp);
  return s;
}
/* Between blocks. A name is a slot or a register, and there it is only that. */
static Ref named(const Inference *s, uint32_t v) {
  return v == NO_VALUE ? (Ref){ZERO, 0} : ref_of(s, v);
}
/* The name that a value has in the next block, or NOWHERE. */
static uint32_t carried_as(const Inference *s, uint32_t same) {
  const Work *w = s->w;
  if (same >= w->registers)
    return same_of(s, same) == same ? same : NOWHERE;
  if (w->home[same] != s->block)
    return same;
  const Block *b = &w->p->blocks[w->f->block + s->block];
  for (unsigned k = b->end; k-- > b->first;)
    if (w->p->ins[k].op == STORE && w->p->ins[k].elem < TYPE_FIRST) {
      uint32_t slot = slot_value(w, &w->p->ins[k]);
      if (same_of(s, slot) == same)
        return slot;
    }
  return same;
}
static void first_way(Inference *s, unsigned to, unsigned way) {
  Entry *e = &s->entry[to];
  uint32_t *rest = s->entry[s->block].rests[way];
  e->entered = e->dirty = true;
  e->gone = s->gone;
  for (uint32_t k = 0; k <= s->names; k++) {
    uint32_t a = k ? s->name[k - 1] : NO_VALUE;
    if (k && s->gone >> (k - 1) & 1)
      continue;
    Ref x = named(s, a);
    if (s->relevant > RELEVANT || !distances(s, x.node)) {
      e->alive = 0;
      break;
    }
    for (uint32_t n = 0; n <= s->names && e->orders < ORDERS; n++) {
      uint32_t b = n ? s->name[n - 1] : NO_VALUE;
      Ref y = named(s, b);
      if (a == b || (n && s->gone >> (n - 1) & 1))
        continue;
      int64_t by = x.node == y.node ? 0 : best(s, y.node);
      if (by == UNREACHED)
        continue;
      by += y.add - x.add;
      if (by > FAR || by < -FAR || (a == NO_VALUE && by <= 0))
        continue;
      s->needs = &rest[e->orders];
      *s->needs = 0;
      if (x.node != y.node)
        rests_on(s, y.node);
      e->alive |= UINT32_C(1) << e->orders;
      e->order[e->orders++] = (Fact){.block = to,
                                     .kind = FACT_ORDER,
                                     .a = a,
                                     .b = b,
                                     .c = NO_VALUE,
                                     .k = by};
    }
  }
  if (e->ways != 1)
    return;
  for (uint32_t k = s->helds; k-- > 0 && e->helds < CARRIED;) {
    Held h = s->held[k];
    if (h.index != NOWHERE && (h.index = carried_as(s, h.index)) == NOWHERE)
      continue;
    if (h.index == NOWHERE && h.constant > INT32_MAX)
      continue;
    h.fact = (uint32_t)ORDERS + e->helds;
    e->held[e->helds++] = h;
  }
  for (uint32_t k = s->divideds; k-- > 0 && e->divideds < CARRIED;) {
    Divided q = s->divided[k];
    if (q.other != NOWHERE || q.d == NOWHERE ||
        (q.x = carried_as(s, q.x)) == NOWHERE ||
        (q.d = carried_as(s, q.d)) == NOWHERE)
      continue;
    q.fact = (uint32_t)ORDERS + CARRIED + e->divideds;
    e->divided[e->divideds++] = q;
  }
}
/* Whether both names of an order still have a value. */
static bool lasts(const Inference *s, const Fact *f, uint32_t gone) {
  for (uint32_t k = 0; k < s->names; k++)
    if (gone >> k & 1 && (f->a == s->name[k] || f->b == s->name[k]))
      return false;
  return true;
}
/* The best that an order of a block says now, if its only way in no longer
   shows all that it said. The bound of a counter in the body of its loop is
   one: at first the counter has its first value there. */
static bool weaker(Inference *s, Fact *f) {
  Ref x = named(s, f->a), y = named(s, f->b);
  if (x.node == y.node || s->relevant > RELEVANT || !distances(s, x.node))
    return false;
  int64_t by = best(s, y.node);
  if (by == UNREACHED)
    return false;
  by += y.add - x.add;
  if (by > FAR || by < -FAR || (f->a == NO_VALUE && by <= 0))
    return false;
  rests_on(s, y.node);
  f->k = by;
  return true;
}
static void leads(Inference *s, unsigned to, unsigned way) {
  Entry *e = &s->entry[to];
  uint32_t *rest = s->entry[s->block].rests[way];
  if (!e->entered)
    first_way(s, to, way);
  else {
    uint32_t alive = 0;
    for (uint32_t k = 0; k < e->orders; k++) {
      Fact *f = &e->order[k];
      if (!(e->alive >> k & 1) || !lasts(s, f, s->gone))
        continue;
      s->needs = &rest[k];
      *s->needs = 0;
      if (ordered(s, named(s, f->a), f->k, named(s, f->b)))
        alive |= UINT32_C(1) << k;
      else if (e->ways == 1 && weaker(s, f)) {
        alive |= UINT32_C(1) << k;
        e->dirty = true;
      }
    }
    if (alive != e->alive || s->gone & ~e->gone) {
      e->gone |= s->gone;
      e->alive = alive;
      e->dirty = true;
    }
  }
  /* What the next block takes over from this one it may have taken itself. */
  for (uint32_t k = 0; k < e->helds; k++) {
    s->needs = &rest[ORDERS + k];
    *s->needs = 0;
    for (uint32_t n = 0; n < s->helds; n++)
      if (s->held[n].value == e->held[k].value &&
          s->held[n].base == e->held[k].base)
        needs_fact(s, s->held[n].fact);
  }
  for (uint32_t k = 0; k < e->divideds; k++) {
    s->needs = &rest[ORDERS + CARRIED + k];
    *s->needs = 0;
    for (uint32_t n = 0; n < s->divideds; n++)
      if (s->divided[n].at == e->divided[k].at)
        needs_fact(s, s->divided[n].fact);
  }
}
/* The names that an instruction gives a value. */
static void begins(Inference *s, unsigned at) {
  const Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  uint32_t v, n;
  if (i->op == STORE) {
    v = slot_value(w, i);
    n = 1; /* no name is a part of a struct in a slot */
  } else if (!i->type || i->type == UNIT)
    return;
  else {
    v = value_of(w, at);
    n = parts_of(w, i->type);
  }
  for (; n-- > 0; v++)
    if (w->spoken[v])
      s->gone &= ~(UINT32_C(1) << (w->spoken[v] - 1));
}
/* The names whose storage an instruction gives up, or whose window it makes
   stale. What the witness has forgotten no claim may speak of. */
static void ends(Inference *s, unsigned at) {
  const Work *w = s->w;
  const Inst *i = &w->p->ins[at];
  bool moves = i->op == CALL || i->op == DROP || i->op == MOVE ||
               i->op == REFILL || i->op == REPLACE || i->op == MAKE ||
               i->op == INSERT,
       closes = i->op == REGION_EXIT;
  if (constant_call(w, i))
    return;
  if (!moves && !closes && i->op != SET && i->op != ARRAY && i->op != COPY &&
      i->op != PUT_BYTES && i->op != ALLOC && i->op != NEW && i->op != SLICE &&
      i->op != READ_IN && i->op != ARG_GET && i->op != READ_FILE &&
      (!is_net(i->op) || i->op == CLOCK || i->op == NET_READABLE ||
       i->op == NET_WRITABLE || i->op == NET_SEND) &&
      (!is_netx(i->op) || i->op == NETX_BIND || i->op == NETX_CONNECT ||
       i->op == NETX_ACCEPT || i->op == NETX_SEND || i->op == NETX_CTL ||
       i->op == NETX_TLS_CONFIG))
    return;
  Range r[READS], to = writes_of(w, at);
  unsigned n = moves ? reads_of(w, at, r) : 0;
  for (uint32_t k = 0; k < s->names; k++) {
    if (s->owner[k] == NOWHERE)
      continue;
    const Inst *of = &w->p->ins[s->owner[k]];
    bool window = of->op == SLICE || of->op == BORROW, gone = false;
    uint32_t v = s->name[k];
    if (window)
      gone = i->op != SLICE;
    else if (of->type != VIEW && of->type != LOAN) {
      gone = closes && of->op == ALLOC;
      for (unsigned j = 0; j < n && of->op != ALLOC; j++)
        gone |= v - 1 >= r[j].first && v - 1 < r[j].first + r[j].n;
    }
    if (gone)
      s->gone |= UINT32_C(1) << k;
    if (v >= to.first && v < to.first + to.n)
      s->gone &= ~(UINT32_C(1) << k);
  }
}
/* Takes back what an earlier walk of a block decided. */
static void undo(Inference *s, unsigned block) {
  Work *w = s->w;
  const Function *f = w->f;
  const Block *b = &w->p->blocks[f->block + block];
  s->entry[block].needed = 0;
  memset(w->omit + (b->first - f->first), 0, b->end - b->first);
  for (unsigned at = b->first; at < b->end; at++) {
    w->alias[value_of(w, at)] = NOWHERE;
    if (w->partner[at - f->first] != at)
      continue;
    /* There is one other, and it comes before. */
    w->partner[at - f->first] = NOWHERE;
    for (unsigned k = at; k-- > f->first;)
      if (w->partner[k - f->first] == at) {
        w->partner[k - f->first] = NOWHERE;
        break;
      }
  }
}
static void walk(Inference *s, unsigned block) {
  const Work *w = s->w;
  const Block *b = &w->p->blocks[w->f->block + block];
  const Entry *e = &s->entry[block];
  s->now++;
  s->block = block;
  s->needs = &s->entry[block].needed;
  s->nedges = s->relevant = s->helds = s->divideds = 0;
  s->fresh = false;
  s->node[0] = ZERO;
  s->nnodes = 1;
  s->first[0] = NOWHERE;
  s->gone = block ? e->gone /* nothing has a value at first */
                  : (UINT32_C(1) << s->names) - 1;
  for (uint32_t k = 0; k < e->orders; k++)
    if (e->alive >> k & 1)
      order(s, named(s, e->order[k].a), e->order[k].k, named(s, e->order[k].b),
            k);
  for (uint32_t k = e->helds; k-- > 0;) {
    Held h = e->held[k];
    h.at = h.index == NOWHERE ? whole(h.constant, h.value) : (Ref){h.index, 0};
    s->held[s->helds++] = h;
  }
  for (uint32_t k = e->divideds; k-- > 0;)
    s->divided[s->divideds++] = e->divided[k];
  for (unsigned at = b->first; at < b->end; at++) {
    infer_instruction(s, at);
    if (s->owners)
      ends(s, at);
    if (s->gone)
      begins(s, at);
  }
  if (b->term == RETURN)
    return;
  uint32_t edges = s->nedges;
  if (b->term == BRANCH && b->to != b->other)
    infer_branch(s, b, true);
  leads(s, b->to - w->f->block, 0);
  s->nedges = edges;
  s->fresh = false;
  if (b->term == BRANCH && b->to != b->other) {
    infer_branch(s, b, false);
    leads(s, b->other - w->f->block, 1);
  }
}

/* The values that checks and branches are about, as names of slots and of
   registers that cross blocks. */
static void add_name(Inference *s, uint32_t v, uint32_t owner) {
  if (s->w->spoken[v] || s->names == NAMES)
    return;
  s->owners |= owner != NOWHERE;
  s->owner[s->names] = owner;
  s->name[s->names++] = v;
  s->w->spoken[v] = (unsigned char)s->names; /* until the claim is made */
}
static void length_name(Inference *s, const Inst *i) {
  const Work *w = s->w;
  if (!frame_array(&w->p->ins[i->arg[0]]))
    add_name(s,
             value_of(w, i->arg[0]) + buffer_part(w, i->arg[0], i->target) + 1,
             i->arg[0]);
}
static void name(Inference *s, unsigned reg, unsigned depth) {
  const Work *w = s->w;
  const Inst *i = &w->p->ins[reg];
  uint64_t constant;
  if (constant_value(w, reg, &constant) || is_signed(i->type))
    return;
  if (i->op == LOAD) {
    add_name(s, slot_value(w, i), NOWHERE);
    return;
  }
  if (i->op == LEN)
    length_name(s, i);
  if ((i->op == ADD || i->op == SUB) && depth) {
    name(s, i->arg[0], depth - 1);
    name(s, i->arg[1], depth - 1);
  }
  /* One that its own block alone uses needs no name between blocks. */
  if (w->crosses[value_of(w, reg)])
    add_name(s, value_of(w, reg), NOWHERE);
}
static bool names(Inference *s) {
  const Work *w = s->w;
  const Function *f = w->f;
  bool worth = false;
  s->names = 0;
  s->owners = false;
  for (unsigned at = f->first; at < f->end; at++) {
    const Inst *i = &w->p->ins[at];
    switch (i->op) {
    case INDEX:
    case SET:
      name(s, i->arg[1], 1);
      length_name(s, i);
      worth = true;
      break;
    case SLICE:
    case BORROW:
      name(s, i->arg[1], 1);
      name(s, i->arg[2], 1);
      length_name(s, i);
      worth = true;
      break;
    case DIV:
    case REM:
      name(s, i->arg[1], 1);
      worth = true;
      break;
    case ADD:
    case SUB:
    case MUL:
    case SHL:
    case SHR:
    case LEN:
      worth = true;
      break;
    default:
      if (i->op >= EQ && i->op <= GE && !is_signed(i->elem)) {
        name(s, i->arg[0], 1);
        name(s, i->arg[1], 1);
      }
      worth |= converts_all(w, i);
    }
  }
  return worth;
}
static void forget_names(Inference *s) {
  while (s->names)
    s->w->spoken[s->name[--s->names]] = 0;
}
static void claim(Inference *s) {
  Work *w = s->w;
  for (unsigned b = 0; b < w->blocks; b++) {
    const Entry *e = &s->entry[b];
    uint32_t bit = 0;
    if (!e->needed)
      continue;
    for (; bit < e->orders; bit++)
      if (e->needed >> bit & 1)
        w->fact[w->nfacts++] = e->order[bit];
    for (uint32_t k = 0; k < e->helds; k++)
      if (e->needed >> (ORDERS + k) & 1)
        w->fact[w->nfacts++] = (Fact){.block = b,
                                      .kind = FACT_ELEMENT,
                                      .type = (unsigned char)e->held[k].type,
                                      .a = e->held[k].value,
                                      .b = e->held[k].base,
                                      .c = e->held[k].index,
                                      .k = (int64_t)e->held[k].constant};
    for (uint32_t k = 0; k < e->divideds; k++)
      if (e->needed >> (ORDERS + CARRIED + k) & 1)
        w->fact[w->nfacts++] = (Fact){
            .block = b,
            .kind = FACT_DONE,
            .a = w->partner[e->divided[k].at - w->f->first] - w->f->first,
            .b = e->divided[k].x,
            .c = e->divided[k].d};
  }
}
/* What a block has to have at its start for all that the next one needs. */
static uint32_t asked(const uint32_t rests[FACTS], const Entry *next) {
  uint32_t all = 0;
  for (uint32_t k = 0, needed = next->needed; needed; k++, needed >>= 1)
    if (needed & 1)
      all |= rests[k];
  return all;
}
/* Walks what has to be, from a block on before which there is nothing. A block
   that a way back changes comes before all that follow, so a loop is settled
   before what comes after it is looked at. */
static void settle(Inference *s, unsigned from) {
  const Work *w = s->w;
  for (unsigned b = from; b < w->blocks;) {
    Entry *e = &s->entry[b];
    if (!e->dirty) {
      b++;
      continue;
    }
    if (e->walks)
      undo(s, b);
    if (e->walks == ROUNDS) /* what is left is not worth the time */
      e->alive = 0;
    else
      e->walks++;
    e->dirty = false;
    walk(s, b);
    const Block *block = &w->p->blocks[w->f->block + b];
    unsigned next = b + 1;
    for (unsigned way = 0; way < 2 && block->term != RETURN; way++) {
      unsigned to = (way ? block->other : block->to) - w->f->block;
      if ((!way || block->term == BRANCH) && to < next && s->entry[to].dirty)
        next = to;
    }
    b = next;
  }
}
/* Calls that need no code. Nothing has to be known for that, so it is said once
   the rest is decided, which takes back what it says of a block. */
static void spare_calls(Work *w) {
  for (unsigned at = w->f->first; at < w->f->end; at++)
    if (constant_call(w, &w->p->ins[at])) {
      w->omit[at - w->f->first] |= OMIT_CALL;
      w->leaves_out = true;
    }
}
static void find_facts(Work *w) {
  Inference *s = w->inference;
  if (!names(s)) {
    forget_names(s);
    return;
  }
  for (unsigned b = 0; b < w->blocks; b++) {
    Entry *e = &s->entry[b];
    e->entered = e->dirty = !b;
    e->walks = 0;
    e->ways = e->gone = e->needed = e->alive = 0;
    e->orders = e->helds = e->divideds = 0;
  }
  for (unsigned b = 0; b < w->blocks; b++) {
    const Block *block = &w->p->blocks[w->f->block + b];
    if (block->term != RETURN)
      s->entry[block->to - w->f->block].ways++;
    if (block->term == BRANCH && block->to != block->other)
      s->entry[block->other - w->f->block].ways++;
  }
  settle(s, 0);
  /* A block that nothing reaches still leads somewhere. */
  for (unsigned b = 1; b < w->blocks; b++)
    if (!s->entry[b].entered) {
      s->entry[b].entered = s->entry[b].dirty = true;
      settle(s, b);
    }
  bool again;
  /* A fact that something rests on rests on others in the blocks before. */
  for (again = true; again;) {
    again = false;
    for (unsigned b = w->blocks; b-- > 0;) {
      const Block *block = &w->p->blocks[w->f->block + b];
      Entry *e = &s->entry[b];
      uint32_t was = e->needed;
      if (block->term != RETURN)
        e->needed |= asked(e->rests[0], &s->entry[block->to - w->f->block]);
      if (block->term == BRANCH && block->to != block->other)
        e->needed |= asked(e->rests[1], &s->entry[block->other - w->f->block]);
      again |= e->needed != was;
    }
  }
  claim(s);

  forget_names(s);
}
void infer_facts(Work *w) {
  w->inference->w = w;
  w->nfacts = 0;
  w->leaves_out = false;
  if (w->every_check)
    return;
  find_facts(w);
  spare_calls(w);
}
