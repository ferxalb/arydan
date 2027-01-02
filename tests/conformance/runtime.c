/* The bytes of every native runtime, followed instruction by instruction in the
   processor of emulate.c against what they promise. Every byte of memory that a
   routine touches has to be one that its contract gives it, every system call
   one that is described, and what comes back has to agree with a model of the
   buffers. The system refuses mappings, takes a text in parts, interrupts and
   fails.

   Then each instruction is changed, one bit, constant or condition at a time,
   and all of it runs again. A change that nothing notices has to be one of
   those listed in excused.c, with the reason why it makes no difference. */
#include "excused.h"
#include "granted.h"
#include "unkept.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Texts and the ways a write can go. */
static void texts(World *w) {
  static const uint64_t values[] = {UINT64_C(42949672960),
                                    0,
                                    9,
                                    10,
                                    99,
                                    100,
                                    UINT64_C(1234567890123456789),
                                    1,
                                    42,
                                    UINT64_MAX,
                                    118,
                                    119,
                                    120,
                                    121,
                                    122,
                                    256};
  for (unsigned way = 0; way < WRITES; way++) {
    for (unsigned k = 0; k < sizeof values / sizeof *values; k++) {
      start(w, 0);
      w->writes = (Writes)way;
      returns(w, values[k]);
    }
    static const uint32_t trap[][3] = {
        {401, 0, 1},          {402, 0xfffff, 0xfffff},
        {406, 12, 0x100000},  {4095, 7, 0x20000a},
        {403, 7, 0x10000001}, {405, 0x80000, 0xffffffff},
        {404, 10, 0xb00063}};
    for (unsigned k = 0; k < sizeof trap / sizeof *trap; k++) {
      start(w, 0);
      w->writes = (Writes)way;
      traps(w, ROUTINE_TRAP, trap[k][0], trap[k][1], trap[k][2]);
    }
  }
  for (unsigned k = 0; k < 120; k++) { /* at many places of the stack */
    start(w, 0);
    if (k % 2)
      returns(w, any(w) >> k / 2);
    else
      traps(w, ROUTINE_TRAP, 401, pick(w, 1u << 20), (uint32_t)any(w));
  }
}
static void lengths(World *w) {
  static const uint32_t of[] = {1, 12, 123, 1234, 12345, 123456, 1000000};
  w->edge = true;
  for (unsigned k = 0; k < 7 * 7 * 5; k++) {
    start(w, 0);
    traps(w, ROUTINE_TRAP, 401, of[k % 7],
          of[k / 7 % 7] | (k / 49 ? of[k / 49 - 1] + 1 : 0) << 20);
  }
  w->edge = false;
}
/* Around the size of a block and of a page, released alone and at the end. */
static void edges(World *w) {
  static const uint16_t from[] = {1016, 1030, 1040, 1052, 1150, 1280,
                                  1534, 4030, 4070, 4090, 8160, 8180};
  for (unsigned k = 0; k < sizeof from / sizeof *from; k++)
    for (unsigned way = 0; way < 2; way++) {
      start(w, k % 4);
      for (unsigned j = 0; j < 12; j++)
        makes(w, true, from[k] + j, 0, 0);
      while (way && w->buffers)
        drops(w, 0);
      traps(w, ROUTINE_TRAP, 401, 5, 6);
    }
  for (unsigned k = 0; k < 24; k++) { /* one, wherever the state is */
    start(w, 3);
    makes(w, true, 3000, 3, 0);
    traps(w, ROUTINE_TRAP, 401, 5, 6);
  }
}
static void sizes(World *w) {
  for (unsigned layout = 0; layout < 4; layout++)
    for (unsigned width = 0; width < 4; width++) {
      start(w, layout);
      uint64_t edge = BLOCK >> width;
      const uint64_t n[] = {1,
                            0,
                            7,
                            edge - 1,
                            edge,
                            edge + 1,
                            edge / 2 + 1,
                            5000 >> width,
                            2 * PAGE,
                            511,
                            8,
                            600000};
      unsigned count = sizeof n / sizeof *n;
      for (unsigned round = 0; round < 2; round++) {
        for (unsigned k = 0; k < count; k++)
          makes(w, true, n[k], width, 0);
        for (unsigned k = 0; k < count; k++)
          drops(w, round ? w->buffers - 1 : pick(w, w->buffers));
      }
      makes(w, true, LIVE, width, 0);
      drops(w, 0);
      returns(w, width);
    }
}
static void regions(World *w) {
  for (unsigned layout = 0; layout < 4; layout++) {
    start(w, layout);
    for (unsigned round = 0; round < 2; round++) { /* many records */
      opens(w);
      for (unsigned k = 0; k < 300; k++)
        makes(w, false, 2, 2, 0);
      opens(w);
      makes(w, false, 2, 2, 0);
      closes(w);
      closes(w);
    }
    start(w, layout);
    opens(w); /* one that is empty, before there is an arena */
    closes(w);
    for (unsigned k = 0; k < REGIONS; k++) {
      opens(w);
      for (unsigned j = pick(w, 4); j; j--)
        makes(w, !pick(w, 3), pick(w, 300), pick(w, 4), 0);
    }
    for (unsigned k = 0; k < REGIONS; k++) {
      closes(w);
      if (k % 7 == 3) {
        opens(w);
        makes(w, false, 2000, 3, 0);
        makes(w, false, 2, 3, 0);
        closes(w);
      }
    }
    while (w->buffers)
      drops(w, pick(w, w->buffers));
    returns(w, 1);
  }
}
/* Both budgets for elements, and mappings that are refused. */
static void refusals(World *w) {
  static const uint64_t errors[] = {(uint64_t)-12, (uint64_t)-1,
                                    (uint64_t)-4095};
  for (unsigned k = 0; k < 12; k++) {
    bool owned = k % 2;
    start(w, k % 3);
    if (!owned)
      opens(w);
    w->error = errors[k / 2 % 3];
    uint64_t n = k < 6 ? 3 : 3000;
    makes(w, owned, n, 3, 1); /* no arena */
    start(w, k % 3);
    if (!owned)
      opens(w);
    w->error = errors[k / 2 % 3];
    makes(w, owned, 3000, 3, 2); /* no mapping behind the arena */
    start(w, k % 3);
    opens(w);
    makes(w, false, 5000, 1, 0);
    makes(w, true, 5, 1, 0);
    makes(w, owned, 5000, 1, 0);
    w->error = errors[k / 2 % 3];
    makes(w, owned, 5000, 1, 1);
  }
  static const uint64_t past[] = {1, 2, 0};
  for (unsigned k = 0; k < 6; k++) {
    bool owned = k % 2;
    start(w, k % 3);
    opens(w);
    makes(w, true, 1000, 0, 0);
    makes(w, false, LIVE - 1000 - past[k / 2], 0, 0);
    makes(w, owned, past[k / 2], 3, 0);
    makes(w, owned, 0, 3, 0);
    makes(w, owned, k < 3 ? 1 : UINT64_MAX - k, 0, 0);
    start(w, 0);
    makes(w, true, k < 3 ? LIVE + 1 : UINT64_C(1) << (30 + 6 * k), 3, 0);
  }
}
static void walk(World *w, unsigned length) {
  start(w, pick(w, 3));
  for (unsigned step = 0; step < length; step++) {
    unsigned what = pick(w, 100), width = pick(w, 4);
    if (what < 8 && w->regions < REGIONS)
      opens(w);
    else if (what < 16 && w->regions)
      closes(w);
    else if (what < 60 && w->buffers < 30) {
      uint64_t n = pick(w, 4) ? pick(w, 200) : pick(w, 30000);
      makes(w, !w->regions || pick(w, 2), n, width, 0);
    } else {
      unsigned k = 0;
      while (k < w->buffers && w->buffer[k].region)
        k++;
      if (k < w->buffers)
        drops(w, k);
    }
  }
  if (pick(w, 2)) {
    traps(w, ROUTINE_TRAP, 401, 5, 6);
    return;
  }
  while (w->regions)
    closes(w);
  while (w->buffers)
    drops(w, 0);
  returns(w, any(w));
}
/* As many buffers as there may be, and one more. */
static void crowd(World *w) {
  for (unsigned owned = 0; owned < 2; owned++) {
    start(w, owned ? 2 : 0);
    opens(w);
    for (unsigned k = 0; k < ALLOCS; k++)
      makes(w, owned, k % 100 == 0 ? 200 : 0, 3, 0);
    if (!owned) { /* a region with all of them */
      closes(w);
      w->foreign = 0x5000; /* a number past the last record */
      for (unsigned k = 0; k < 4; k++)
        w->words[k] = (unsigned char)(ALLOCS >> 8 * k);
      stops(w, ROUTINE_DROP, w->foreign + HEADER);
      continue;
    }
    for (unsigned k = 0; k < 40; k++) /* some come back in another order */
      drops(w, pick(w, w->buffers));
    for (unsigned k = 0; k < 40; k++)
      makes(w, false, 1, 0, 0);
    makes(w, true, 0, 0, 0);
  }
}
/* What no accepted program does stops the process before it says anything. */
static void misuse(World *w) {
  start(w, 0);
  stops(w, ROUTINE_LEAVE, 0);
  start(w, 0);
  stops(w, ROUTINE_ALLOC, 1);
  start(w, 0);
  for (unsigned k = 0; k < REGIONS; k++)
    opens(w);
  stops(w, ROUTINE_ENTER, 0);
  for (unsigned large = 0; large < 2; large++) {
    uint64_t n = large ? 1000 : 3;
    start(w, 1); /* twice, for one that was the first and one that was not */
    makes(w, true, 3, 3, 0);
    makes(w, true, 3, 3, 0);
    uint64_t at = w->buffer[large].at;
    drops(w, large);
    stops(w, ROUTINE_DROP, at);
    start(w, 1); /* inside of one */
    makes(w, true, n, 3, 0);
    makes(w, true, 3, 3, 0);
    stops(w, ROUTINE_DROP, w->buffer[1].at + 8);
    start(w, 2); /* what is left at the end */
    if (large)
      opens(w);
    else
      makes(w, true, 3, 3, 0);
    returns(w, 0);
    start(w, 2); /* memory that does not go back */
    makes(w, true, 3, 3, 0);
    if (large)
      makes(w, true, n, 3, 0);
    w->keeps = true;
    if (large)
      stops(w, ROUTINE_DROP, w->buffer[1].at);
    else
      stops(w, ROUTINE_TRAP, 0);
  }
  /* An address of something else, whose number is one that is used, the next,
     or none. */
  static const uint32_t numbers[] = {0, 1, 2, 7, UINT32_MAX};
  for (unsigned k = 0; k < sizeof numbers / sizeof *numbers; k++) {
    start(w, 1);
    makes(w, true, 3, 3, 0);
    makes(w, true, 3, 3, 0);
    w->foreign = UINT64_C(0x7ffe00000000);
    for (unsigned j = 0; j < sizeof w->words; j++)
      w->words[j] = (unsigned char)(numbers[k] >> 8 * (j % 4));
    stops(w, ROUTINE_DROP, w->foreign + HEADER);
  }
  for (unsigned k = 0; k < 6; k++) { /* with many buffers, some released */
    start(w, k % 2 ? 0 : 2);
    for (unsigned j = 0; j < 20; j++)
      makes(w, true, 3, 3, 0);
    w->foreign = k % 2 ? 0x5000 : UINT64_C(0x7ffe00000000);
    uint32_t number = k < 2 ? 5000 : 0;
    if (k == 4) /* half of the address is that of the first */
      w->foreign = w->buffer[0].at - HEADER + (UINT64_C(5) << 32);
    if (k < 4)
      drops(w, 7);
    for (unsigned j = 0; j < sizeof w->words; j++)
      w->words[j] = (unsigned char)(number >> 8 * (j % 4));
    stops(w, ROUTINE_DROP, w->foreign + HEADER);
  }
  start(w, 0); /* a buffer and a region, and as many as a byte does not count */
  opens(w);
  makes(w, true, 1, 0, 0);
  returns(w, 0);
  start(w, 0);
  for (unsigned k = 0; k < 256; k++)
    makes(w, true, 1, 0, 0);
  returns(w, 0);
  /* A block that was never used, just past the last. */
  start(w, 1);
  makes(w, true, 3, 3, 0);
  stops(w, ROUTINE_DROP, w->arena_at + TABLE + BLOCK);
  /* Counts that do not fit what is released. */
  for (unsigned k = 0; k < 2; k++) {
    start(w, 1);
    makes(w, true, 3, 3, 0);
    set_word(w, w->state + (k ? 16 : 8), k ? 4 : 8, k ? 0 : 2);
    stops(w, ROUTINE_DROP, w->buffer[0].at);
  }
  demand(w, record_of(w) == 0, "the first record is not 0");
}

/* Each transfer that the routines of the streams can be asked for, with every
   kind of answer, and what the contract makes of it. */
static void transfers(World *w) {
  enum { INTERRUPTED_CALL = -4, PIPE = -32 };
  static const struct {
    unsigned at, call, stream;
  } way[] = {
      {ROUTINE_READ, 0, 0}, {ROUTINE_WRITE, 1, 1}, {ROUTINE_ERROR, 1, 2}};
  static const uint64_t lengths[] = {0,
                                     1,
                                     2,
                                     255,
                                     65536,
                                     LIVE,
                                     UINT64_C(1) << 31,
                                     UINT64_C(1) << 32,
                                     (UINT64_C(1) << 32) + 1};
  static const uint64_t places[] = {8, UINT64_C(0x7fff12345679),
                                    UINT64_C(0x100000000)};
  static const int errors[] = {PIPE, -1, -5, -9, -11, -33, -31, -3, -4095};
  start(w, 0);
  for (unsigned k = 0; k < 3; k++)
    for (unsigned size = 0; size < sizeof lengths / sizeof *lengths; size++)
      for (unsigned p = 0; p < 3; p++) {
        const uint64_t n = lengths[size];
        Transfer t = {way[k].call, way[k].stream, places[p], n, {0}, 0, 0};
        if (!n) {
          moves(w, way[k].at, t, 0);
          continue;
        }
        for (unsigned waits = 0; waits < 4; waits += 3) {
          t.answers = waits + 1;
          for (unsigned j = 0; j < waits; j++)
            t.answer[j] = (uint64_t)(int64_t)INTERRUPTED_CALL;
          const uint64_t some[] = {n, 1, n - n / 2};
          for (unsigned j = 0; j < 3; j++) {
            t.answer[waits] = some[j];
            moves(w, way[k].at, t, some[j]);
          }
          t.answer[waits] = 0;
          moves(w, way[k].at, t, k ? HOST_FAILED : 0);
          for (unsigned j = 0; j < sizeof errors / sizeof *errors; j++) {
            t.answer[waits] = (uint64_t)(int64_t)errors[j];
            moves(w, way[k].at, t,
                  k && errors[j] == PIPE ? HOST_CLOSED : HOST_FAILED);
          }
        }
      }
  returns(w, 0);
  if (!w->stateful)
    return;
  start(w, 1); /* the state of the memory stays what it is */
  makes(w, true, 10, 0, 0);
  moves(w, ROUTINE_READ, (Transfer){0, 0, w->buffer[0].at, 10, {7}, 1, 0}, 7);
  moves(w, ROUTINE_WRITE, (Transfer){1, 1, w->buffer[0].at, 7, {7}, 1, 0}, 7);
  drops(w, 0);
  traps(w, ROUTINE_TRAP, 401, 5, 6);
}
/* The constants of a runtime of the streams that an application has otherwise:
   which bits of them. */
static struct {
  uint32_t at;
  unsigned char bits;
} difference[3];
static void change_mode(World *w) {
  w->application = !w->application;
  for (unsigned k = 0; k < 3; k++)
    w->code[difference[k].at] ^= difference[k].bits;
}

/* All of it. `rounds`: how many random programs. NULL, or what was wrong. */
static const char *everything(World *w, unsigned rounds) {
  w->bad = NULL;
  w->random = 7;
  if (setjmp(w->out))
    return w->bad;
  w->empty = 2;
  w->edge = false;
  if (w->given)
    accesses(w);
  texts(w);
  lengths(w);
  if (w->host)
    transfers(w);
  if (!w->stateful)
    return NULL;
  sizes(w);
  edges(w);
  regions(w);
  refusals(w);
  for (w->empty = 0; w->empty < 2; w->empty++)
    misuse(w);
  for (unsigned k = 0; k < rounds; k++)
    walk(w, 150);
  crowd(w);
  return NULL;
}
/* The same for both ends that a runtime of the streams can have. */
static const char *all(World *w, unsigned rounds) {
  const char *wrong = everything(w, rounds);
  if (wrong || !w->host)
    return wrong;
  change_mode(w);
  wrong = everything(w, rounds);
  change_mode(w);
  return wrong;
}
static World world;
static unsigned char bytes[CODE];
static size_t size;
static uint32_t call_of_main;
/* The bytes for what a program needs, with a call to where `main` would be. */
static size_t runtime_for(Needs needs, unsigned char to[CODE]) {
  Code c = {0};
  uint32_t entry = 0;
  if (!x64_runtime(&c, needs, OS_LINUX, 0, &entry, routine) || entry ||
      c.size > CODE || c.nlinks != 1) {
    fprintf(stderr, "the runtime has another form\n");
    exit(1);
  }
  call_of_main = c.links[0].at;
  memcpy(to, c.text, c.size);
  size_t n = c.size;
  Kept kept;
  if (routine[ROUTINE_NEW] && !unkept(to, &n, &kept)) {
    fprintf(stderr, "the runtime does not keep its mappings\n");
    exit(1);
  }
  uint32_t far = (uint32_t)n + 64 - (call_of_main + 4);
  for (unsigned k = 0; k < 4; k++)
    to[call_of_main + k] = (unsigned char)(far >> 8 * k);
  free(c.text);
  free(c.links);
  return n;
}
static void take(World *w, bool stateful, bool host, bool given, bool files) {
  static unsigned char other[CODE];
  Needs needs = {stateful, host, MODE_RESULT, given, files, false, false};
  size = runtime_for(needs, bytes);
  if (host) {
    unsigned n = 0;
    needs.mode = MODE_APPLICATION;
    if (runtime_for(needs, other) != size)
      exit(1);
    for (uint32_t k = 0; k < size; k++)
      if (bytes[k] != other[k]) {
        if (n == 3) {
          fprintf(stderr, "an application has other code\n");
          exit(1);
        }
        difference[n].at = k;
        difference[n++].bits = bytes[k] ^ other[k];
      }
  }
  w->stateful = stateful;
  w->host = host;
  w->given = given;
  w->files = files;
  w->application = false;
  w->m =
      (Emulated){.code = w->code, .size = size, .reach = reach, .context = w};
  memcpy(w->code, bytes, size);
}
static unsigned long changes, same, unnoticed[REASONS];
static unsigned failures;
/* b: a bit, n: nothing is left, c and o: a constant or an offset is one less or
   more, q: another condition. */
static void attempt(World *w, size_t at, unsigned length, char what,
                    unsigned which) {
  if (!memcmp(w->code + at, bytes + at, length))
    return;
  changes++;
  if (same_instruction(w->code + at, bytes + at, length))
    same++;
  else {
    char name[16];
    snprintf(name, sizeof name, "%c%u", what, which);
    Reason known = w->given ? excuse_access(at, name)
                            : excuse(w->stateful, w->host, at, name);
    const char *wrong = all(w, 3);
    if (!wrong)
      unnoticed[known < REASONS ? known : 0]++;
    if (!wrong != (known < REASONS)) {
      fprintf(stderr, "%s runtime%s, %03zx, %s: %s\n",
              w->stateful ? "second" : "first",
              w->given  ? " of files"
              : w->host ? " of streams"
                        : "",
              at, name, wrong ? wrong : "nothing notices it");
      failures++;
    }
  }
  memcpy(w->code + at, bytes + at, length);
}
static void adjust(World *w, size_t at, unsigned n, unsigned by) {
  for (unsigned k = 0; k < n; k++) {
    by += w->code[at + k];
    w->code[at + k] = (unsigned char)by;
    by >>= 8;
  }
}
/* `from` and `to`: what is in another runtime as well, and changed there. */
static void change_all(World *w, unsigned part, unsigned parts, size_t from,
                       size_t to) {
  unsigned number = 0;
  for (size_t at = 0; at < size; number++) {
    Form s = form_at(bytes, size, at);
    if (number % parts == part && !(at >= from && at < to)) {
      bool linked = at + 1 == call_of_main;
      for (unsigned k = 0; k < 8 * (linked ? 1 : s.length); k++) {
        w->code[at + k / 8] ^= (unsigned char)(1u << k % 8);
        attempt(w, at, s.length, 'b', k);
      }
      memset(w->code + at, 0x90, s.length);
      attempt(w, at, s.length, 'n', 0);
      for (unsigned k = 0; k < 2 && !linked; k++) {
        unsigned by = k ? 1 : UINT32_MAX;
        adjust(w, at + s.immediate, s.immediates, by);
        attempt(w, at, s.length, 'c', k);
        adjust(w, at + s.displacement, s.displacements, by);
        attempt(w, at, s.length, 'o', k);
      }
      for (unsigned k = 1; k < 16 && s.conditional; k++) {
        w->code[at + s.opcode] ^= (unsigned char)k;
        attempt(w, at, s.length, 'q', k);
      }
    }
    at += s.length;
  }
}
/* The runtime for arguments and files has a new entry, then that of the streams
   from its call of main on, byte for byte, then its routines, and the one for
   arguments alone is the start of it. */
static void nested(size_t *from, size_t *to) {
  enum { ENTRY = 84, OLD = 0x40 };
  static unsigned char streams[CODE], arguments[CODE], both[CODE];
  Needs needs = {true, true, MODE_RESULT, false, false, false, false};
  size_t n = runtime_for(needs, streams);
  needs.arguments = true;
  size_t less = runtime_for(needs, arguments);
  needs.files = true;
  size_t more = runtime_for(needs, both);
  *from = ENTRY;
  *to = ENTRY + n - OLD;
  if (call_of_main != ENTRY + 1 || *to >= less || less >= more ||
      memcmp(both + ENTRY + 5, streams + OLD + 5, n - OLD - 5) ||
      memcmp(both + ENTRY + 5, arguments + ENTRY + 5, less - ENTRY - 5) ||
      memcmp(both, arguments, ENTRY)) {
    fprintf(stderr, "a runtime is not the other one with more\n");
    exit(1);
  }
}
int main(int argc, char **argv) {
  unsigned part = argc > 2 ? (unsigned)atoi(argv[1]) : 0,
           parts = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
  size_t from = 0, to = 0;
  for (unsigned k = 0; k < 6; k++) {
    if (k == 4)
      nested(&from, &to);
    take(&world, k % 2 || k == 4, k / 2, k >= 4, k == 5);
    memset(world.seen, 0, sizeof world.seen);
    world.steps = 0;
    const char *wrong = all(&world, 300);
    if (wrong) {
      fprintf(stderr, "%s at %" PRIx64 "\n", wrong, world.m.rip);
      return 1;
    }
    unsigned instructions = 0;
    for (size_t at = 0; at < size; instructions++) {
      if (!world.seen[at])
        printf("never run: %zx\n", at);
      at += form_at(bytes, size, at).length;
    }
    printf("%s%s: %zu bytes, %u instructions, %lu steps\n",
           k % 2 || k == 4 ? "memory" : "plain",
           k == 5   ? ", files"
           : k == 4 ? ", arguments"
           : k / 2  ? ", streams"
                    : "",
           size, instructions, world.steps);
    fflush(stdout);
    if (k != 4)
      change_all(&world, part, parts, from, to);
  }
  printf("changes: %lu, the same instruction: %lu\n", changes, same);
  for (unsigned k = 0; k < REASONS; k++)
    printf("not noticed, %s: %lu\n", reason_names[k], unnoticed[k]);
  return failures != 0;
}
