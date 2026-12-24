/* Hostile inputs for the typed core. Edited sources must be rejected or run;
   edited EryIR must be rejected by the validator or run and emit. Nothing here
   predicts an outcome: the sanitizers and the release count judge it.

   mutate SOURCE_CASES IR_CASES SEED_FILE... */
#include "../ir_tables.h"
#include "ir/internal.h"
#include "tables.h"
#include <stdlib.h>
#include <string.h>

enum { SEEDS = 64, FUELS = 20000 };
static uint64_t state = 97;
static unsigned pick(unsigned n) {
  state = state * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(state >> 33) % n;
}
static void die(const char *what) {
  fprintf(stderr, "mutate: %s\n", what);
  exit(1);
}
static FILE *sink;
static void behavior(const Program *p) {
  Run run = {.fuel = FUELS};
  Error e = {0};
  uint64_t value = 0;
  if (!evaluate_run(p, &run, &value, &e) && !e.code)
    die("failure without a diagnostic");
  if (run.allocations != run.releases)
    die("unreleased allocation");
  rewind(sink);
  if (!emit_c(p, sink))
    die("emission failed");
}
static const char *const pieces[] = {" ",
                                     "u8",
                                     "u16",
                                     "u32",
                                     "u64",
                                     "i8",
                                     "i16",
                                     "i32",
                                     "i64",
                                     "bool",
                                     "struct ",
                                     "enum ",
                                     "cast",
                                     "sizeof",
                                     "alignof",
                                     "array",
                                     "alloc",
                                     "own",
                                     "move(",
                                     "own(2)",
                                     "own u8[]",
                                     "own u32[]",
                                     "own(u8, 2)",
                                     ".body",
                                     ".head",
                                     ".cells",
                                     ".keys",
                                     "[..k]",
                                     "[k..]",
                                     "[k + 1..]",
                                     "move(f)",
                                     "move(t)",
                                     "f",
                                     "t",
                                     "k",
                                     "return }",
                                     "wrapping_add",
                                     "::",
                                     ".",
                                     "..",
                                     "{",
                                     "}",
                                     "(",
                                     ")",
                                     "[",
                                     "]",
                                     ",",
                                     ":",
                                     "=",
                                     "==",
                                     "<",
                                     "<<",
                                     ">>",
                                     "&",
                                     "|",
                                     "^",
                                     "~",
                                     "!",
                                     "-",
                                     "+",
                                     "*",
                                     "/",
                                     "%",
                                     "&&",
                                     "||",
                                     "0",
                                     "1",
                                     "256",
                                     "0x",
                                     "0b1",
                                     "255u8",
                                     "-128i8",
                                     "i64[]",
                                     "mut u8[]",
                                     "[..]",
                                     "A",
                                     "B",
                                     "E",
                                     "m0",
                                     "n0",
                                     "let ",
                                     "mut ",
                                     "if ",
                                     "while ",
                                     "return ",
                                     "region",
                                     "fn ",
                                     "->",
                                     "len",
                                     "copy",
                                     "v1",
                                     "18446744073709551615",
                                     "-128",
                                     "b\"",
                                     "\"",
                                     "\\x",
                                     "b\"\\x00A\"",
                                     "b\"\""};
/* The IR field edits, over every table the validator reads. */
static unsigned small(unsigned limit) {
  return pick(8) ? pick(limit + 2) : pick(70000);
}
/* Indices come from the unedited counts, which a previous edit may have
   replaced in `r`. */
static void edit(IR *r, const IR *was) {
  Inst *i = &r->ins[pick(was->count)];
  Block *b = &r->blocks[pick(was->nb)];
  Function *f = &r->f[pick(was->nf)];
  Type *t = &r->types[was->nt ? pick(was->nt) : 0];
  switch (pick(32)) {
  case 0:
    i->op = (unsigned char)pick(OPCODES + 3);
    break;
  case 1:
    i->type = (unsigned char)small(TYPE_FIRST + r->nt);
    break;
  case 2:
    i->elem = (unsigned char)(pick(4) ? small(TYPE_FIRST + r->nt)
                                      : BUFFER + pick(PRIMITIVES + 2));
    break;
  case 3:
    i->n = (unsigned char)small(MEMBERS);
    break;
  case 4:
    i->target = (uint16_t)small(FIELDS);
    break;
  case 5:
  case 6:
    i->arg[pick(3)] = (uint16_t)small(r->count);
    break;
  case 7:
    i->value = pick(2) ? pick(300) : UINT64_MAX - pick(300);
    break;
  case 8:
    i->value ^= UINT64_C(1) << pick(64);
    break;
  case 9:
    b->to = (uint16_t)small(r->nb);
    break;
  case 10:
    b->value = (uint16_t)small(r->count);
    break;
  case 11:
    b->term = (unsigned char)pick(5);
    break;
  case 12:
    if (was->ns)
      r->slots[pick(was->ns)] = (unsigned char)small(TYPE_FIRST + r->nt);
    break;
  case 13: {
    unsigned j = pick(was->count), k = pick(was->count);
    Inst swap = r->ins[j];
    r->ins[j] = r->ins[k];
    r->ins[k] = swap;
    break;
  }
  case 14:
    *(pick(2) ? &f->returns : &f->elem) =
        (unsigned char)small(TYPE_FIRST + r->nt);
    break;
  case 15:
    f->arity = small(ARGS);
    break;
  case 16:
    r->nt = small(r->nt);
    break;
  case 17:
    r->nfields = small(r->nfields);
    break;
  case 18:
    r->nvariants = small(r->nvariants);
    break;
  case 19:
    r->noperands = small(r->noperands);
    break;
  case 20:
    t->kind = (unsigned char)pick(4);
    break;
  case 21:
    t->backing = (unsigned char)small(PRIMITIVES);
    break;
  case 22:
    t->count = (uint16_t)small(MEMBERS);
    break;
  case 23:
    t->first = (uint16_t)small(FIELDS);
    break;
  case 24:
    t->symbol = (uint16_t)small(16);
    break;
  case 25:
  case 26:
    if (was->nfields)
      r->field_type[pick(was->nfields)] =
          (unsigned char)(pick(3) ? small(TYPE_FIRST + r->nt)
                                  : BUFFER + pick(PRIMITIVES + 2));
    break;
  case 27:
    if (was->nfields)
      r->field_name[pick(was->nfields)] = (uint16_t)small(16);
    break;
  case 28:
    if (was->nvariants)
      r->variant_value[pick(was->nvariants)] = pick(2) ? pick(300) : UINT64_MAX;
    break;
  case 29:
    if (was->nvariants)
      r->variant_name[pick(was->nvariants)] = (uint16_t)small(16);
    break;
  default:
    if (was->noperands)
      r->operands[pick(was->noperands)] = (uint16_t)small(r->count);
  }
}
int main(int argc, char **argv) {
  if (argc < 4)
    die("usage");
  unsigned long sources = strtoul(argv[1], NULL, 10);
  unsigned long irs = strtoul(argv[2], NULL, 10);
  static char *seeds[SEEDS];
  static size_t sizes[SEEDS];
  static char s[2 * BYTES];
  static Program *valid[SEEDS];
  unsigned n = 0;
  for (int a = 3; a < argc && n < SEEDS; a++, n++) {
    FILE *f = fopen(argv[a], "rb");
    if (!f)
      die("cannot read seed");
    size_t got = fread(s, 1, BYTES, f);
    if (ferror(f) || fclose(f))
      die("cannot read seed");
    seeds[n] = malloc(got + 1);
    if (!seeds[n])
      die("memory");
    memcpy(seeds[n], s, got);
    seeds[n][got] = 0;
    sizes[n] = got;
    Error e;
    valid[n] = compile((const unsigned char *)s, got, &e);
    if (!valid[n])
      die("a seed does not compile");
    clear_unused(&valid[n]->ir);
  }
  sink = tmpfile();
  if (!sink)
    die("cannot open sink");
  unsigned long accepted = 0;
  for (unsigned long c = 0; c < sources; c++) {
    unsigned which = (unsigned)(c % n);
    size_t length = sizes[which];
    memcpy(s, seeds[which], length + 1);
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      size_t from = pick((unsigned)length + 1), drop = pick(3) ? 0 : pick(8),
             rest = from + drop < length ? from + drop : length;
      const char *add =
          pick(4) ? pieces[pick(sizeof pieces / sizeof *pieces)] : "";
      size_t added = strlen(add);
      /* A small edit that keeps the grammar: change one character for another
         of its class. */
      if (!pick(3)) {
        size_t at = from;
        static const char digits[] = "0123456789", ops[] = "+-*/%<>&|^";
        while (at < length && !strchr(digits, s[at]) && !strchr(ops, s[at]))
          at++;
        if (at < length)
          s[at] = strchr(digits, s[at]) ? digits[pick(10)] : ops[pick(10)];
        continue;
      }
      if (length + added >= sizeof s)
        break;
      memmove(s + from + added, s + rest, length - rest + 1);
      memcpy(s + from, add, added);
      if (!pick(64) && added)
        s[from] = (char)pick(256);
      length = length - (rest - from) + added;
    }
    Error e = {0};
    Program *p = compile((const unsigned char *)s, length, &e);
    if (p) {
      accepted++;
      behavior(p);
      release(p);
    } else if (!e.code || e.at.start > e.at.end || e.at.end > length + 1)
      die("malformed diagnostic");
  }
  unsigned long verified = 0;
  Program *q = calloc(1, sizeof *q);
  if (!q)
    die("memory");
  for (unsigned long c = 0; c < irs; c++) {
    ir_copy(&q->ir, &valid[c % n]->ir);
    for (unsigned edits = 1 + (pick(4) ? 0 : pick(3)); edits; edits--)
      edit(&q->ir, &valid[c % n]->ir);
    if (validate(&q->ir)) {
      verified++;
      behavior(q);
    }
  }
  printf("source cases %lu, accepted %lu; EryIR cases %lu, accepted %lu\n",
         sources, accepted, irs, verified);
  ir_discard(&q->ir);
  free(q);
  for (unsigned k = 0; k < n; k++) {
    release(valid[k]);
    free(seeds[k]);
  }
  if (fclose(sink))
    die("sink");
  /* A mutator that never gets past the checks tests nothing behind them. */
  return (sources && !accepted) || (irs && !verified);
}
