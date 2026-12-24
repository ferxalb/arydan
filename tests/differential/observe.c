/* Prints what one build of the compiler observes over deterministic hostile
   inputs, one line per case, so that two builds can be compared byte for byte.
   A line holds the diagnostic or verdict, the interpreter result or trap with
   its span, where a smaller budget ends, a digest of the EryIR with every
   resolved type and span, and one of the emitted C.

   observe SOURCE_CASES IR_CASES SEED_FILE...

   Seed files are cycled through. Each source case applies random edits to one
   seed; each IR case mutates typed fields of one seed's validated EryIR. */
#include "../ir_tables.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
enum { SEEDS = 1024, FUELS = 20000 };

static uint64_t state = 41;
static unsigned pick(unsigned n) {
  state = state * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(state >> 33) % n;
}
static void die(const char *what) {
  fprintf(stderr, "observe: %s\n", what);
  exit(1);
}
static FILE *sink;
#define PRIME UINT64_C(1099511628211)
static uint64_t mix(uint64_t h, uint64_t v) {
  return (h ^ v ^ v >> 29) * PRIME;
}
static uint64_t digest(const IR *r) {
  uint64_t h = UINT64_C(1469598103934665603);
  for (unsigned k = 0; k < r->nf; k++) {
    const Function *f = &r->f[k];
    h = mix(h, (uint64_t)f->name.start << 32 | f->name.end);
    h = mix(h, (uint64_t)f->end << 32 | f->block_end);
    h = mix(h, (uint64_t)f->slot_end << 32 | f->arity);
    h = mix(h,
            (uint64_t)f->inferred << 16 | (unsigned)f->returns << 8 | f->elem);
  }
  for (unsigned k = 0; k < r->count; k++) {
    const Inst *i = &r->ins[k];
    h = mix(h, (uint64_t)i->at.start << 32 | i->at.end);
    h = mix(h, (uint64_t)i->target << 32 | (uint32_t)i->op << 24 |
                   (uint32_t)i->type << 16 | (uint32_t)i->n << 8 | i->elem);
    if (!i->n)
      h = mix(h, i->value);
    for (unsigned a = 0; a < i->n && a < ARGS; a++)
      h = mix(h, i->arg[a]);
  }
  for (unsigned k = 0; k < r->nb; k++) {
    const Block *b = &r->blocks[k];
    h = mix(h, (uint64_t)b->at.start << 32 | b->at.end);
    h = mix(h, (uint64_t)b->end << 32 | b->term);
    h = mix(h, b->value);
    h = mix(h, (uint64_t)b->to << 32 | b->other);
  }
  for (unsigned k = 0; k < r->ns; k++)
    h = mix(h, r->slots[k]);
  return h;
}
static void behavior(const Program *p) {
  Error e = {0};
  uint64_t value = 0;
  Run run = {.fuel = FUELS};
  if (evaluate_run(p, &run, &value, &e))
    printf(" =%" PRIu64, value);
  else
    printf(" E%u %u %u", e.code, e.at.start, e.at.end);
  /* Where a smaller budget runs out shows what each step costs. */
  run = (Run){.fuel = 1 + digest(&p->ir) % 2000};
  e = (Error){0};
  evaluate_run(p, &run, &value, &e);
  printf(" F%u %u %u %016" PRIx64, e.code, e.at.start, e.at.end,
         digest(&p->ir));
  rewind(sink);
  if (!emit_c(p, sink) || fflush(sink))
    die("emit");
  long size = ftell(sink);
  rewind(sink);
  uint64_t h = UINT64_C(1469598103934665603);
  for (long i = 0; i < size; i++)
    h = (h ^ (uint64_t)getc(sink)) * UINT64_C(1099511628211);
  printf(" %ld:%016" PRIx64 "\n", size, h);
}
/* An edit that usually keeps the grammar: swap an operator or a number for
   another, or repeat or drop a whole line. */
static size_t gentle(char *s, size_t length, size_t cap) {
  static const char ops[] = "+-*/%<>";
  size_t from = pick((unsigned)length + 1);
  unsigned kind = pick(6);
  for (size_t i = from; i < length; i++) {
    if (kind < 2 && s[i] && strchr(ops, s[i]) && s[i + 1] == ' ') {
      s[i] = ops[pick(sizeof ops - 1)];
      break;
    }
    if (kind == 2 && s[i] >= '0' && s[i] <= '9') {
      s[i] = (char)('0' + pick(10));
      break;
    }
    if (kind == 3 && s[i] >= 'a' && s[i] <= 'z' && s[i + 1] == ' ') {
      s[i] = (char)('a' + pick(26));
      break;
    }
    if (kind > 3 && s[i] == '\n') {
      size_t end = i + 1;
      while (end < length && s[end] != '\n')
        end++;
      size_t line = end - i;
      if (kind == 4 && length + line < cap) {
        memmove(s + end + line, s + end, length - end + 1);
        memcpy(s + end, s + i, line);
        length += line;
      } else if (kind == 5) {
        memmove(s + i, s + end, length - end + 1);
        length -= line;
      }
      break;
    }
  }
  return length;
}
static const char *const pieces[] = {" ",
                                     "if",
                                     "else",
                                     "while",
                                     "return",
                                     "let",
                                     "mut",
                                     "true",
                                     "false",
                                     "bool",
                                     "u64",
                                     "x",
                                     "i",
                                     "a",
                                     "b",
                                     "kernel",
                                     "(",
                                     ")",
                                     "{",
                                     "}",
                                     "[",
                                     "]",
                                     "=",
                                     "==",
                                     "!",
                                     "!=",
                                     "&&",
                                     "||",
                                     "<",
                                     "<=",
                                     ">",
                                     ">=",
                                     "-",
                                     "+",
                                     "*",
                                     "/",
                                     "%",
                                     ":",
                                     ",",
                                     "..",
                                     "->",
                                     "fn",
                                     "&",
                                     ".",
                                     "0",
                                     "1",
                                     "5000",
                                     "4294967296",
                                     "18446744073709551615",
                                     "region",
                                     "alloc",
                                     "array",
                                     "len",
                                     "copy",
                                     "u64[]",
                                     "mut u64[]",
                                     "\xff",
                                     "\xc3\xa9",
                                     "\n"};

int main(int argc, char **argv) {
  if (argc < 4)
    die("usage");
  unsigned long sources = strtoul(argv[1], NULL, 10);
  unsigned long irs = strtoul(argv[2], NULL, 10);
  static char *seeds[SEEDS];
  static size_t sizes[SEEDS];
  static char s[2 * BYTES];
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
  }
  sink = tmpfile();
  if (!sink)
    die("cannot open sink");

  for (unsigned long c = 0; c < sources; c++) {
    unsigned which = (unsigned)(c % n);
    size_t length = sizes[which];
    memcpy(s, seeds[which], length + 1);
    /* The first round is the seeds themselves. */
    /* Alternate rounds edit with the grammar in mind, to reach past parsing. */
    bool careful = c / n % 2;
    for (unsigned edits = c < n ? 0 : 1 + pick(careful ? 2 : 4); edits;
         edits--) {
      if (careful) {
        length = gentle(s, length, sizeof s);
        continue;
      }
      size_t from = pick((unsigned)length + 1), drop = pick(8),
             rest = from + drop < length ? from + drop : length;
      const char *add = pieces[pick(sizeof pieces / sizeof *pieces)];
      size_t added = strlen(add);
      if (!pick(16)) /* a raw byte instead of a token */
        add = "?", added = 1;
      if (length + added >= sizeof s)
        break;
      memmove(s + from + added, s + rest, length - rest + 1);
      memcpy(s + from, add, added);
      if (*add == '?')
        s[from] = (char)pick(256);
      length = length - (rest - from) + added;
    }
    Error e = {0};
    Program *p = compile((const unsigned char *)s, length, &e);
    printf("S%lu", c);
    if (p) {
      printf(" ok %u %u %u", terms(p), entry(p).start, entry(p).end);
      behavior(p);
      release(p);
    } else
      printf(" E%u %u %u %s\n", e.code, e.at.start, e.at.end, e.message);
  }

  static Program *valid[SEEDS];
  unsigned m = 0;
  for (unsigned k = 0; k < n; k++) {
    Error e;
    Program *p = compile((const unsigned char *)seeds[k], sizes[k], &e);
    if (p)
      valid[m++] = p;
  }
  Program *q = calloc(1, sizeof *q);
  if (!m || !q)
    die("no valid seed");
  for (unsigned long c = 0; c < irs; c++) {
    const Program *p = valid[c % m];
    ir_copy(&q->ir, &p->ir);
    IR *r = &q->ir;
    for (unsigned edits = 1 + pick(3); edits; edits--) {
      Inst *i = &r->ins[pick(r->count)];
      Block *b = &r->blocks[pick(r->nb)];
      unsigned x = pick(4) ? pick(r->count + 4) : pick(70000);
      switch (pick(13)) {
      case 0:
        i->op = (unsigned char)pick(BORROW + 3);
        break;
      case 1:
        i->type = (unsigned char)pick(LOAN + 2);
        break;
      case 2:
        i->n = (unsigned char)pick(5);
        break;
      case 3:
        i->target = (uint16_t)pick(8);
        break;
      case 4:
      case 5:
        i->arg[pick(3)] = (uint16_t)x;
        break;
      case 6:
        b->to = (uint16_t)pick(r->nb + 1);
        break;
      case 7:
        b->other = (uint16_t)pick(r->nb + 1);
        break;
      case 8:
        b->value = (uint16_t)x;
        break;
      case 9:
        b->term = (unsigned char)pick(5);
        break;
      case 10:
        if (r->ns)
          r->slots[pick(r->ns)] = (unsigned char)pick(5);
        break;
      default: {
        /* Swapping instructions disturbs region order and dominance. */
        unsigned j = pick(r->count), k = pick(r->count);
        Inst t = r->ins[j];
        r->ins[j] = r->ins[k];
        r->ins[k] = t;
      }
      }
    }
    bool ok = validate(r);
    printf("I%lu %d", c, ok);
    if (ok)
      behavior(q);
    else
      putchar('\n');
  }
  ir_discard(&q->ir);
  free(q);
  for (unsigned k = 0; k < m; k++)
    release(valid[k]);
  for (unsigned k = 0; k < n; k++)
    free(seeds[k]);
  return ferror(stdout) || fclose(sink) ? 1 : 0;
}
