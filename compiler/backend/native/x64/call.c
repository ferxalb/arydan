/* How functions begin, end and call one another. The values of the arguments,
   as parts.c counts them, go to rdi, rsi, rdx, rcx, r8 and r9 and then to words
   that the caller owns, the first at rsp when it calls. The values of the
   result come back in rax, rdx and rcx and then in the same words. So each
   struct is copied, no address of one exists, and an owner is handed over as
   its address and length with nothing left to do.

   For at most six scalars and a result of one this is the System V convention.
   For anything else it is private to these functions. */
#include "backend/native/x64/build.h"
static const unsigned char argument[] = {RDI, RSI, RDX, RCX, R8, R9},
                           given[] = {RAX, RDX, RCX};
enum { TAKEN = sizeof argument, GIVEN = sizeof given };
void x64_together(Moves *m, Operand to, Operand from) {
  if (to.kind != REGISTER) {
    move(m->s, to, from);
    return;
  }
  if (same_operand(to, from))
    return;
  m->to[m->n] = to;
  m->from[m->n++] = from;
}
/* Those whose target nobody waits for come first. What is left is a ring, which
   rax opens. */
void x64_finish(Moves *m) {
  unsigned waiting = (1u << m->n) - 1;
  while (waiting) {
    bool moved = false;
    for (unsigned k = 0; k < m->n; k++) {
      if (!(waiting >> k & 1))
        continue;
      bool blocked = false;
      for (unsigned j = 0; j < m->n; j++)
        blocked |=
            j != k && waiting >> j & 1 && same_operand(m->from[j], m->to[k]);
      if (blocked)
        continue;
      move(m->s, m->to[k], m->from[k]);
      waiting &= ~(1u << k);
      moved = true;
    }
    if (moved || !waiting)
      continue;
    unsigned k = 0;
    while (!(waiting >> k & 1))
      k++;
    two(m->s, M_MOV, reg(RAX), m->to[k]);
    for (unsigned j = 0; j < m->n; j++)
      if (waiting >> j & 1 && same_operand(m->from[j], m->to[k]))
        m->from[j] = reg(RAX);
  }
  m->n = 0;
}
/* The registers of the caller, then room for the frame, a page at a time with
   a write to each, then the arguments into their places. What is left without a
   write is less than a page by the word that a call puts below it, so that word
   is at most a page below the last one written. */
void x64_start(Selection *s) {
  enum { PAGE = 4096, REST = PAGE - 8 };
  const Work *w = s->w;
  if (s->framed)
    one(s, M_ENTER, reg(RSP));
  for (unsigned k = 0; k < w->saved && !s->framed; k++)
    one(s, M_PUSH, reg(w->pushed[k]));
  uint32_t bytes = s->framed ? 0 : 8 * (w->frame - w->saved);
  while (bytes > REST) {
    two(s, M_SUB, reg(RSP), number(PAGE));
    two(s, M_MOV, stack(0), reg(RAX));
    bytes -= PAGE;
  }
  if (bytes)
    two(s, M_SUB, reg(RSP), number(bytes));
  put(s, (Machine){.op = M_LABEL, .label = 0});
  Moves m = {.s = s};
  /* PARAMs come first, so their values are the first of the function. */
  unsigned words = words_of(w, w->f).arguments;
  for (unsigned k = 0; k < words; k++) {
    uint32_t place = located(w, k);
    if (place)
      x64_together(&m, at_place(s, place),
                   k < TAKEN ? reg(argument[k])
                             : stack(8 * (w->frame + 1 + k - TAKEN)));
  }
  x64_finish(&m);
}
void x64_return(Selection *s, const Block *b) {
  const Work *w = s->w;
  unsigned words = words_of(w, w->f).results;
  /* No value lives in rax, rdx or rcx, so these come last and in any order. */
  for (unsigned k = GIVEN; k < words; k++)
    move(s, stack(8 * (w->frame + 1 + k - GIVEN)), part(s, b->value, k));
  for (unsigned k = 0; k < GIVEN && k < words; k++)
    move(s, reg(given[k]), part(s, b->value, k));
  if (s->framed) {
    one(s, M_LEAVE, reg(RAX));
    return;
  }
  uint32_t bytes = 8 * (w->frame - w->saved);
  if (bytes)
    two(s, M_ADD, reg(RSP), number(bytes));
  for (unsigned k = w->saved; k-- > 0;)
    one(s, M_POP, reg(w->pushed[k]));
  one(s, M_RET, reg(RAX));
}
void x64_routine(Selection *s, unsigned routine) {
  put(s, (Machine){.op = M_CALL, .label = LINK_ROUTINE(routine)});
}
void x64_call(Selection *s, const Inst *i, unsigned at) {
  const Work *w = s->w;
  Moves m = {.s = s};
  unsigned word = 0;
  for (unsigned n = 0; n < i->n; n++) {
    unsigned parts = parts_of(w, s->p->ins[i->arg[n]].type);
    for (unsigned k = 0; k < parts; k++, word++)
      x64_together(
          &m, word < TAKEN ? reg(argument[word]) : stack(8 * (word - TAKEN)),
          part(s, i->arg[n], k));
  }
  x64_finish(&m);
  put(s, (Machine){.op = M_CALL, .label = i->target});
  unsigned words = words_of(w, &s->p->f[i->target]).results;
  for (unsigned k = 0; k < words; k++) {
    uint32_t place = located(w, value_of(w, at) + k);
    if (place)
      move(s, at_place(s, place),
           k < GIVEN ? reg(given[k]) : stack(8 * (k - GIVEN)));
  }
}
