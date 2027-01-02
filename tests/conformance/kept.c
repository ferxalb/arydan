/* The two routines that keep mappings on Linux, followed one instruction at a
   time in the processor of emulate.c against lists of its own: what the system
   is asked for, in which order and size, which registers and bytes a routine
   touches and what a buffer holds when it is handed out. The system refuses a
   mapping and the return of one. Then each instruction is changed, one bit,
   constant or condition at a time, and that has to be noticed, but for the
   changes listed below with the reason why they make no difference. */
#include "backend/native/x64/x64.h"
#include "emulate.h"
#include "unkept.h"
#include <inttypes.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TOP UINT64_C(0x7ffd12340000)
/* No bit of the state is one of a mapping, and mappings lie on both sides of
   the arena, which like the first of them has nothing in its lower half. */
#define STATE_AT UINT64_C(0x500000010000)
#define ARENA_AT UINT64_C(0x2b0000000000)
#define ROOM_AT UINT64_C(0x2a0000000000)
#define ROOM_TOO UINT64_C(0x2c0000000000)
/* Which call the system refuses: none, or each. */
#define NONE UINT32_MAX
#define EACH (UINT32_MAX - 1)
#define BACK (UINT64_C(1) << 40)
enum {
  CODE = 4096,
  DEEP = 40, /* what a routine may use, with the address that it returns to */
  CLASSES = 7,
  KEPT = 256 << 10,
  ARENA = 0x410000,
  BEHIND = 4096,
  LISTS = CLASSES * 12 + 8, /* 7 addresses, 8 bytes of nothing, 7 counts */
  PLACE = 1 << 20,          /* from one buffer to the next */
  PLACES = 72,
  GIVEN = 320 << 10, /* the longest buffer that is written here */
  REQUEST = 9,
  RELEASE = 11
};
static struct {
  Emulated m;
  jmp_buf out;
  const char *bad;
  unsigned char code[CODE], stack[DEEP], state[8], lists[LISTS];
  unsigned char *room; /* PLACES times GIVEN bytes */
  bool arena, used[PLACES];
  /* The bytes of buffers that the routine may touch now, by place. */
  uint64_t may[PLACES];
  /* The lists, by place, and what the system says. */
  unsigned kept[CLASSES][64], held[CLASSES], calls, fails;
  struct {
    uint64_t number, at, n;
  } expected[8 * 64];
  unsigned nexpected;
  int64_t answer;
  uint64_t random;
} w;
static unsigned long steps, reused;
static bool seen[CODE];
static void demand(bool holds, const char *why) {
  if (!holds) {
    w.bad = why;
    longjmp(w.out, 1);
  }
}
static uint64_t any(void) {
  uint64_t x = w.random += UINT64_C(0x9e3779b97f4a7c15);
  x = (x ^ x >> 30) * UINT64_C(0xbf58476d1ce4e5b9);
  x = (x ^ x >> 27) * UINT64_C(0x94d049bb133111eb);
  return x ^ x >> 31;
}
static uint64_t get(const unsigned char *at) {
  uint64_t v = 0;
  for (unsigned k = 0; k < 8; k++)
    v |= (uint64_t)at[k] << 8 * k;
  return v;
}
static void set(unsigned char *at, uint64_t v) {
  for (unsigned k = 0; k < 8; k++)
    at[k] = (unsigned char)(v >> 8 * k);
}
static uint64_t place_at(unsigned place) {
  return (place % 2 ? ROOM_TOO : ROOM_AT) + (uint64_t)place * PLACE;
}
static unsigned char *reach(void *context, uint64_t at, bool write) {
  (void)context;
  if (at - (TOP + 8 - DEEP) < DEEP)
    return at >= w.m.reg[SP] ? &w.stack[at - (TOP + 8 - DEEP)] : NULL;
  if (at - STATE_AT < sizeof w.state)
    return write ? NULL : &w.state[at - STATE_AT];
  if (w.arena && at - (ARENA_AT + ARENA) < LISTS)
    return &w.lists[at - (ARENA_AT + ARENA)];
  const uint64_t from = at - (at >= ROOM_TOO ? ROOM_TOO : ROOM_AT),
                 place = from / PLACE, in = from % PLACE;
  if (at >= ROOM_AT && place < PLACES && in < w.may[place])
    return &w.room[place * GIVEN + in];
  return NULL;
}
/* One call. The first word of the stack is where it returns to. */
static int64_t enter(size_t routine, uint64_t a, uint64_t b) {
  uint64_t before[GENERAL_REGISTERS];
  const uint64_t back = BACK + any() % 4096;
  for (unsigned k = 0; k < GENERAL_REGISTERS; k++)
    w.m.reg[k] = before[k] = any() % 4 ? any() : 0;
  w.m.reg[DI] = a, w.m.reg[SI] = b, w.m.reg[15] = STATE_AT, w.m.reg[SP] = TOP;
  if (!a) /* the rest of a request */
    w.m.reg[DX] = 3, w.m.reg[10] = 0x22, w.m.reg[8] = UINT64_MAX,
    w.m.reg[9] = 0;
  memcpy(before, w.m.reg, sizeof before);
  for (unsigned k = 0; k < DEEP; k++)
    w.stack[k] = (unsigned char)any();
  set(w.stack + DEEP - 8, back);
  w.m.rip = routine;
  w.m.valid = 0;
  w.calls = 0;
  for (unsigned budget = 4000;; budget--) {
    demand(budget, "it does not end");
    if (w.m.rip < CODE)
      seen[w.m.rip] = true;
    steps++;
    const Ran ran = emulate(&w.m);
    if (ran == STOP_CODE)
      break;
    if (ran == RAN)
      continue;
    demand(ran == STOP_SYSTEM, "an instruction that is not allowed");
    demand(w.calls < w.nexpected, "a call of the system too many");
    demand(w.m.reg[AX] == w.expected[w.calls].number &&
               w.m.reg[DI] == w.expected[w.calls].at &&
               w.m.reg[SI] == w.expected[w.calls].n,
           "the system is asked for something else");
    demand(w.m.reg[AX] != REQUEST || (w.m.reg[DX] == 3 && w.m.reg[10] == 0x22 &&
                                      w.m.reg[8] == UINT64_MAX && !w.m.reg[9]),
           "another kind of mapping");
    w.m.reg[AX] = w.expected[w.calls].number == REQUEST   ? (uint64_t)w.answer
                  : w.calls == w.fails || w.fails == EACH ? (uint64_t)-256
                                                          : 0;
    w.m.reg[CX] = any(), w.m.reg[11] = any();
    w.calls++;
  }
  demand(w.m.rip == back && w.m.reg[SP] == TOP + 8, "it returns elsewhere");
  demand(w.calls == w.nexpected, "a call of the system is missing");
  for (unsigned k = 0; k < GENERAL_REGISTERS; k++)
    demand(k == AX || k == CX || k == 11 || k == SP || w.m.reg[k] == before[k],
           "a register is changed");
  memset(w.may, 0, sizeof w.may);
  w.nexpected = 0;
  w.fails = NONE;
  return (int64_t)w.m.reg[AX];
}
static Kept at;
static void expect(uint64_t number, uint64_t address, uint64_t n) {
  w.expected[w.nexpected].number = number;
  w.expected[w.nexpected].at = address;
  w.expected[w.nexpected++].n = n;
}
static unsigned class_of(uint64_t n) {
  unsigned c = 0;
  while (c < CLASSES && n > UINT64_C(4096) << c)
    c++;
  return c;
}
static uint64_t room_of(uint64_t n) {
  const unsigned c = class_of(n);
  return c < CLASSES ? UINT64_C(4096) << c : n;
}
/* The lists that the routines have are those of the model. */
static void agree(void) {
  for (unsigned c = 0; c < CLASSES; c++) {
    demand(get(w.lists + 8 * c) ==
               (w.held[c] ? place_at(w.kept[c][w.held[c] - 1]) : 0),
           "a list begins elsewhere");
    uint32_t count = 0;
    for (unsigned k = 0; k < 4; k++)
      count |= (uint32_t)w.lists[64 + 4 * c + k] << 8 * k;
    demand(count == w.held[c], "a list has another length");
  }
}
/* The place of a buffer of `n` bytes, or PLACES if the system refuses. */
static unsigned ask(uint64_t n, bool refused) {
  const unsigned c = class_of(n);
  if (c < CLASSES && w.held[c]) {
    const unsigned place = w.kept[c][--w.held[c]];
    w.may[place] = (n + 7) / 8 * 8;
    demand(enter(at.map, 0, n) == (int64_t)place_at(place), "another buffer");
    const unsigned char *b = w.room + (size_t)place * GIVEN;
    for (uint64_t k = 0; k < n; k++)
      demand(!b[k], "a buffer is not clear");
    agree();
    reused++;
    return place;
  }
  unsigned place = 0;
  while (place < PLACES && w.used[place])
    place++;
  demand(place < PLACES, "the test has no room");
  w.answer = refused ? -12 : (int64_t)place_at(place);
  expect(REQUEST, 0, room_of(n));
  demand(enter(at.map, 0, n) == w.answer, "another answer for a mapping");
  agree();
  if (refused)
    return PLACES;
  w.used[place] = true;
  return place;
}
static void give(unsigned place, uint64_t n, bool refused) {
  const unsigned c = class_of(n);
  unsigned char *b = w.room + (size_t)place * GIVEN;
  for (uint64_t k = 0; k < n && k < GIVEN; k += k < 64 ? 1 : 61)
    b[k] = 0xa5;
  if (n <= GIVEN)
    b[n - 1] = 0xa5;
  if (c < CLASSES && (uint64_t)w.held[c] * room_of(n) < KEPT) {
    w.may[place] = 8;
    demand(!enter(at.unmap, place_at(place), n), "a release that fails");
    w.kept[c][w.held[c]++] = place;
  } else {
    w.fails = refused ? 0 : NONE;
    expect(RELEASE, place_at(place), room_of(n));
    demand(!enter(at.unmap, place_at(place), n) == !refused,
           "another answer for a release");
    w.used[place] = false;
  }
  agree();
}
static void begin(void) {
  expect(REQUEST, 0, ARENA + BEHIND);
  w.answer = -12;
  demand(enter(at.map, 0, ARENA) == -12, "an arena that is refused");
  expect(REQUEST, 0, ARENA + BEHIND);
  w.answer = (int64_t)ARENA_AT;
  demand(enter(at.map, 0, ARENA) == (int64_t)ARENA_AT, "another arena");
  set(w.state, ARENA_AT);
  memset(w.lists, 0, sizeof w.lists);
  w.arena = true;
}
/* The arena goes last, and says whether any of the calls failed. */
static void end(unsigned fails) {
  for (unsigned c = 0; c < CLASSES; c++)
    while (w.held[c]) {
      const unsigned place = w.kept[c][--w.held[c]];
      w.may[place] = 8;
      w.used[place] = false;
      expect(RELEASE, place_at(place), UINT64_C(4096) << c);
    }
  expect(RELEASE, ARENA_AT, ARENA + BEHIND);
  w.fails = fails;
  const bool failed = fails < w.nexpected || fails == EACH;
  demand((enter(at.unmap, ARENA_AT, ARENA) != 0) == failed,
         "another answer at the end");
  set(w.state, 0);
  w.arena = false;
}
/* Both sides of each class, one more than it keeps, and all of them back. */
static void classes(void) {
  for (unsigned c = 0; c <= CLASSES; c++) {
    const uint64_t most = UINT64_C(4096) << (c < CLASSES ? c : CLASSES - 1);
    const uint64_t n = c == CLASSES ? most + 1 : most,
                   least = c ? most / 2 + 1 : 1025;
    const unsigned many = (c < CLASSES ? 64u >> c : 1) + 1;
    unsigned place[65];
    begin();
    for (unsigned k = 0; k < many; k++)
      place[k] = ask(k % 2 ? n : least < n ? least : n, false);
    demand(ask(n, true) == PLACES, "a refused buffer");
    for (unsigned k = 0; k < many; k++)
      give(place[k], k % 2 ? n : least < n ? least : n, k % 2);
    for (unsigned k = 0; k < 2 && c < CLASSES; k++)
      place[k] = many > 2 || !k ? ask(k ? least : n, false) : PLACES;
    for (unsigned k = 0; k < 2 && c < CLASSES; k++)
      if (place[k] < PLACES)
        give(place[k], k ? least : n, false);
    end(c % 3 ? c % 3 == 1 ? 0 : w.held[c % CLASSES] : NONE);
  }
}
/* Any sizes in any order, and every list with something at the end. */
static void walk(unsigned length, unsigned fails) {
  enum { LIVE = 20 };
  unsigned place[LIVE];
  uint64_t size[LIVE];
  bool live[LIVE] = {false};
  begin();
  for (unsigned step = 0; step < length; step++) {
    const unsigned k = (unsigned)(any() % LIVE);
    if (live[k])
      give(place[k], size[k], any() % 4 == 0);
    else {
      size[k] = 1025 + any() % (UINT64_C(1024) << any() % 9);
      if (any() % 16 == 0)
        size[k] = (UINT64_C(1) << 22) - any() % 4096; /* the whole budget */
      place[k] = ask(size[k], false);
    }
    live[k] = !live[k];
  }
  for (unsigned k = 0; k < LIVE; k++)
    if (live[k])
      give(place[k], size[k], false);
  for (unsigned c = 0; c < CLASSES; c++)
    if (!w.held[c])
      give(ask(UINT64_C(4096) << c, false), UINT64_C(4096) << c, false);
  end(fails);
}
static const char *everything(unsigned rounds) {
  w.bad = NULL;
  w.random = 7;
  w.arena = false;
  w.nexpected = 0;
  w.fails = NONE;
  memset(w.state, 0, sizeof w.state);
  memset(w.held, 0, sizeof w.held);
  memset(w.used, 0, sizeof w.used);
  memset(w.may, 0, sizeof w.may);
  if (setjmp(w.out))
    return w.bad;
  walk(60, NONE);
  walk(60, 3);
  walk(60, EACH);
  classes();
  for (unsigned k = 0; k < rounds; k++)
    walk(400, k);
  return NULL;
}
/* By offset in the two routines, with the changes as below. A half is enough
   where the other one is 0, as in a size, a class and a count, or where an
   error has both. */
typedef struct {
  uint16_t at;
  const char *changes;
} Excuse;
static const Excuse halves[] = {
    {0x00c, "b3"}, {0x010, "b3"},    {0x035, "b8"}, {0x040, "b3"},
    {0x044, "b3"}, {0x07d, "b3"},    {0x081, "b3"}, {0x095, "b0"},
    {0x097, "b8"}, {0x0a1, "b8"},    {0x0ce, "b3"}, {0x0ec, "b3 b8"},
    {0x0fd, "b3"}, {0x102, "b3 b8"}, {0x105, "b3"}, {0x11a, "b3"}};
/* A condition or a shift with a sign is the same for what has none, and so is
   one that asks for less where nothing can be less. */
static const Excuse conditions[] = {
    {0x00a, "b1 q2 q10"},  {0x010, "b20"},       {0x01d, "b3 q8"},
    {0x02d, "b1 q2 q10"},  {0x044, "b20"},       {0x078, "b9"},
    {0x081, "b20"},        {0x08e, "b3 q8"},     {0x095, "b12"},
    {0x09f, "q7 q10 q14"}, {0x0e4, "b1 q2 q10"}, {0x109, "q7 q10 q14"}};
/* Or is move where the target is 0 or the source has every bit, and add, or the
   subtraction of an error, where one of both is 0 or both are errors. */
static const Excuse sums[] = {{0x027, "b15"}, {0x04d, "b15"},
                              {0x059, "b15"}, {0x0fd, "b11 b13"},
                              {0x10b, "b15"}, {0x11a, "b11"}};
/* The word behind the last list is 0 as well, so one more is no list. And there
   is a way into the middle of two instructions that does nothing to a 0. */
static const Excuse rounds_more[] = {{0x105, "c1"}, {0x109, "b2 q4 q12 b11"}};
static bool named(const Excuse *list, size_t n, size_t offset,
                  const char *name) {
  const size_t length = strlen(name);
  for (size_t k = 0; k < n; k++) {
    const char *p = list[k].at == offset ? list[k].changes : NULL;
    while (p) {
      if (!strncmp(p, name, length) && (p[length] == ' ' || !p[length]))
        return true;
      p = strchr(p, ' ');
      p += p != NULL;
    }
  }
  return false;
}
static bool excuse(size_t offset, const char *name) {
#define IN(list) named(list, sizeof list / sizeof *list, offset, name)
  return IN(halves) || IN(conditions) || IN(sums) || IN(rounds_more);
#undef IN
}
static unsigned char bytes[CODE];
static unsigned failures;
static unsigned long changes, excuses;
static void attempt(size_t where, unsigned length, char what, unsigned which) {
  if (!memcmp(w.code + where, bytes + where, length))
    return;
  changes++;
  if (!same_instruction(w.code + where, bytes + where, length)) {
    char name[16];
    snprintf(name, sizeof name, "%c%u", what, which);
    const char *wrong = everything(0);
    const bool known = excuse(where - at.map, name);
    excuses += known;
    if (!wrong != known) {
      fprintf(stderr, "%03zx, %s: %s\n", where - at.map, name,
              wrong ? wrong : "nothing notices it");
      failures++;
    }
  }
  memcpy(w.code + where, bytes + where, length);
}
static void adjust(size_t where, unsigned n, unsigned by) {
  for (unsigned k = 0; k < n; k++) {
    by += w.code[where + k];
    w.code[where + k] = (unsigned char)by;
    by >>= 8;
  }
}
static void change_all(size_t size) {
  for (size_t k = at.map; k < size;) {
    const Form s = form_at(bytes, size, k);
    for (unsigned b = 0; b < 8 * s.length; b++) {
      w.code[k + b / 8] ^= (unsigned char)(1u << b % 8);
      attempt(k, s.length, 'b', b);
    }
    memset(w.code + k, 0x90, s.length);
    attempt(k, s.length, 'n', 0);
    for (unsigned up = 0; up < 2; up++) {
      const unsigned by = up ? 1 : UINT32_MAX;
      adjust(k + s.immediate, s.immediates, by);
      attempt(k, s.length, 'c', up);
      adjust(k + s.displacement, s.displacements, by);
      attempt(k, s.length, 'o', up);
    }
    for (unsigned q = 1; q < 16 && s.conditional; q++) {
      w.code[k + s.opcode] ^= (unsigned char)q;
      attempt(k, s.length, 'q', q);
    }
    k += s.length;
  }
}
static size_t runtime(Needs needs, bool library, unsigned char to[CODE]) {
  Code c = {0};
  uint32_t entry = 0, routine[ROUTINES];
  if (!(library ? x64_library_runtime(&c, OS_LINUX, &entry, routine)
                : x64_runtime(&c, needs, OS_LINUX, 0, &entry, routine)) ||
      c.size > CODE) {
    fprintf(stderr, "the runtime has another form\n");
    exit(1);
  }
  memcpy(to, c.text, c.size);
  const size_t size = c.size;
  free(c.text);
  free(c.links);
  return size;
}
/* Every runtime with buffers ends in the same two routines, and none without
   them has any. */
static void shared(size_t size) {
  for (unsigned k = 0; k < 33; k++) {
    static unsigned char other[CODE];
    const Needs needs = {.memory = k >> 4 & 1,
                         .streams = k & 1 || k & 14,
                         .mode = k & 2 ? MODE_APPLICATION : MODE_RESULT,
                         .arguments = k & 12,
                         .files = k & 4,
                         .network = k & 8};
    size_t n = runtime(needs, k == 32, other);
    Kept there;
    if (k < 16 && !(k & 12)) {
      if (unkept(other, &n, &there)) {
        fprintf(stderr, "a runtime without buffers keeps some\n");
        exit(1);
      }
      continue;
    }
    if (k < 16) /* what reaches arguments always has them */
      continue;
    const size_t whole = n;
    if (!unkept(other, &n, &there) || whole - there.map != size - at.map ||
        there.unmap - there.map != at.unmap - at.map ||
        memcmp(other + there.map, bytes + at.map, size - at.map)) {
      fprintf(stderr, "a runtime keeps its mappings in another way\n");
      exit(1);
    }
  }
}
int main(void) {
  const size_t size = runtime((Needs){.memory = true}, false, bytes);
  size_t less = size;
  unsigned char copy[CODE];
  memcpy(copy, bytes, size);
  if (!unkept(copy, &less, &at)) {
    fprintf(stderr, "the runtime keeps nothing\n");
    return 1;
  }
  shared(size);
  w.room = calloc(PLACES, GIVEN);
  if (!w.room)
    return 1;
  memcpy(w.code, bytes, size);
  w.m = (Emulated){.code = w.code, .size = size, .reach = reach};
  const char *wrong = everything(200);
  if (wrong) {
    fprintf(stderr, "%s at %" PRIx64 "\n", wrong, w.m.rip - at.map);
    return 1;
  }
  for (size_t k = at.map; k < size; k += form_at(bytes, size, k).length)
    if (!seen[k]) {
      fprintf(stderr, "never run: %zx\n", k - at.map);
      failures++;
    }
  printf("%zu bytes, %lu steps, %lu buffers again\n", size - at.map, steps,
         reused);
  change_all(size);
  printf("changes: %lu, not noticed for a reason: %lu\n", changes, excuses);
  free(w.room);
  return failures != 0;
}
