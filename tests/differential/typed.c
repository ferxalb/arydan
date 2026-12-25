/* Seeded random typed programs from typed_program.c: the interpreter, and
   native code where it runs, against the evaluator in typed_run.c.

   typed DIR CHECKED WRITTEN   check CHECKED programs, write the first WRITTEN
   typed DIR CHECKED WRITTEN FIRST UNITS   a part of a campaign
   typed DIR exhaustive        check and write the sweeps of 8-bit operands
                               that do not trap */
#include "typed.h"
#include "campaign.h"
#include "erase.h"
void save(const char *dir, unsigned n, const char *suffix, const char *data) {
  char path[1024];
  snprintf(path, sizeof path, "%s/case%u.%s", dir, n, suffix);
  FILE *f = fopen(path, "wb");
  if (!f || fputs(data, f) < 0 || fclose(f))
    fatal("cannot write");
}
/* Whatever headers are left out, the program must compile to the same C or be
   refused because its uses do not decide a type. */
static unsigned inferred, undecided;
static bool same_without_types(const Program *p, uint64_t keep, FILE *x,
                               FILE *y) {
  static char bare[SOURCE];
  memcpy(bare, written_text, length + 1);
  erase_some(bare, keep);
  Error e;
  Program *q = compile((const unsigned char *)bare, length, &e);
  if (!q) {
    undecided++;
    return e.code == 224;
  }
  inferred++;
  bool same = same_c(p, q, x, y);
  release(q);
  return same;
}
int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[2], "exhaustive")) {
    exhaustive(argv[1]);
    return 0;
  }
  if (argc != 4 && argc != 6)
    fatal("usage");
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           written = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned first = argc == 6 ? (unsigned)strtoul(argv[4], NULL, 10) : 0,
           units = argc == 6 ? (unsigned)strtoul(argv[5], NULL, 10) : 0;
  campaign_open(argv[1], checked, units);
  unsigned seen[10] = {0}, empty = 0;
  FILE *x = tmpfile(), *y = tmpfile();
  if (!x || !y)
    fatal("cannot open a temporary file");
  for (unsigned n = 0; n < checked; n++) {
    char want[64], got[64];
    program(first + n);
    expect(want, sizeof want);
    seen[state.code ? state.code - 400 : 0]++;
    empty += state.empty;
    if (safe && state.code) {
      fprintf(stderr, "case %u: safe program traps, %s%s", n, want,
              written_text);
      return 1;
    }
    Error e = {0};
    Program *p = compile((const unsigned char *)written_text, length, &e);
    if (!p) {
      fprintf(stderr, "case %u: E%03u %u %s\n%s", n, e.code, e.at.start,
              e.message, written_text);
      return 1;
    }
    uint64_t value = 0, mask = n * UINT64_C(0x9e3779b97f4a7c15);
    if (evaluate(p, &value, &e))
      snprintf(got, sizeof got, "%" PRIu64 "\n", value);
    else
      snprintf(got, sizeof got, "E%03u %u %u\n", e.code, e.at.start, e.at.end);
    if (!same_without_types(p, 0, x, y) || !same_without_types(p, mask, x, y)) {
      fprintf(stderr, "case %u: differs without its types\n%s", n,
              written_text);
      return 1;
    }
    if (strcmp(got, want)) {
      fprintf(stderr, "case %u: interpreter %s oracle %s%s", n, got, want,
              written_text);
      return 1;
    }
    if (!campaign_check(p, n, first + n, written_text, want, &state.maps) ||
        !campaign_step(n))
      return 1;
    release(p);
    if (n < written) {
      save(argv[1], n, "ery", written_text);
      save(argv[1], n, "expected", want);
    }
  }
  printf("checked %u: %u values, E401 %u, E402 %u, E403 %u, E404 %u, E407 %u, "
         "E408 %u, E409 %u, empty slice reads %u\n",
         checked, seen[0], seen[1], seen[2], seen[3], seen[4], seen[7], seen[8],
         seen[9], empty);
  campaign_report();
  printf("without types: %u equal, %u undecided\n", inferred, undecided);
  /* A generator that stops reaching an outcome no longer tests it. A small part
     of a campaign need not reach the rarest. */
  if (argc == 6 && checked < 2000)
    return 0;
  if (checked && (!inferred || !undecided))
    return 1;
  if (!empty)
    return 1;
  for (unsigned i = 0; i < 10; i++)
    if (i != 5 && i != 6 && !seen[i])
      return 1;
  return 0;
}
