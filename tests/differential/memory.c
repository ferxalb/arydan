/* Seeded random memory programs. The expected behavior comes from an evaluator
   that shares no code with the compiler. It checks the interpreter on every
   program, including a host failure at each allocation, and writes the first
   ones out for native comparison.

   memory_generated DIR CHECKED WRITTEN */
#include "campaign.h"
#include "erase.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

enum {
  STORE_,
  READ,
  LENGTH,
  SUM,
  VIEWS,
  LOOP,
  REGION,
  ARRAY_,
  LEAVE,
  TURN, /* turn(x[..], k) writes through a loan and lends a part on */
  PUT,  /* put(x[..], y[..], k) writes x while it reads y */
  BOOM
};
enum { CAP = 16, STORAGE = 512, ALLOCATIONS = 4096 };
/* A literal, or (t + k) % len(x). */
typedef struct {
  int mod;
  uint64_t k;
  unsigned at, end; /* the '%' */
} Index;
/* An omitted bound, a literal, or len(x) / 2. */
enum { OMITTED, LITERAL, HALF };
typedef struct {
  int kind;
  uint64_t k;
} Bound;
typedef struct Node Node;
struct Node {
  int kind;
  unsigned x, y;      /* storage acted on, and what is read or copied */
  unsigned at, end;   /* '[' or '..' or 'alloc' */
  unsigned at2, end2; /* the second '..' */
  Index index;
  Bound low, high, low2, high2;
  uint64_t k; /* value, size, count or divisor */
  Node *body, *next;
};
static Node pool[2048];
static unsigned used, storages, loops;
static unsigned scope[STORAGE], nscope; /* storage visible here */
static char text[32768];
static size_t length;
static uint64_t seed;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "memory: %s\n", what);
  exit(1);
}
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  int n = vsnprintf(text + length, sizeof text - length, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof text - length)
    fatal("source too long");
  length += (size_t)n;
}
static void token(const char *s, unsigned *at, unsigned *end) {
  *at = (unsigned)length;
  say("%s", s);
  *end = (unsigned)length;
}
static Node *node(int kind) {
  if (used == sizeof pool / sizeof *pool)
    fatal("out of nodes");
  Node *n = &pool[used++];
  memset(n, 0, sizeof *n);
  n->kind = kind;
  return n;
}
static unsigned visible(void) { return scope[pick(nscope)]; }

static void index_(Node *n, unsigned x) {
  Index *i = &n->index;
  token("[", &n->at, &n->end);
  i->mod = pick(12) != 0;
  if (i->mod) {
    i->k = pick(20);
    say("(t + %" PRIu64 ") ", i->k);
    token("%", &i->at, &i->end);
    say(" len(s%u)", x);
  } else {
    i->k = pick(10);
    say("%" PRIu64, i->k);
  }
  say("]");
}
static void bound(Bound *b, unsigned x) {
  unsigned r = pick(10);
  b->kind = r < 4 ? OMITTED : r < 7 ? HALF : LITERAL;
  if (b->kind == HALF)
    say("len(s%u) / 2", x);
  else if (b->kind == LITERAL) {
    b->k = pick(10) ? pick(2) : pick(8);
    say("%" PRIu64, b->k);
  }
}
/* name[low..high] */
static void range(Bound *low, Bound *high, unsigned *at, unsigned *end,
                  unsigned x) {
  say("s%u[", x);
  bound(low, x);
  token("..", at, end);
  bound(high, x);
  say("]");
}
static Node *statements(unsigned depth, unsigned count);
/* A declaration of new storage, followed by the statements that see it. */
static Node *scoped(unsigned depth, int kind) {
  Node *n = node(kind);
  if (storages == STORAGE)
    fatal("too much storage");
  unsigned mark = nscope;
  if (kind == REGION) {
    say("region {\n");
    n->x = storages++;
    n->k = pick(80) ? pick(12) ? 1 + pick(8) : 0 : HEAP_CELLS + 1;
    say("let mut s%u = ", n->x);
    token("alloc", &n->at, &n->end);
    say("(%" PRIu64 ")\n", n->k);
  } else {
    say("if t < 1000000007 {\n");
    n->y = visible();
    n->x = storages++;
    n->k = pick(2) ? 1 + pick(6) : 0; /* 0 asks for a copy of the source */
    say("let mut s%u = ", n->x);
    /* Only fixed arrays can be copied, and s0 is one. */
    if (n->k)
      say("array(%" PRIu64 ")\n", n->k);
    else {
      n->y = 0;
      say("copy(s0)\n");
    }
  }
  scope[nscope++] = n->x;
  n->body = statements(depth - 1, 1 + pick(4));
  nscope = mark;
  say("}\n");
  return n;
}
/* Both print their ranges in order, so the first bad range is the trap. */
static Node *lend(void) {
  Node *n = node(TURN);
  n->x = visible();
  n->y = visible();
  n->k = pick(100);
  if (n->x != n->y && pick(2)) {
    n->kind = PUT;
    say("t = (t + put(");
    range(&n->low, &n->high, &n->at, &n->end, n->x);
    say(", ");
    range(&n->low2, &n->high2, &n->at2, &n->end2, n->y);
  } else {
    say("t = (t + turn(");
    range(&n->low, &n->high, &n->at, &n->end, n->x);
  }
  say(", %" PRIu64 ")) %% 1000003\n", n->k);
  return n;
}
static Node *statement(unsigned depth) {
  if (!pick(5))
    return lend();
  unsigned r = depth ? pick(14) : pick(8);
  Node *n;
  if (r < 3) {
    n = node(STORE_);
    n->x = visible();
    n->k = pick(1000);
    say("s%u", n->x);
    index_(n, n->x);
    say(" = (t + %" PRIu64 ") %% 1000\n", n->k);
  } else if (r < 5) {
    n = node(READ);
    n->x = visible();
    say("t = (t * 31 + s%u", n->x);
    index_(n, n->x);
    say(") %% 1000003\n");
  } else if (r == 5) {
    n = node(LENGTH);
    n->x = visible();
    say("t = (t * 7 + len(s%u)) %% 1000003\n", n->x);
  } else if (r == 6) {
    n = node(SUM);
    n->x = visible();
    say("t = (t + sum(");
    range(&n->low, &n->high, &n->at, &n->end, n->x);
    say(")) %% 1000003\n");
  } else if (r == 7) {
    if (pick(8)) {
      n = node(LENGTH);
      n->x = visible();
      say("t = (t * 7 + len(s%u)) %% 1000003\n", n->x);
    } else if (pick(2)) {
      n = node(BOOM);
      n->k = pick(3);
      say("t = (t + 1) ");
      token("/", &n->at, &n->end);
      say(" (t %% 3) %% 1000003\n");
    } else {
      n = node(LEAVE);
      n->k = pick(4);
      say("if t %% 4 == %" PRIu64 " { return t }\n", n->k);
    }
  } else if (r == 8) {
    n = node(VIEWS);
    n->x = visible();
    say("if t < 1000000007 {\nlet v = ");
    range(&n->low, &n->high, &n->at, &n->end, n->x);
    say("\nlet w = v[");
    n->low2.kind = pick(3) ? OMITTED : HALF;
    if (n->low2.kind == HALF)
      say("len(v) / 2");
    token("..", &n->at2, &n->end2);
    say("]\nt = (t + sum(w) * 100 + len(v)) %% 1000003\n}\n");
  } else if (r < 11) {
    n = node(LOOP);
    unsigned id = loops++;
    n->k = pick(4);
    say("let mut k%u = 0\nwhile k%u < %" PRIu64 " {\nk%u = k%u + 1\n", id, id,
        n->k, id, id);
    unsigned mark = nscope;
    n->body = statements(depth - 1, 1 + pick(3));
    nscope = mark;
    say("}\n");
  } else
    n = scoped(depth, r < 13 ? REGION : ARRAY_);
  return n;
}
static Node *statements(unsigned depth, unsigned count) {
  Node *first = NULL, **link = &first;
  while (count--) {
    *link = statement(depth);
    link = &(*link)->next;
  }
  return first;
}

/* The evaluator. */
typedef struct {
  uint64_t cell[CAP];
  uint64_t n;
} Storage;
typedef struct {
  Storage s[STORAGE];
  uint64_t t;
  int done;
  unsigned code, at, end;
  unsigned allocations, at_of[ALLOCATIONS], end_of[ALLOCATIONS];
  Mappings maps;
} State;
static int trap(State *s, unsigned code, unsigned at, unsigned end) {
  s->code = code;
  s->at = at;
  s->end = end;
  return 0;
}
static uint64_t limit(const Bound *b, uint64_t omitted, uint64_t n) {
  return b->kind == OMITTED ? omitted : b->kind == HALF ? n / 2 : b->k;
}
static int cut(State *s, const Bound *low, const Bound *high, unsigned x_len,
               unsigned at, unsigned end, uint64_t *from, uint64_t *n) {
  uint64_t a = limit(low, 0, x_len), b = limit(high, x_len, x_len);
  if (a > b || b > x_len)
    return trap(s, 404, at, end);
  *from = a;
  *n = b - a;
  return 1;
}
static uint64_t total(const uint64_t *cell, uint64_t n) {
  uint64_t t = 0;
  for (uint64_t i = 0; i < n; i++)
    t = (t + cell[i]) % 1000003;
  return t;
}
static int at_index(State *s, const Node *n, uint64_t *out) {
  uint64_t len = s->s[n->x].n;
  if (n->index.mod) {
    if (!len)
      return trap(s, 402, n->index.at, n->index.end);
    *out = (s->t + n->index.k) % len;
  } else
    *out = n->index.k;
  return 1;
}
static int run(State *s, const Node *n) {
  for (; n && !s->done; n = n->next) {
    Storage *x = &s->s[n->x];
    uint64_t i = 0, from = 0, count = 0;
    switch (n->kind) {
    case STORE_:
      if (!at_index(s, n, &i))
        return 0;
      if (i >= x->n)
        return trap(s, 403, n->at, n->end);
      x->cell[i] = (s->t + n->k) % 1000;
      break;
    case READ:
      if (!at_index(s, n, &i))
        return 0;
      if (i >= x->n)
        return trap(s, 403, n->at, n->end);
      s->t = (s->t * 31 + x->cell[i]) % 1000003;
      break;
    case LENGTH:
      s->t = (s->t * 7 + x->n) % 1000003;
      break;
    case SUM:
      if (!cut(s, &n->low, &n->high, (unsigned)x->n, n->at, n->end, &from,
               &count))
        return 0;
      s->t = (s->t + total(x->cell + from, count)) % 1000003;
      break;
    case VIEWS: {
      uint64_t skip, rest;
      if (!cut(s, &n->low, &n->high, (unsigned)x->n, n->at, n->end, &from,
               &count))
        return 0;
      Bound end = {OMITTED, 0};
      if (!cut(s, &n->low2, &end, (unsigned)count, n->at2, n->end2, &skip,
               &rest))
        return 0;
      s->t =
          (s->t + total(x->cell + from + skip, rest) * 100 + count) % 1000003;
      break;
    }
    case LOOP:
      for (uint64_t k = 0; k < n->k && !s->done; k++)
        if (!run(s, n->body))
          return 0;
      break;
    case REGION:
      if (n->k > CAP)
        return trap(s, 405, n->at, n->end);
      map_expected(&s->maps, n->k, n->at, n->end);
      memset(x, 0, sizeof *x);
      x->n = n->k;
      if (n->k) {
        if (s->allocations == ALLOCATIONS)
          fatal("too many allocations");
        s->at_of[s->allocations] = n->at;
        s->end_of[s->allocations] = n->end;
        s->allocations++;
      }
      if (!run(s, n->body))
        return 0;
      break;
    case ARRAY_:
      if (n->k) {
        memset(x, 0, sizeof *x);
        x->n = n->k;
      } else
        *x = s->s[n->y];
      if (!run(s, n->body))
        return 0;
      break;
    case TURN:
      if (!cut(s, &n->low, &n->high, (unsigned)x->n, n->at, n->end, &from,
               &count))
        return 0;
      if (count) {
        uint64_t first = x->cell[from], sum = 0;
        for (uint64_t c = from; c < from + count; c++) {
          x->cell[c] = (x->cell[c] + n->k) % 1000;
          sum += c > from ? x->cell[c] : 0;
        }
        s->t = (s->t + first + sum) % 1000003;
      }
      break;
    case PUT: {
      const Storage *y = &s->s[n->y];
      uint64_t other, more;
      if (!cut(s, &n->low, &n->high, (unsigned)x->n, n->at, n->end, &from,
               &count) ||
          !cut(s, &n->low2, &n->high2, (unsigned)y->n, n->at2, n->end2, &other,
               &more))
        return 0;
      uint64_t both = count < more ? count : more;
      for (uint64_t c = 0; c < both; c++)
        x->cell[from + c] =
            (x->cell[from + c] + y->cell[other + c] * n->k) % 1000;
      s->t = (s->t + both) % 1000003;
      break;
    }
    case LEAVE:
      if (s->t % 4 == n->k)
        s->done = 1;
      break;
    default:
      if (!(s->t % 3))
        return trap(s, 402, n->at, n->end);
      s->t = (s->t + 1) / (s->t % 3) % 1000003;
      break;
    }
  }
  return 1;
}

static State state;
static void program(unsigned index, char *expected, size_t size) {
  seed = UINT64_C(0x9e3779b97f4a7c15) * (index + 1);
  used = storages = loops = nscope = 0;
  length = 0;
  memset(&state, 0, sizeof state);
  say("fn sum(x: u64[]) -> u64 {\nlet mut t = 0\nlet mut i = 0\n"
      "while i < len(x) {\nt = (t + x[i]) %% 1000003\ni = i + 1\n}\nt\n}\n"
      "fn bump(x: mut u64[], k: u64) -> u64 {\nlet mut i = 0\n"
      "while i < len(x) {\nx[i] = (x[i] + k) %% 1000\ni = i + 1\n}\n"
      "sum(x)\n}\n"
      "fn turn(x: mut u64[], k: u64) -> u64 {\nif len(x) == 0 { return 0 }\n"
      "let first = x[0]\nx[0] = (first + k) %% 1000\n"
      "first + bump(x[1..], k)\n}\n"
      "fn put(x: mut u64[], y: u64[], k: u64) -> u64 {\nlet mut i = 0\n"
      "while i < len(x) && i < len(y) {\nx[i] = (x[i] + y[i] * k) %% 1000\n"
      "i = i + 1\n}\ni\n}\n"
      "fn main() -> u64 {\n");
  state.t = pick(100);
  say("let mut t = %" PRIu64 "\n", state.t);
  Storage *first = &state.s[0];
  first->n = 1 + pick(5);
  say("let mut s0 = [");
  for (uint64_t i = 0; i < first->n; i++) {
    first->cell[i] = pick(1000);
    say("%s%" PRIu64, i ? ", " : "", first->cell[i]);
  }
  say("]\n");
  storages = 1;
  scope[nscope++] = 0;
  Node *body = statements(3, 3 + pick(6));
  say("return (t + sum(s0[..])) %% 1000003\n}\n");
  if (run(&state, body) && !state.done)
    state.t = (state.t + total(first->cell, first->n)) % 1000003;
  if (state.code)
    snprintf(expected, size, "E%u %u %u\n", state.code, state.at, state.end);
  else
    snprintf(expected, size, "%" PRIu64 "\n", state.t);
}

static void save(const char *dir, unsigned index, const char *ext,
                 const char *content) {
  char path[4096];
  if ((size_t)snprintf(path, sizeof path, "%s/case%u.%s", dir, index, ext) >=
      sizeof path)
    fatal("path too long");
  FILE *f = fopen(path, "wb");
  if (!f || fputs(content, f) < 0 || fclose(f))
    fatal("cannot write case");
}
static void observe(const Program *p, unsigned fail_at, char *got,
                    size_t size) {
  Run r = {.fuel = FUEL, .fail_at = fail_at};
  uint64_t result = 0;
  Error e;
  if (evaluate_run(p, &r, &result, &e))
    snprintf(got, size, "%" PRIu64 "\n", result);
  else
    snprintf(got, size, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  if (r.allocations != r.releases)
    fatal("interpreter leaked");
}
int main(int argc, char **argv) {
  if (argc != 4 && argc != 6)
    fatal("usage");
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           written = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned first = argc == 6 ? (unsigned)strtoul(argv[4], NULL, 10) : 0,
           units = argc == 6 ? (unsigned)strtoul(argv[5], NULL, 10) : 0;
  unsigned seen[6] = {0}, failures = 0;
  campaign_open(argv[1], checked, units);
  FILE *sinks[2] = {tmpfile(), tmpfile()};
  if (!sinks[0] || !sinks[1])
    fatal("cannot open sink");
  for (unsigned n = 0; n < checked; n++) {
    char expected[64], got[64];
    program(first + n, expected, sizeof expected);
    seen[state.code ? state.code - 400 : 0]++;
    Error e;
    Program *p = compile((const unsigned char *)text, length, &e);
    if (!p) {
      fprintf(stderr, "case %u: E%03u %u\n%s", n, e.code, e.at.start, text);
      return 1;
    }
    /* The same program without a type in any function header. */
    static char bare[sizeof text];
    memcpy(bare, text, length + 1);
    erase(bare);
    Program *q = compile((const unsigned char *)bare, length, &e);
    if (!q || !same_c(p, q, sinks[0], sinks[1])) {
      fprintf(stderr, "case %u: inference differs\n%s", n, bare);
      return 1;
    }
    release(q);
    observe(p, 0, got, sizeof got);
    if (strcmp(got, expected)) {
      fprintf(stderr, "case %u: interpreter %s oracle %s%s", n, got, expected,
              text);
      return 1;
    }
    /* Failing allocation k must be reported at its own source span. */
    for (unsigned k = 1; k <= state.allocations && k <= 4; k++, failures++) {
      char want[64];
      snprintf(want, sizeof want, "E406 %u %u\n", state.at_of[k - 1],
               state.end_of[k - 1]);
      observe(p, k, got, sizeof got);
      if (strcmp(got, want)) {
        fprintf(stderr, "case %u fail %u: interpreter %s oracle %s%s", n, k,
                got, want, text);
        return 1;
      }
    }
    if (!campaign_check(p, n, first + n, text, expected, &state.maps) ||
        !campaign_step(n))
      return 1;
    release(p);
    if (n < written) {
      save(argv[1], n, "ery", n % 2 ? bare : text);
      save(argv[1], n, "expected", expected);
      /* The last allocation the program reaches, for native injection. */
      char inject[80] = "0\n";
      if (state.allocations)
        snprintf(inject, sizeof inject, "%u E406 %u %u\n", state.allocations,
                 state.at_of[state.allocations - 1],
                 state.end_of[state.allocations - 1]);
      save(argv[1], n, "inject", inject);
    }
  }
  campaign_report();
  if (fclose(sinks[0]) || fclose(sinks[1]))
    fatal("cannot close sink");
  printf("checked %u: %u values, E402 %u, E403 %u, E404 %u, E405 %u; %u "
         "injected host failures\n",
         checked, seen[0], seen[2], seen[3], seen[4], seen[5], failures);
  /* A generator that stops reaching an outcome no longer tests it. */
  return seen[0] && seen[2] && seen[3] && seen[4] && seen[5] && failures ? 0
                                                                         : 1;
}
