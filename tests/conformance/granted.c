/* Arguments and files for the runtimes that reach them. */
#include "granted.h"
#include <string.h>
StartWords start_words;
enum { LIMIT = 65536, NAME = 255, PAGE_OF_NAME = 256 };
enum { FAR_WORDS = 8 }; /* a word is that far from the next, in 2^32 bytes */
static uint64_t said(unsigned what, uint64_t count) {
  return (uint64_t)what << 32 | count;
}
/* The outcomes, written here again. */
enum { FINE, MISSING, SMALL, LARGE, INVALID, EXISTS, REFUSED, FAILED, OPEN };

void give(World *w, uint64_t sp) {
  set_word(w, sp, 8, (uint64_t)start_words.count + start_words.more);
  for (unsigned k = 0; k < start_words.count; k++)
    set_word(w, sp + 8 + 8 * k, 8, start_words.at[k]);
  set_word(w, sp + 8 + 8 * start_words.count, 8, 0);
}
unsigned char *granted(World *w, uint64_t at, bool write) {
  Access *a = w->access;
  if (a && a->bytes && at - a->at < a->n && at - a->at < LIMIT + 8)
    return write ? &a->bytes[at - a->at] : NULL;
  if (write)
    return NULL;
  if (a && a->path && at - a->path_at < a->path_n &&
      at - a->path_at < PAGE_OF_NAME)
    return (unsigned char *)(uintptr_t)&a->path[at - a->path_at];
  /* Not the first of them, which is no argument. */
  for (unsigned k = 1; a && k < start_words.count; k++)
    if (at - start_words.at[k] <= start_words.n[k])
      return (unsigned char *)(uintptr_t)&start_words
          .bytes[k][at - start_words.at[k]];
  if (a && ((at >= w->first && at < w->first + 8) ||
            (at >= w->first + 16 &&
             at < w->first + 8 + 8 * (uint64_t)start_words.count)))
    return &w->stack[at - (TOP - STACK_BYTES)];
  return NULL;
}

/* The system. */
static uint64_t opening(World *w, Access *a) {
  /* As the architecture writes them: read or write, create, exclusive, then no
     terminal, no waiting, no link and closed by exec. */
  enum { FLAGS = 0x100 | 0x800 | 0x20000 | 0x80000, WRITES_NEW = 1 | 64 | 128 };
  const uint64_t *r = w->m.reg;
  demand(w, (uint32_t)r[DI] == (uint32_t)-100, "another directory");
  demand(w, (uint32_t)r[DX] == (FLAGS | (a->creates ? WRITES_NEW : 0)),
         "other flags");
  demand(w, !a->creates || (uint32_t)r[10] == 0666, "another mode");
  demand(w, a->path_n - 1 < NAME, "a name that is too long is opened");
  for (uint64_t k = 0; k <= a->path_n; k++) {
    const unsigned char *p = reach(w, r[SI] + k, false);
    demand(w, p && *p == (k < a->path_n ? a->path[k] : 0), "another name");
  }
  if (a->opens++ < a->interrupted)
    return (uint64_t)-4;
  demand(w, a->opens == a->interrupted + 1, "a file is opened twice");
  return (uint64_t)a->opened;
}
static uint64_t looking(World *w, const Access *a) {
  enum { STAT = 144, MODE = 24 };
  for (unsigned k = 0; k < STAT; k++) {
    unsigned char *p = reach(w, w->m.reg[SI] + k, true);
    demand(w, p, "no room for what a file is");
    *p = (unsigned char)(k >= MODE && k < MODE + 4 ? a->mode >> 8 * (k - MODE)
                                                   : any(w));
  }
  return (uint64_t)a->examined;
}
static uint64_t moving(World *w, Access *a) {
  const uint64_t *r = w->m.reg;
  if (a->done < a->n)
    demand(w, r[SI] == a->at + a->done && r[DX] == a->n - a->done,
           "other bytes of a file");
  else {
    unsigned char *p = reach(w, r[SI], true);
    demand(w, !a->creates && p && r[DX] == 1, "more than the slice");
    *p = 0xee;
  }
  demand(w, a->asked < a->answers, "a transfer after the last");
  int64_t answer = a->answer[a->asked++];
  if (answer > 0 && a->done < a->n)
    a->done += (uint64_t)answer;
  return (uint64_t)answer;
}
uint64_t grant(World *w) {
  Access *a = w->access;
  const uint64_t *r = w->m.reg;
  if (r[AX] == 257)
    return opening(w, a);
  demand(w,
         a->opens == a->interrupted + 1 && a->opened >= 0 && !a->closes &&
             (uint32_t)r[DI] == (uint32_t)a->opened,
         "a call for what is not open");
  switch (r[AX]) {
  case 0:
    demand(w, !a->creates && a->looks, "a read of what may be anything");
    return moving(w, a);
  case 1:
    demand(w, a->creates, "a write to what was read");
    return moving(w, a);
  case 3:
    a->closes++;
    return (uint64_t)a->closed;
  case 5:
    demand(w, !a->creates && !a->looks++, "another look");
    return looking(w, a);
  default:
    demand(w, false, "another system call");
    return 0;
  }
}

/* What has to come back, from the contract. */
static bool one_component(const Access *a) {
  if (!a->path_n || a->path_n > NAME)
    return false;
  bool dots = a->path_n < 3;
  for (uint64_t k = 0; k < a->path_n; k++) {
    if (!a->path[k] || a->path[k] == '/')
      return false;
    dots &= a->path[k] == '.';
  }
  return !dots;
}
static uint64_t moved(const Access *a) {
  uint64_t done = 0;
  for (unsigned k = 0;; k++) {
    if (a->creates && done == a->n)
      return said(FINE, done);
    int64_t answer = a->answer[k];
    if (answer == -4)
      continue;
    if (answer < 0 || (a->creates && !answer))
      return said(FAILED, done);
    if (!answer)
      return said(FINE, done);
    if (done == a->n)
      return said(SMALL, done);
    done += (uint64_t)answer;
  }
}
static uint64_t model(const Access *a) {
  if (!one_component(a))
    return said(INVALID, 0);
  if (a->opened < 0)
    return said(a->opened == -2                       ? MISSING
                : a->opened == -17                    ? EXISTS
                : a->opened == -40 || a->opened == -6 ? REFUSED
                                                      : FAILED,
                0);
  uint64_t end = !a->creates && a->examined ? said(FAILED, 0)
                 : !a->creates && (a->mode & 0170000) != 0100000
                     ? said(REFUSED, 0)
                     : moved(a);
  return end >> 32 == FINE && a->closed ? said(OPEN, end) : end;
}
static void file(World *w, Access a) {
  w->access = &a;
  uint64_t is = asks(w, a.creates ? ROUTINE_CREATE_FILE : ROUTINE_READ_FILE,
                     (const uint64_t[4]){a.path_at, a.path_n, a.at, a.n});
  w->access = NULL;
  demand(w, is == model(&a), "a file ends in something else");
  bool valid = one_component(&a);
  demand(w, a.opens == (valid ? a.interrupted + 1 : 0), "a file is not opened");
  demand(w, a.closes == (valid && a.opened >= 0),
         "a descriptor is not closed once");
}
static const unsigned char usual[] = "name";
static Access some_file(bool creates) {
  return (Access){.creates = creates,
                  .path = usual,
                  .path_at = UINT64_C(0x500001),
                  .path_n = 4,
                  .at = UINT64_C(0x7fff12345679),
                  .n = 10,
                  .opened = 3,
                  .mode = 0100644,
                  .answer = {10, 0},
                  .answers = creates ? 1 : 2};
}
static void names(World *w, bool creates) {
  static const struct {
    const char *text;
    unsigned n;
  } name[] = {{"a", 1},
              {".", 1},
              {"..", 2},
              {"...", 3},
              {".a", 2},
              {"a.", 2},
              {"..a", 3},
              {"/", 1},
              {"", 1},
              {"a/", 2},
              {"/a", 2},
              {"a/b", 3},
              {"a\0b", 3},
              {"\0a", 2},
              {"a", 2},
              {"./a", 3},
              {"\xff\x80\x01", 3},
              {"-", 1},
              {"\\", 1},
              {".\0", 2},
              {"..\0", 3},
              {"0", 1},
              {"n", 1},
              {"o", 1},
              {".-", 2},
              {".\x80", 2},
              {"..\xff", 3}};
  static const uint64_t lengths[] = {
      0,         254, 255, 256, 257, UINT64_C(1) << 32, (UINT64_C(1) << 32) + 1,
      UINT64_MAX};
  static unsigned char wide[PAGE_OF_NAME];
  for (unsigned k = 0; k < sizeof name / sizeof *name; k++) {
    Access a = some_file(creates);
    a.path = (const unsigned char *)name[k].text;
    a.path_n = name[k].n;
    file(w, a);
  }
  for (unsigned k = 0; k < sizeof lengths / sizeof *lengths; k++) {
    Access a = some_file(creates);
    memset(wide, 'x', sizeof wide);
    a.path = wide;
    a.path_n = lengths[k];
    file(w, a);
    if (!k || k > 2)
      continue;
    wide[lengths[k] - 1] = k % 2 ? '/' : 0;
    file(w, a);
    memset(wide, '.', sizeof wide);
    file(w, a);
  }
}
static void openings(World *w, bool creates) {
  static const int64_t opened[] = {0,   1,   3,   1023, INT32_MAX, -2, -17,
                                   -40, -6,  -1,  -3,   -5,        -7, -13,
                                   -16, -18, -39, -41,  -4095,     -12};
  for (unsigned k = 0; k < sizeof opened / sizeof *opened; k++)
    for (unsigned way = 0; way < 4; way++) {
      Access a = some_file(creates);
      a.opened = opened[k];
      a.interrupted = way % 2 * 2;
      a.closed = way / 2 ? -5 : 0;
      a.at = way ? 16 : UINT64_C(0x100000000);
      file(w, a);
    }
}
static void kinds(World *w) {
  static const uint32_t mode[] = {0100000, 0100644, 0107777, 0040755, 0010600,
                                  0020600, 0060600, 0120777, 0140777, 0,
                                  0170000, 0000644, 0110644, 0030600};
  static const int64_t looked[] = {0, -5, -9, -256, -4095, -4};
  for (unsigned k = 0; k < sizeof mode / sizeof *mode; k++)
    for (unsigned j = 0; j < sizeof looked / sizeof *looked; j++)
      for (unsigned way = 0; way < 2; way++) {
        Access a = some_file(false);
        a.mode = mode[k];
        a.examined = looked[j];
        a.closed = way ? -5 : 0;
        if (looked[j] || (mode[k] & 0170000) != 0100000)
          a.answers = 0;
        file(w, a);
      }
}
/* Each length with the ways in which the bytes of a file can go. */
static void ways(World *w, bool creates) {
  static const uint64_t lengths[] = {
      0, 1, 2, 10, 255, UINT64_C(1) << 20, UINT32_MAX - 8, UINT64_C(1) << 31};
  static const int64_t closed[] = {0, -5, -4, -256};
  for (unsigned k = 0; k < sizeof lengths / sizeof *lengths; k++) {
    const int64_t n = (int64_t)lengths[k], half = n - n / 2;
    /* Whole and exact, in two parts, too much, an end before the last and a
       failure in each place. */
    const int64_t way[][ANSWERS] = {{n, 0},
                                    {-4, n, -4, 0},
                                    {half, n / 2, 0},
                                    {1, -4, -4, n - 1, 0},
                                    {n, 1},
                                    {n, -4, 1},
                                    {1, 0},
                                    {0},
                                    {-5},
                                    {-4, -28},
                                    {-32},
                                    {half, -28},
                                    {1, -4, -5},
                                    {n, -5},
                                    {-1},
                                    {-3},
                                    {half, -4095}};
    for (unsigned j = 0; j < sizeof way / sizeof *way; j++) {
      Access a = some_file(creates);
      a.n = lengths[k];
      memcpy(a.answer, way[j], sizeof a.answer);
      /* How many of them the contract makes a routine ask for. An answer of
         more than was asked is none that a system gives. */
      uint64_t done = 0;
      bool sound = true, over = creates && !a.n;
      for (a.answers = 0; !over && sound && a.answers < ANSWERS;) {
        const int64_t v = a.answer[a.answers++];
        if (v == -4)
          continue;
        const bool full = done == a.n;
        sound = v <= (full ? 1 : (int64_t)(a.n - done));
        over = v <= 0 || full;
        if (!over)
          done += (uint64_t)v;
        over |= creates && done == a.n;
      }
      if (!sound || !over)
        continue;
      for (unsigned c = 0; c < sizeof closed / sizeof *closed; c++) {
        a.closed = closed[c];
        file(w, a);
      }
    }
  }
}

/* StartWords. */
static unsigned char word_bytes[4][LIMIT + 2], taken[LIMIT + 8];
static void words(unsigned count, const size_t n[GIVEN]) {
  static const unsigned char none[1] = {0};
  start_words = (StartWords){.count = count};
  for (unsigned k = 0; k < count; k++) {
    unsigned char *text = k ? word_bytes[k - 1] : NULL;
    start_words.n[k] = k ? n[k] : 0;
    start_words.bytes[k] = k ? text : none;
    start_words.at[k] = ((uint64_t)FAR_WORDS * k + 1) << 32 | (17 * k + 3);
    if (!k)
      continue;
    for (size_t j = 0; j < n[k]; j++)
      text[j] = (unsigned char)(1 + (j * 7 + k + (j >> 8)) % 255);
    text[n[k]] = 0;
  }
}
static void argument(World *w, uint64_t index, uint64_t room) {
  Access a = {.at = UINT64_C(0x600000000), .n = room, .bytes = taken};
  const uint64_t count = start_words.count ? start_words.count - 1 : 0;
  memset(taken, 0xc3, sizeof taken);
  w->patience = index < count ? 12 * start_words.n[index + 1] : 0;
  w->access = &a;
  uint64_t is = asks(w, ROUTINE_ARGUMENT,
                     (const uint64_t[4]){index, a.at, room, any(w)}),
           n = index < count ? start_words.n[index + 1] : 0;
  w->access = NULL;
  w->patience = 0;
  demand(w,
         is == (index >= count ? said(MISSING, 0)
                : n > LIMIT    ? said(LARGE, 0)
                : n > room     ? said(SMALL, n)
                               : n),
         "an argument is something else");
  const bool whole = index < count && n <= LIMIT && n <= room;
  if (whole)
    demand(w, !memcmp(taken, start_words.bytes[index + 1], n),
           "an argument has other bytes");
  for (size_t k = whole ? n : 0; k < sizeof taken; k++)
    demand(w, taken[k] == 0xc3, "more than an argument is written");
}
static void counted(World *w) {
  Access none = {0};
  w->access = &none;
  uint64_t is = asks(w, ROUTINE_COUNT,
                     (const uint64_t[4]){any(w), any(w), any(w), any(w)});
  w->access = NULL;
  demand(w,
         is ==
             (start_words.count ? start_words.count - 1 + start_words.more : 0),
         "another number of arguments");
}
static void short_words(World *w) {
  static const size_t n[][GIVEN] = {{0, 5, 0, 1, 300}, {0, 0, 2, 3, 255}};
  static const uint64_t past[] = {
      4, 5, UINT64_C(1) << 32, UINT64_C(1) << 61, UINT64_MAX - 1, UINT64_MAX};
  for (unsigned count = 0; count <= GIVEN; count++)
    for (unsigned k = 0; k < 2; k++) {
      words(count, n[k]);
      start(w, k);
      counted(w);
      for (uint64_t index = 0; index < 4; index++) {
        const size_t size = index + 1 < count ? n[k][index + 1] : 0;
        const uint64_t room[] = {
            size, size + 1, 0, size ? size - 1 : 0, 65536, UINT64_C(1) << 32};
        for (unsigned j = 0; j < sizeof room / sizeof *room; j++)
          argument(w, index, room[j]);
      }
      for (unsigned j = 0; j < sizeof past / sizeof *past; j++)
        argument(w, past[j], 10);
      counted(w);
      returns(w, count);
    }
}
/* More of them than a byte or a half counts. Only the first are there, and only
   those are asked for. */
static void many_words(World *w) {
  static const size_t n[GIVEN] = {0, 1, 0, 7, 200};
  static const uint32_t more[] = {251, 65531, INT32_MAX - GIVEN};
  for (unsigned k = 0; k < sizeof more / sizeof *more; k++) {
    words(GIVEN, n);
    start_words.more = more[k];
    start(w, k);
    counted(w);
    for (uint64_t index = 0; index + 1 < GIVEN; index++)
      argument(w, index, 200);
    returns(w, k);
  }
}
static void long_words(World *w) {
  static const size_t n[GIVEN] = {0, LIMIT - 1, LIMIT, LIMIT + 1, 3};
  words(GIVEN, n);
  start(w, 0);
  for (uint64_t index = 0; index < 3; index++)
    argument(w, index, LIMIT + 1);
  argument(w, 2, UINT64_C(1) << 40);
  argument(w, 1, LIMIT);
  argument(w, 1, LIMIT - 1);
  returns(w, 0);
}
void accesses(World *w) {
  static const size_t two[GIVEN] = {0, 1, 1};
  short_words(w);
  many_words(w);
  words(3, two);
  for (unsigned creates = 0; w->files && creates < 2; creates++) {
    start(w, creates);
    names(w, creates);
    openings(w, creates);
    if (!creates)
      kinds(w);
    ways(w, creates);
    returns(w, 5);
  }
  start(w, 1); /* between buffers and transfers, each of which stays as it is */
  makes(w, true, 10, 0, 0);
  counted(w);
  argument(w, 0, 10);
  if (w->files)
    file(w, some_file(false));
  makes(w, true, 3000, 0, 0);
  moves(w, ROUTINE_READ, (Transfer){0, 0, w->buffer[0].at, 10, {7}, 1, 0}, 7);
  if (w->files)
    file(w, some_file(true));
  drops(w, 0);
  counted(w);
  traps(w, ROUTINE_TRAP, 401, 5, 6);
  long_words(w);
  words(1, two);
}
