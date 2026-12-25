/* Programs written twice: in full, and with what a source may leave out. Both
   are of the same length and must give the same EryIR but for its spans, the
   same result or trap, the same cost and the same C, whose text holds every
   span that a trap can report. Cases that must fail mark the span between two
   `$`. */
#ifndef SPELLED_H
#define SPELLED_H
#include "backend/native/native.h"
#include "once.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
static char text[2][BYTES + 1];
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%s\n%s\n", __LINE__, #x, text[0],   \
              text[1]);                                                        \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static inline bool run(const Program *p, uint64_t fuel, uint64_t *value,
                       Error *e) {
  Run r = {.fuel = fuel};
  *value = 0;
  *e = (Error){0};
  bool ok = evaluate_run(p, &r, value, e);
  REQUIRE(r.allocations == r.releases);
  return ok;
}
/* `source` with one span between two `$`, or none. */
static inline size_t marked(const char *source, Span *at) {
  size_t n = 0;
  unsigned mark[2] = {0}, marks = 0;
  for (const char *s = source; *s; s++)
    if (*s == '$' && marks < 2)
      mark[marks++] = (unsigned)n;
    else
      text[0][n++] = *s;
  text[0][n] = 0;
  *at = (Span){mark[0], mark[1]};
  return n;
}
/* The diagnostic at check time, or the trap at run time, at the marked span. */
static inline void fails(int line, unsigned code, bool runs,
                         const char *source) {
  Span at;
  Error e = {0};
  size_t n = marked(source, &at);
  Program *p = compile((const unsigned char *)text[0], n, &e);
  bool built = p;
  if (p) {
    uint64_t value;
    run(p, FUEL, &value, &e);
    release(p);
  }
  if (built != runs || e.code != code || e.at.start != at.start ||
      e.at.end != at.end) {
    fprintf(stderr, "line %d: built %d, got E%u %u %u, want E%u %u %u\n%s\n",
            line, built, e.code, e.at.start, e.at.end, code, at.start, at.end,
            text[0]);
    exit(1);
  }
}
#define REJECTS(code, source) fails(__LINE__, code, false, source)
#define TRAPS(code, source) fails(__LINE__, code, true, source)
static inline void gives(int line, uint64_t want, const char *source) {
  Error e = {0};
  uint64_t value = 0;
  Program *p = compile((const unsigned char *)source, strlen(source), &e);
  if (!p || !run(p, FUEL, &value, &e) || value != want) {
    fprintf(stderr, "line %d: E%u %u %u, value %" PRIu64 "\n%s\n", line, e.code,
            e.at.start, e.at.end, value, source);
    exit(1);
  }
  release(p);
}
#define GIVES(want, source) gives(__LINE__, want, source)

/* Two spellings at once. Where they differ stands
   \001full\002brief\003, and the shorter one is filled with spaces. */
static size_t length;
static inline void say(const char *format, ...) {
  static char piece[8192];
  va_list args;
  va_start(args, format);
  int n = vsnprintf(piece, sizeof piece, format, args);
  va_end(args);
  REQUIRE(n >= 0 && (size_t)n < sizeof piece && length + (size_t)n < BYTES);
  for (const char *s = piece; *s;) {
    const char *bar = NULL, *end = NULL;
    if (*s == 1) {
      s++;
      bar = strchr(s, 2);
      end = strchr(s, 3);
      REQUIRE(bar && end);
    }
    if (!end) {
      text[0][length] = text[1][length] = *s++;
      length++;
      continue;
    }
    size_t full = (size_t)(bar - s), brief = (size_t)(end - bar - 1),
           most = full > brief ? full : brief;
    memset(text[0] + length, ' ', most);
    memset(text[1] + length, ' ', most);
    memcpy(text[0] + length, s, full);
    memcpy(text[1] + length, bar + 1, brief);
    length += most;
    s = end + 1;
  }
  text[0][length] = text[1][length] = 0;
}
static inline bool same_ir(const IR *a, const IR *b) {
  if (a->nf != b->nf || a->count != b->count || a->nb != b->nb ||
      a->ns != b->ns || a->nr != b->nr || a->main_id != b->main_id ||
      a->nt != b->nt || a->noperands != b->noperands ||
      memcmp(a->field_type, b->field_type, sizeof a->field_type))
    return false;
  for (unsigned k = 0; k < a->count; k++) {
    Inst x = a->ins[k], y = b->ins[k];
    if (x.op != y.op || x.type != y.type || x.n != y.n || x.elem != y.elem ||
        x.target != y.target || memcmp(x.arg, y.arg, sizeof x.arg)) {
      fprintf(stderr, "instruction %u: %u %u %u and %u %u %u\n", k, x.op,
              x.type, x.elem, y.op, y.type, y.elem);
      return false;
    }
  }
  for (unsigned k = 0; k < a->nb; k++) {
    Block x = a->blocks[k], y = b->blocks[k];
    if (x.first != y.first || x.end != y.end || x.term != y.term ||
        x.value != y.value || x.to != y.to || x.other != y.other)
      return false;
  }
  for (unsigned k = 0; k < a->nf; k++) {
    Function x = a->f[k], y = b->f[k];
    if (x.first != y.first || x.end != y.end || x.block != y.block ||
        x.block_end != y.block_end || x.slot != y.slot ||
        x.slot_end != y.slot_end || x.arity != y.arity ||
        x.returns != y.returns || x.elem != y.elem ||
        x.inferred != y.inferred || x.specialized != y.specialized)
      return false;
  }
  return !memcmp(a->slots, b->slots, a->ns) &&
         !memcmp(a->operands, b->operands, a->noperands * sizeof *a->operands);
}
static inline size_t emitted(const Program *p, char **out) {
  FILE *f = tmpfile();
  REQUIRE(f && emit_c(p, f));
  long size = ftell(f);
  REQUIRE(size > 0);
  *out = malloc((size_t)size);
  rewind(f);
  REQUIRE(*out && fread(*out, 1, (size_t)size, f) == (size_t)size);
  fclose(f);
  return (size_t)size;
}
static unsigned long pairs, trapped, scalar;
/* The smallest budget with which a program ends by itself. */
static inline uint64_t cost(const Program *p) {
  uint64_t low = 0, high = FUEL, value;
  while (high - low > 1) {
    uint64_t middle = high - low > 4096 ? low + 4096 : low + (high - low) / 2;
    Error e;
    if (run(p, middle, &value, &e) || e.code != 3)
      high = middle;
    else
      low = middle;
  }
  return high;
}
/* The two spellings of what was said mean the same. With `c` that is asked of
   the cost and of what the backends emit too. */
static inline void pair(bool c) {
  Program *p[2];
  uint64_t value[2];
  bool ok[2];
  Error e[2] = {{0}, {0}};
  for (unsigned k = 0; k < 2; k++) {
    p[k] = compile((const unsigned char *)text[k], length, &e[k]);
    if (!p[k])
      fprintf(stderr, "spelling %u: E%u %u %u %s\n", k, e[k].code,
              e[k].at.start, e[k].at.end, e[k].message);
    REQUIRE(p[k]);
    ok[k] = run(p[k], FUEL, &value[k], &e[k]);
  }
  REQUIRE(same_ir(&p[0]->ir, &p[1]->ir));
  REQUIRE(ok[0] == ok[1] && value[0] == value[1]);
  REQUIRE(e[0].code == e[1].code && e[0].at.start == e[1].at.start &&
          e[0].at.end == e[1].at.end);
  trapped += !ok[0];
  pairs++;
  if (c) {
    REQUIRE(cost(p[0]) == cost(p[1]));
    /* The checks of a whole slice and of an array's own elements never fail,
       but C has a span for each. Theirs is a token that only one spelling has.
     */
    for (unsigned k = 0; k < p[0]->ir.count; k++) {
      const Inst *i = &p[0]->ir.ins[k];
      if ((i->op == SLICE || i->op == BORROW || i->op == SET) &&
          text[0][i->at.start] != text[1][i->at.start])
        p[1]->ir.ins[k].at = i->at;
    }
    char *out[2];
    size_t size[2];
    for (unsigned k = 0; k < 2; k++)
      size[k] = emitted(p[k], &out[k]);
    REQUIRE(size[0] == size[1] && !memcmp(out[0], out[1], size[0]));
    free(out[0]);
    free(out[1]);
    /* And the same machine code, or the same refusal. */
    Object o[2];
    bool made[2];
    for (unsigned k = 0; k < 2; k++)
      made[k] = emit_once(p[k], find_target("x86_64-linux"), &o[k], &e[k]);
    REQUIRE(made[0] == made[1] && (made[0] || e[0].code == 504) &&
            e[0].code == e[1].code);
    if (made[0]) {
      REQUIRE(o[0].size == o[1].size &&
              !memcmp(o[0].bytes, o[1].bytes, o[0].size));
      free_object(&o[0]);
      free_object(&o[1]);
      scalar++;
    }
  }
  release(p[0]);
  release(p[1]);
}

/* Both spellings are refused, for the same reason. */
static inline void refused(int line, unsigned code) {
  for (unsigned k = 0; k < 2; k++) {
    Error e = {0};
    Program *p = compile((const unsigned char *)text[k], length, &e);
    if (p || e.code != code) {
      fprintf(stderr, "line %d: spelling %u: E%u, want E%u\n%s\n", line, k,
              e.code, code, text[k]);
      exit(1);
    }
  }
}
/* A slice of a whole storage, by its name alone in the short spelling. */
#define ALL "\001[..]\002\003"
#endif
