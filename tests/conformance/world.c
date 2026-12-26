/* The memory, the system and the model that a runtime is held to, and the steps
   of a program with it. */
#include "granted.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const unsigned failure[WRITES - FAILING] = {5, 1, 200, 256, 4095};
static void bad(World *w, const char *why) {
  w->bad = why;
  longjmp(w->out, 1);
}
void demand(World *w, bool holds, const char *why) {
  if (!holds)
    bad(w, why);
}
uint64_t any(World *w) {
  uint64_t x = w->random += UINT64_C(0x9e3779b97f4a7c15);
  x = (x ^ x >> 30) * UINT64_C(0xbf58476d1ce4e5b9);
  x = (x ^ x >> 27) * UINT64_C(0x94d049bb133111eb);
  return x ^ x >> 31;
}
unsigned pick(World *w, unsigned n) { return (unsigned)(any(w) % n); }

/* Memory. */
unsigned char *reach(void *context, uint64_t at, bool write) {
  World *w = context;
  if (at >= TOP - STACK_BYTES && at < TOP) {
    size_t k = (size_t)(at - (TOP - STACK_BYTES));
    unsigned char *word = w->given ? granted(w, at, write) : NULL;
    if (word)
      return word;
    const unsigned used = w->access ? USED_FOR_FILES : USED;
    bool own = at >= w->m.reg[SP] && at < w->limit && at >= w->limit - used,
         state = w->state && at >= w->state && at < w->state + STATE,
         back = !write && at >= w->limit && at < w->limit + 8;
    if (!w->state) /* the entry makes it */
      own = at >= w->m.reg[SP] && at < w->limit;
    if (!(own || state || back) || !(write || w->defined[k]))
      return NULL;
    w->defined[k] = true;
    return &w->stack[k];
  }
  if (w->arena && at >= w->arena_at && at < w->arena_at + ARENA) {
    uint64_t k = at - w->arena_at;
    if (k >= TABLE && (!write || w->taken[(k - TABLE) / BLOCK]))
      return NULL;
    if (write)
      w->touched[k / PAGE] = true;
    return w->arena + k;
  }
  for (unsigned k = 0; k < w->maps; k++)
    if (at >= w->map[k].at && at < w->map[k].at + HEADER)
      return &w->map[k].head[at - w->map[k].at];
  if (w->foreign && !write && at >= w->foreign &&
      at < w->foreign + sizeof w->words)
    return &w->words[at - w->foreign];
  return w->given ? granted(w, at, write) : NULL;
}
static uint64_t word(World *w, uint64_t at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++)
    v |= (uint64_t)w->stack[at + k - (TOP - STACK_BYTES)] << 8 * k;
  return v;
}
void set_word(World *w, uint64_t at, unsigned bytes, uint64_t v) {
  for (unsigned k = 0; k < bytes; k++) {
    w->stack[at + k - (TOP - STACK_BYTES)] = (unsigned char)(v >> 8 * k);
    w->defined[at + k - (TOP - STACK_BYTES)] = true;
  }
}

/* The contents of an arena, all 0. A process rarely touches more than a few pages
   of the four megabytes, so only those are cleared for the next one. */
static void give_arena(World *w) {
  if (!w->room && !(w->room = calloc(1, ARENA)))
    abort();
  w->arena = w->room;
}
static void take_arena(World *w) {
  if (!w->arena)
    return;
  for (unsigned k = 0; k < ROOM_PAGES; k++)
    if (w->touched[k]) {
      memset(w->room + (size_t)k * PAGE, 0, PAGE);
      w->touched[k] = false;
    }
  w->arena = NULL;
}

/* The system. */
static uint64_t place(World *w, uint64_t bytes) {
  uint64_t at;
  switch (w->layout) {
  case 0: /* downwards, each next to the last */
    return w->next -= bytes;
  case 1: /* upwards, over the end of 32 bits */
    at = w->next;
    w->next += bytes;
    return at;
  case 3: { /* where half of an address is 0, or like one in the arena */
    static const uint64_t odd[] = {UINT64_C(0x300000000), UINT64_C(0x200000000),
                                   UINT64_C(0x400020000), UINT64_C(0x60040f000),
                                   UINT64_C(0x800000000)};
    unsigned k = w->asked - 1;
    if (k < sizeof odd / sizeof *odd)
      return odd[k];
  }
  /* fallthrough */
  default: /* with room between them */
    at = w->next;
    w->next += bytes + (uint64_t)(1 + pick(w, 5000)) * PAGE;
    return at;
  }
}
static uint64_t map(World *w) {
  uint64_t *r = w->m.reg, bytes = (r[SI] + PAGE - 1) / PAGE * PAGE;
  demand(w,
         w->stateful && !r[DI] && r[DX] == 3 && r[10] == 0x22 && !r[9] &&
             (uint32_t)r[8] == UINT32_MAX,
         "a mapping of another kind");
  demand(w, r[SI] && r[SI] <= 8 * LIVE + HEADER, "a mapping of another size");
  if (++w->asked == w->refuse)
    return w->error;
  demand(w, w->maps < MAPS, "too many mappings");
  Map *m = &w->map[w->maps++];
  *m = (Map){.at = place(w, bytes), .bytes = bytes};
  if (!w->arena) {
    demand(w, bytes == ARENA, "an arena of another size");
    give_arena(w);
    w->arena_at = m->at;
  }
  return m->at;
}
static uint64_t unmap(World *w) {
  uint64_t at = w->m.reg[DI], bytes = (w->m.reg[SI] + PAGE - 1) / PAGE * PAGE;
  for (unsigned k = 0; k < w->maps; k++)
    if (w->map[k].at == at && w->map[k].bytes == bytes) {
      if (w->keeps)
        return (uint64_t)-22;
      if (w->arena && at == w->arena_at)
        take_arena(w);
      w->map[k] = w->map[--w->maps];
      return 0;
    }
  bad(w, "a release of what is not a mapping");
  return 0;
}
static uint64_t take_text(World *w) {
  uint64_t at = w->m.reg[SI], n = w->m.reg[DX], most = n;
  demand(w, (uint32_t)w->m.reg[DI] == (w->application ? 2 : 1) && n && n < TEXT,
         "another write");
  demand(w, !w->maps, "text before memory is released");
  unsigned turn = w->answers++;
  switch ((unsigned)w->writes) {
  case SINGLE:
    most = 1;
    break;
  case INTERRUPTED:
    if (turn % 2 == 0)
      return (uint64_t)-4;
    most = n < 3 ? n : 3;
    break;
  default:
    demand(w, !turn, "another write after one that failed");
    return (uint64_t) - (int64_t)failure[w->writes - FAILING];
  case LATER:
    if (turn)
      return (uint64_t)-32;
    most = 2;
    break;
  case NONE_TAKEN:
    return 0;
  case WHOLE:
    break;
  }
  for (uint64_t k = 0; k < n; k++) {
    const unsigned char *p = reach(w, at + k, false);
    demand(w, p, "a write of what is not text");
    if (k < most) {
      demand(w, w->written < TEXT - 1, "too much text");
      w->text[w->written++] = (char)*p;
    }
  }
  return most;
}
/* The signals that are ignored, each once, and nothing else of the action set.
 */
static uint64_t ignore(World *w) {
  uint64_t *r = w->m.reg, action[4] = {0};
  const unsigned signal = (uint32_t)r[DI] == 13               ? 1
                          : w->given && (uint32_t)r[DI] == 25 ? 2
                                                              : 0;
  demand(w,
         w->host && signal && !(w->ignores & signal) && !r[DX] && r[10] == 8,
         "another signal");
  for (unsigned k = 0; k < sizeof action; k++) {
    const unsigned char *p = reach(w, r[SI] + k, false);
    demand(w, p, "an action that is not there");
    action[k / 8] |= (uint64_t)*p << k % 8 * 8;
  }
  demand(w, action[0] == 1 && !action[1] && !action[2] && !action[3],
         "another action");
  w->ignores |= signal;
  return 0;
}
static uint64_t transfer(World *w) {
  Transfer *t = w->transfer;
  const uint64_t *r = w->m.reg;
  demand(w,
         r[AX] == t->call && (uint32_t)r[DI] == t->stream && r[SI] == t->at &&
             r[DX] == t->n,
         "another transfer");
  demand(w, t->asked < t->answers, "a transfer after the last");
  return t->answer[t->asked++];
}
typedef enum { RETURNED, IN_MAIN, ENDED, BROKEN } End;
/* False once the process has ended. */
static bool answer(World *w) {
  uint64_t *r = w->m.reg, value;
  if (w->access) {
    r[AX] = grant(w);
    r[CX] = any(w);
    r[11] = any(w);
    return true;
  }
  switch (r[AX]) {
  case 0:
    demand(w, w->transfer, "a read that nothing asks for");
    value = transfer(w);
    break;
  case 1:
    value = w->transfer ? transfer(w) : take_text(w);
    break;
  case 9:
    value = map(w);
    break;
  case 11:
    value = unmap(w);
    break;
  case 13:
    value = ignore(w);
    break;
  case 231:
    demand(w, !w->maps, "an end before memory is released");
    w->status = (unsigned)(r[DI] & 0xff);
    return false;
  default:
    bad(w, "another system call");
    return false;
  }
  r[AX] = value;
  r[CX] = any(w);
  r[11] = any(w);
  return true;
}
static uint64_t main_at(const World *w) { return w->m.size + 64; }
static End run(World *w) {
  Emulated *m = &w->m;
  for (unsigned long left = 3000 + 80ul * w->records + w->patience; left;
       left--) {
    uint64_t before = m->reg[SP];
    if (m->rip < sizeof w->seen)
      w->seen[m->rip] = true;
    w->steps++;
    switch (emulate(m)) {
    case RAN:
      break;
    case STOP_SYSTEM:
      if (!answer(w))
        return ENDED;
      break;
    case STOP_TRAP:
      return BROKEN;
    case STOP_CODE:
      if (m->rip == BACK)
        return RETURNED;
      demand(w, m->rip == main_at(w), "a jump out of the runtime");
      return IN_MAIN;
    case BAD_MEMORY:
      bad(w, "memory that is not its own");
      break;
    case BAD_FLAGS:
      bad(w, "a condition that nothing set");
      break;
    case BAD_DIVIDE:
      bad(w, "a division that faults");
      break;
    default:
      bad(w, "an instruction of another kind");
    }
    /* What is given up has no value any more. */
    if (before < TOP - STACK_BYTES)
      before = TOP - STACK_BYTES;
    for (uint64_t at = before; at < m->reg[SP] && at < TOP; at++)
      w->defined[at - (TOP - STACK_BYTES)] = false;
  }
  bad(w, "no end");
  return BROKEN;
}

/* A process. */
static void scramble(World *w) {
  static const unsigned char free_to_change[] = {AX, CX, DX, SI, DI,
                                                 8,  9,  10, 11};
  for (unsigned k = 0; k < sizeof free_to_change; k++)
    w->m.reg[free_to_change[k]] = any(w);
  w->m.flags = pick(w, FLAG_ALL + 1);
  w->m.valid = 0;
  if (w->empty == 2 ? pick(w, 2) : w->empty)
    w->m.reg[AX] = 0;
}
/* From the start of the process to `main`. */
void start(World *w, unsigned layout) {
  for (unsigned k = 0; k < GENERAL_REGISTERS; k++)
    w->m.reg[k] = any(w);
  w->m.flags = w->m.valid = 0;
  w->m.rip = 0;
  w->m.reg[SP] = TOP - 64 - 8 * pick(w, 40);
  w->limit = w->first = w->m.reg[SP];
  w->state = w->foreign = 0;
  w->ignores = 0;
  w->transfer = NULL;
  w->access = NULL;
  w->patience = 0;
  memset(w->defined, 0, sizeof w->defined);
  memset(w->stack, 0xaa, sizeof w->stack);
  take_arena(w);
  memset(w->taken, 0, sizeof w->taken);
  w->maps = w->asked = w->refuse = w->written = w->answers = 0;
  w->buffers = w->large = w->regions = w->records = 0;
  w->live = 0;
  w->peak = 0;
  w->error = (uint64_t)-12;
  w->keeps = false;
  w->writes = WHOLE;
  memset(w->text, 0, sizeof w->text);
  w->layout = layout;
  w->next = layout == 0 ? UINT64_C(0x7fffffff5000)
            : layout == 1
                ? UINT64_C(0xffe00000)
                : UINT64_C(0x13000) + (layout == 3 ? UINT64_C(1) << 40 : 0);
  if (w->given)
    give(w, w->first);
  demand(w, run(w) == IN_MAIN, "main is not called");
  demand(w, w->ignores == (w->given ? 3u : w->host ? 1u : 0u),
         "a signal would end the process");
  uint64_t sp = w->m.reg[SP];
  demand(w, sp % 16 == 8 && !w->m.reg[BP], "main is called in another state");
  if (w->stateful) {
    w->state = w->m.reg[15];
    demand(w,
           w->state % 16 == 0 && w->state >= sp + 8 &&
               w->state + STATE <= w->limit,
           "the state is not in the frame of the entry");
    w->limit = w->state; /* all else is below it */
    const unsigned zero = w->given ? STATE - 8 : STATE;
    for (unsigned k = 0; k < zero; k++)
      demand(w, reach(w, w->state + k, false) && !word(w, w->state + k, 1),
             "the state does not start as 0");
    demand(w, !w->given || word(w, w->state + zero, 8) == w->first,
           "the state does not know the arguments");
  }
}
/* A call out of the frame of a function that main has called. */
typedef struct {
  uint64_t di, si, dx, cx;
} Arguments;
static End call(World *w, uint32_t to, Arguments a) {
  uint64_t kept[GENERAL_REGISTERS], main_sp = w->m.reg[SP], limit = w->limit;
  scramble(w);
  for (unsigned k = BX; k < 15; k++)
    if (k == BX || k == BP || k >= 12)
      w->m.reg[k] = any(w);
  memcpy(kept, w->m.reg, sizeof kept);
  w->m.reg[DI] = a.di;
  w->m.reg[SI] = a.si;
  w->m.reg[DX] = a.dx;
  w->m.reg[CX] = a.cx;
  uint64_t sp = main_sp - 8 - 16 * pick(w, 20);
  while (w->edge && (sp - 8) % 256 != 8)
    sp -= 16;
  w->m.reg[SP] = sp - 8;
  set_word(w, sp - 8, 8, BACK);
  w->limit = sp - 8;
  w->m.rip = to;
  End end = run(w);
  if (end != RETURNED)
    return end;
  demand(w, w->m.reg[SP] == sp, "the stack comes back at another place");
  for (unsigned k = 0; k < GENERAL_REGISTERS; k++)
    if (k == BX || k == BP || k >= 12)
      demand(w, w->m.reg[k] == kept[k], "a register of the caller is changed");
  w->m.reg[SP] = main_sp;
  w->limit = limit;
  return end;
}
/* What the state and the system hold is what the model does. */
static void agree(World *w) {
  uint64_t at = w->state;
  demand(w,
         word(w, at + 8, 8) == w->live && word(w, at + 16, 4) == w->buffers &&
             word(w, at + 32, 4) == w->regions &&
             word(w, at + 20, 4) == w->peak &&
             word(w, at, 8) == (w->arena ? w->arena_at : 0),
         "the counts are others");
  demand(w, w->maps == w->large + (w->arena ? 1u : 0u), "a mapping is left");
  /* With many buffers not each of them after every step. */
  for (unsigned k = 0; k < w->buffers && w->large; k++) {
    const Buffer *b = &w->buffer[k];
    if (b->n << b->width <= BLOCK)
      continue;
    if (w->buffers > 100 && w->buffers % 64)
      break;
    unsigned j = 0;
    while (j < w->maps && w->map[j].at + HEADER != b->at)
      j++;
    demand(w, j < w->maps, "a live buffer has lost its mapping");
  }
}
uint32_t routine[ROUTINES];
/* A text and a status end the process, or it stops. */
static void ends(World *w, End end, const char *text, unsigned status) {
  demand(w, end == ENDED, "the process does not end");
  bool failing = *text && (w->writes >= FAILING ||
                           (w->writes == LATER && strlen(text) > 2) ||
                           w->writes == NONE_TAKEN);
  size_t n = !failing ? strlen(text) : w->writes == LATER ? 2u : 0u;
  demand(w, w->written == n && !memcmp(w->text, text, n), "another text");
  demand(w, w->status == (failing && !status ? 2 : status), "another status");
  demand(w, !w->maps, "a mapping is left at the end");
}
void traps(World *w, uint32_t at, unsigned code, uint32_t first,
           uint32_t last) {
  char text[TEXT];
  if (last >> 20)
    snprintf(text, sizeof text, "E%u %u %u m%u\n", code, first, last & 0xfffff,
             (last >> 20) - 1);
  else
    snprintf(text, sizeof text, "E%u %u %u\n", code, first, last);
  End end =
      call(w, routine[at],
           (Arguments){first | (uint64_t)code << 20, last, any(w), any(w)});
  ends(w, end, text, w->application ? 121 : 1);
}
void returns(World *w, uint64_t value) {
  char text[TEXT];
  snprintf(text, sizeof text, "%" PRIu64 "\n", value);
  uint64_t back = word(w, w->m.reg[SP], 8);
  scramble(w);
  w->m.reg[AX] = value;
  w->m.reg[SP] += 8;
  w->m.rip = back;
  End end = run(w);
  if (w->buffers || w->regions)
    demand(w, end == BROKEN, "a buffer is left and nothing stops");
  else if (w->application)
    ends(w, end, "", value < 120 ? (unsigned)value : 120);
  else
    ends(w, end, text, 0);
}
/* The steps of a program. */
void opens(World *w) {
  demand(w,
         call(w, routine[ROUTINE_ENTER],
              (Arguments){any(w), any(w), any(w), any(w)}) == RETURNED,
         "a region does not open");
  w->regions++;
  agree(w);
}
static void forget(World *w, unsigned k) {
  Buffer *b = &w->buffer[k];
  if (b->n << b->width <= BLOCK)
    w->taken[(b->at - w->arena_at - TABLE) / BLOCK] = false;
  else
    w->large--;
  w->live -= b->n;
  memmove(b, b + 1, (--w->buffers - k) * sizeof *b);
}
void closes(World *w) {
  for (unsigned k = w->buffers; k-- > 0;)
    if (w->buffer[k].region == w->regions)
      forget(w, k);
  demand(w,
         call(w, routine[ROUTINE_LEAVE],
              (Arguments){any(w), any(w), any(w), any(w)}) == RETURNED,
         "a region does not close");
  w->regions--;
  agree(w);
}
void drops(World *w, unsigned k) {
  uint64_t at = w->buffer[k].at;
  forget(w, k);
  demand(w,
         call(w, routine[ROUTINE_DROP],
              (Arguments){at, any(w), any(w), any(w)}) == RETURNED,
         "a buffer is not released");
  agree(w);
}
/* False if the process ended in the trap that it should. `refuse`: which of the
   mappings that this asks for, from 1. */
bool makes(World *w, bool owned, uint64_t n, unsigned width, unsigned refuse) {
  Buffer b = {.n = n, .width = width, .region = owned ? 0 : w->regions};
  uint32_t first = pick(w, 1u << 20), last = pick(w, 1u << 20);
  if (pick(w, 2))
    last |= (1 + pick(w, 4095)) << 20;
  bool over = n > LIVE - w->live || w->buffers == ALLOCS;
  bool large = !over && n << width > BLOCK;
  unsigned asks = over ? 0 : (w->arena ? 0u : 1u) + (large ? 1u : 0u),
           asked = w->asked;
  w->refuse = refuse ? asked + refuse : 0;
  w->records++;
  End end = call(w, routine[owned ? ROUTINE_NEW : ROUTINE_ALLOC],
                 (Arguments){n, (any(w) << 32) | width, (any(w) << 32) | first,
                             (any(w) << 32) | last});
  if (over || (refuse && refuse <= asks)) {
    char text[TEXT];
    unsigned code = over ? 405 : 406;
    if (last >> 20)
      snprintf(text, sizeof text, "E%u %u %u m%u\n", code, first,
               last & 0xfffff, (last >> 20) - 1);
    else
      snprintf(text, sizeof text, "E%u %u %u\n", code, first, last);
    ends(w, end, text, w->application ? 121 : 1);
    demand(w, w->asked == asked + (over ? 0 : refuse), "it asks for more");
    return false;
  }
  demand(w, end == RETURNED, "there is no buffer");
  demand(w, w->asked == asked + asks, "it asks for more or less");
  b.at = w->m.reg[AX];
  demand(w, w->arena != NULL, "there is no arena");
  if (large) {
    unsigned k = 0;
    while (k < w->maps && w->map[k].at + HEADER != b.at)
      k++;
    demand(w,
           k < w->maps && w->map[k].at != w->arena_at &&
               w->map[k].bytes >= (n << width) + HEADER,
           "a buffer lies outside of its mapping");
    for (unsigned j = 0; j < w->buffers; j++)
      demand(w, w->buffer[j].at != b.at, "a buffer is handed out twice");
  } else {
    uint64_t at = b.at - w->arena_at - TABLE;
    demand(w, at % BLOCK == 0 && at < ALLOCS * BLOCK && !w->taken[at / BLOCK],
           "a buffer is not a block of its own");
    unsigned char *p = w->arena + TABLE + at;
    for (uint64_t k = 0; k < n << width; k++)
      demand(w, !p[k], "a buffer is not empty");
    memset(p, 0xa5, (size_t)(n << width));
    w->touched[(TABLE + at) / PAGE] = true; /* a block is within one page */
    w->taken[at / BLOCK] = true;
  }
  w->live += n;
  w->large += large;
  w->buffer[w->buffers++] = b;
  w->peak = w->buffers > w->peak ? w->buffers : w->peak;
  agree(w);
  return true;
}
void moves(World *w, unsigned at, Transfer t, uint64_t expected) {
  w->transfer = &t;
  demand(w,
         call(w, routine[at], (Arguments){t.at, t.n, any(w), any(w)}) ==
             RETURNED,
         "a transfer does not come back");
  demand(w, t.asked == t.answers, "a transfer gives up too early");
  demand(w, w->m.reg[AX] == expected, "a transfer says something else");
  w->transfer = NULL;
  if (w->stateful)
    agree(w);
}
uint64_t asks(World *w, unsigned at, const uint64_t with[4]) {
  demand(w,
         call(w, routine[at],
              (Arguments){with[0], with[1], with[2], with[3]}) == RETURNED,
         "an access does not come back");
  agree(w);
  return w->m.reg[AX];
}
/* The number that the last buffer made has. */
uint32_t record_of(const World *w) {
  return (uint32_t)((w->buffer[w->buffers - 1].at - w->arena_at - TABLE) /
                    BLOCK);
}
void stops(World *w, uint32_t at, uint64_t di) {
  demand(w, call(w, routine[at], (Arguments){di, 0, any(w), any(w)}) == BROKEN,
         "misuse goes on");
  demand(w, !w->written, "misuse says something");
}
