/* Seeded random programs that own buffers. The generator keeps its own account
   of who holds what, so it knows what the compiler must refuse and where. An
   evaluator that shares no code with the compiler predicts the rest: values,
   traps, the shared budget and every allocation. It checks the interpreter on
   every program, including a host failure at each allocation, and writes the
   first valid ones out for native comparison.

   resource_generated DIR CHECKED WRITTEN */
#include "campaign.h"
#include "erase.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

enum {
  MAKE_,  /* let mut x = own(k) */
  TAKE,   /* let mut x = move(y) */
  FRESH,  /* x = own(k) */
  PUT,    /* x = move(y), also of itself */
  GROW,   /* x = grow(move(y), k), also of itself */
  CHOOSE, /* x = choose(move(y), move(z), t) */
  END,    /* end(move(x)) */
  EAT,    /* t = t + eat(move(x), k) */
  FILL,   /* fill(x[..], k) */
  SUM,
  LENGTH,
  STORE_,
  READ,
  SHORT, /* if t % 2 == 0 && big(move(x)) */
  EITHER,
  LEAVE, /* a block that ends in a return */
  LOOP,
  REGION,
  PROBE, /* end(own(k)) for a k near the budget */
  BOOM
};
enum { CAP = 16, OWNERS = 64, ALLOCATIONS = 4096, M = 1000003 };
typedef struct Node Node;
struct Node {
  int kind;
  unsigned x, y, z, at, end;
  uint64_t k,
      held;     /* held: what is owned after a join, or on entry to a loop */
  bool literal; /* the index is k and not (t + k) % len(x) */
  unsigned rem, rem_end; /* that '%' */
  Node *body, *other, *next;
};
static Node pool[2048];
static unsigned used, owners, names, looping, probes;
static unsigned scope[OWNERS], nscope;
static uint64_t held;             /* owned here, as the program is written */
static unsigned moved_at[OWNERS]; /* the last "move" of each */
static char text[32768];
static size_t length;
static uint64_t seed;
/* The refusal the program must meet with, once it has one. */
static unsigned refused, refused_at, refused_end;
static unsigned grow_at, grow_end;
static const char *element;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "resource: %s\n", what);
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
static void refuse(unsigned code, unsigned at, unsigned end) {
  if (refused)
    return;
  refused = code;
  refused_at = at;
  refused_end = end;
}
static Node *node(int kind) {
  if (used == sizeof pool / sizeof *pool)
    fatal("out of nodes");
  Node *n = &pool[used++];
  memset(n, 0, sizeof *n);
  n->kind = kind;
  return n;
}
static uint64_t bit(unsigned x) { return UINT64_C(1) << x; }
/* A visible owner that holds a buffer, or OWNERS. Rarely one that does not. */
static unsigned holder(void) {
  unsigned found[OWNERS], n = 0;
  bool wrong = !refused && !pick(400);
  for (unsigned k = 0; k < nscope; k++)
    if (!(held & bit(scope[k])) == wrong)
      found[n++] = scope[k];
  return n ? found[pick(n)] : OWNERS;
}
/* The name of an owner where it must hold a buffer. */
static void mention(unsigned x) {
  unsigned at = (unsigned)length;
  say("o%u", x);
  if (!(held & bit(x)))
    refuse(226, at, (unsigned)length);
}
static void move_(unsigned x) {
  moved_at[x] = (unsigned)length;
  say("move(");
  mention(x);
  say(")");
  held &= ~bit(x);
}
static unsigned declare(void) {
  scope[nscope++] = owners;
  held |= bit(owners);
  return owners++;
}
static uint64_t size(void) { return pick(6) ? pick(7) : pick(CAP + 1); }
static Node *statements(unsigned depth, unsigned count);
/* A block with a scope of its own. */
static Node *block(unsigned depth, unsigned count) {
  unsigned mark = nscope;
  Node *n = statements(depth, count);
  while (nscope > mark)
    held &= ~bit(scope[--nscope]);
  return n;
}
static void place(Node *n) {
  mention(n->x);
  token("[", &n->at, &n->end);
  n->literal = !pick(12);
  n->k = pick(n->literal ? 5 : 20);
  if (n->literal)
    say("%" PRIu64, n->k);
  else {
    say("(t + %" PRIu64 ") ", n->k);
    token("%", &n->rem, &n->rem_end);
    say(" len(o%u)", n->x);
  }
  say("]");
}
static Node *simple(int kind) {
  unsigned x = kind == MAKE_ || kind == PROBE || kind == BOOM ? 0 : holder();
  if (x == OWNERS || ((kind == MAKE_ || kind == TAKE) && owners == OWNERS))
    return NULL;
  Node *n = node(kind);
  n->x = x;
  switch (kind) {
  case MAKE_:
    n->k = size();
    say("let mut o%u = ", owners);
    token("own", &n->at, &n->end);
    say("(%s, %" PRIu64 ")\n", element, n->k);
    n->x = declare();
    break;
  case TAKE:
    n->y = n->x;
    say("let mut o%u = ", owners);
    move_(n->y);
    say("\n");
    n->x = declare();
    break;
  case FRESH:
    n->x = scope[pick(nscope)];
    n->k = size();
    say("o%u = ", n->x);
    token("own", &n->at, &n->end);
    say("(%s, %" PRIu64 ")\n", element, n->k);
    held |= bit(n->x);
    break;
  case PUT:
  case GROW:
    n->y = n->x;
    n->x = pick(2) ? n->y : scope[pick(nscope)];
    n->k = size();
    say(kind == PUT ? "o%u = " : "o%u = grow(", n->x);
    move_(n->y);
    if (kind == GROW)
      say(", %" PRIu64 ")", n->k);
    say("\n");
    held |= bit(n->x);
    break;
  case CHOOSE:
    n->y = n->x;
    n->z = holder();
    /* Never the same buffer twice, except to be refused. */
    if (n->z == OWNERS || (n->z == n->y && (refused || pick(8))))
      return NULL;
    n->x = pick(2) ? n->y : scope[pick(nscope)];
    say("o%u = choose(", n->x);
    move_(n->y);
    say(", ");
    move_(n->z);
    say(", t)\n");
    held |= bit(n->x);
    break;
  case END:
    say("end(");
    move_(n->x);
    say(")\n");
    break;
  case EAT:
    n->k = pick(100);
    say("t = (t + eat(");
    move_(n->x);
    say(", %" PRIu64 ")) %% 1000003\n", n->k);
    break;
  case FILL:
    n->k = pick(100);
    say("fill(");
    mention(n->x);
    say("[..], %" PRIu64 ")\n", n->k);
    break;
  case SUM:
    say("t = (t + sum(");
    mention(n->x);
    say("[..])) %% 1000003\n");
    break;
  case LENGTH:
    say("t = (t * 7 + len(");
    mention(n->x);
    say(")) %% 1000003\n");
    break;
  case STORE_:
    place(n);
    say(" = cast(%s, (t + 1) %% 100)\n", element);
    break;
  case READ:
    say("t = (t * 31 + cast(u64, ");
    place(n);
    say(")) %% 1000003\n");
    break;
  case SHORT:
    say("if t %% 2 == 0 && big(");
    move_(n->x);
    say(") { t = t + 1 }\n");
    break;
  case PROBE:
    n->k = (uint64_t)HEAP_CELLS - pick(40);
    say("end(");
    token("own", &n->at, &n->end);
    say("(%s, %" PRIu64 "))\n", element, n->k);
    break;
  default:
    say("t = (t + 1) ");
    token("/", &n->at, &n->end);
    say(" (t %% 3) %% 1000003\n");
    break;
  }
  return n;
}
static Node *branches(unsigned depth, int kind) {
  Node *n = node(kind);
  uint64_t before = held;
  n->k = pick(3);
  say("if t %% 3 == %" PRIu64 " {\n", n->k);
  n->body = block(depth - 1, 1 + pick(3));
  if (kind == LEAVE) {
    say("return t\n}\n");
    held = before;
    return n;
  }
  uint64_t first = held;
  held = before;
  if (pick(3)) {
    say("} else {\n");
    n->other = block(depth - 1, 1 + pick(3));
  }
  say("}\n");
  n->held = held &= first;
  return n;
}
static Node *repeated(unsigned depth) {
  Node *n = node(LOOP);
  unsigned id = names++;
  n->k = pick(4);
  n->held = held;
  say("let mut k%u = 0\nwhile k%u < %" PRIu64 " {\nk%u = k%u + 1\n", id, id,
      n->k, id, id);
  looping++;
  n->body = block(depth - 1, 1 + pick(3));
  Node **link = &n->body;
  while (*link)
    link = &(*link)->next;
  /* What the body gave away has to be there for the next time round. */
  for (unsigned x = 0; x < owners; x++)
    if (n->held & ~held & bit(x) && (refused || pick(12))) {
      Node *f = node(FRESH);
      f->x = x;
      f->k = pick(5);
      say("o%u = ", x);
      token("own", &f->at, &f->end);
      say("(%s, %" PRIu64 ")\n", element, f->k);
      held |= bit(x);
      *link = f;
      link = &f->next;
    }
  for (unsigned x = 0; x < owners; x++)
    if (n->held & ~held & bit(x))
      refuse(226, moved_at[x], moved_at[x] + 4);
  looping--;
  say("}\n");
  held = n->held;
  return n;
}
static Node *regional(unsigned depth) {
  Node *n = node(REGION);
  n->k = pick(4);
  unsigned id = names++;
  say("region {\nlet r%u = ", id);
  token("alloc", &n->at, &n->end);
  say("(%" PRIu64 ")\nt = t + len(r%u)\n", n->k, id);
  n->body = block(depth - 1, 1 + pick(4));
  say("}\n");
  n->held = held;
  return n;
}
/* A buffer that a slice still reads may not leave. */
static void observed(void) {
  unsigned x = holder();
  if (x == OWNERS || refused)
    return;
  say("if t < 5000000 {\nlet v = ");
  mention(x);
  say("[..]\n");
  unsigned at = (unsigned)length;
  if (pick(2)) {
    say("end(move(");
    at = (unsigned)length;
    say("o%u", x);
    refuse(228, at, (unsigned)length);
    say("))\n");
  } else {
    say("o%u", x);
    refuse(228, at, (unsigned)length);
    say(" = own(%s, 1)\n", element);
  }
  say("}\n");
}
static Node *statement(unsigned depth) {
  static const int plain[] = {MAKE_,  MAKE_,  TAKE, FRESH, PUT,   GROW, CHOOSE,
                              END,    EAT,    FILL, FILL,  SUM,   SUM,  LENGTH,
                              STORE_, STORE_, READ, READ,  SHORT, GROW, CHOOSE};
  if (!pick(600))
    observed();
  if (!looping && !probes && !pick(40)) {
    probes++;
    return simple(PROBE);
  }
  if (!pick(60))
    return simple(BOOM);
  if (depth && !pick(3)) {
    unsigned r = pick(8);
    return r < 3    ? branches(depth, EITHER)
           : r == 3 ? branches(depth, LEAVE)
           : r < 6  ? repeated(depth)
                    : regional(depth);
  }
  return simple(plain[pick(sizeof plain / sizeof *plain)]);
}
static Node *statements(unsigned depth, unsigned count) {
  Node *first = NULL, **link = &first;
  while (count--) {
    *link = statement(depth);
    if (*link)
      link = &(*link)->next;
  }
  return first;
}

/* The evaluator. A buffer is a value that one owner has at a time. */
typedef struct {
  uint64_t cell[CAP], n;
} Buffer;
typedef struct {
  Buffer o[OWNERS];
  uint64_t held, live, t;
  bool done;
  unsigned code, at, end;
  unsigned allocations, at_of[ALLOCATIONS], end_of[ALLOCATIONS];
  Mappings maps;
} State;
static State state;
static bool trap(State *s, unsigned code, unsigned at, unsigned end) {
  s->code = code;
  s->at = at;
  s->end = end;
  return false;
}
static bool allocate(State *s, uint64_t n, unsigned at, unsigned end) {
  if (s->live + n > HEAP_CELLS)
    return trap(s, 405, at, end);
  s->live += n;
  map_expected(&s->maps, n, at, end);
  if (n) {
    if (s->allocations == ALLOCATIONS)
      fatal("too many allocations");
    s->at_of[s->allocations] = at;
    s->end_of[s->allocations++] = end;
  }
  return true;
}
static void discard(State *s, unsigned x) {
  if (s->held & bit(x))
    s->live -= s->o[x].n;
  s->held &= ~bit(x);
}
static Buffer give(State *s, unsigned x) {
  if (!(s->held & bit(x)))
    fatal("the generator lost count");
  s->held &= ~bit(x);
  return s->o[x];
}
static void hold(State *s, unsigned x, Buffer b) {
  discard(s, x);
  s->o[x] = b;
  s->held |= bit(x);
}
static uint64_t total(const Buffer *b) {
  uint64_t t = 0;
  for (uint64_t i = 0; i < b->n; i++)
    t += b->cell[i];
  return t;
}
/* Ends a scope or a path: only these are still owned. */
static void only(State *s, uint64_t keep) {
  for (unsigned x = 0; x < OWNERS; x++)
    if (!(keep & bit(x)))
      discard(s, x);
}
static bool position(State *s, const Node *n, uint64_t *out) {
  uint64_t count = s->o[n->x].n;
  if (!n->literal && !count)
    return trap(s, 402, n->rem, n->rem_end);
  *out = n->literal ? n->k : (s->t + n->k) % count;
  return *out < count || trap(s, 403, n->at, n->end);
}
static bool run(State *s, const Node *n) {
  for (; n && !s->done; n = n->next) {
    Buffer *x = &s->o[n->x], b = {{0}, 0};
    uint64_t i = 0;
    switch (n->kind) {
    case MAKE_:
    case FRESH:
      if (!allocate(s, n->k, n->at, n->end))
        return false;
      b.n = n->k;
      hold(s, n->x, b);
      break;
    case TAKE:
    case PUT:
      hold(s, n->x, give(s, n->y));
      break;
    case GROW: {
      Buffer old = give(s, n->y);
      if (!allocate(s, n->k, grow_at, grow_end))
        return false;
      b.n = n->k;
      for (; i < b.n && i < old.n; i++)
        b.cell[i] = old.cell[i];
      s->live -= old.n;
      hold(s, n->x, b);
      break;
    }
    case CHOOSE: {
      Buffer y = give(s, n->y), z = give(s, n->z);
      s->live -= s->t % 2 ? y.n : z.n;
      hold(s, n->x, s->t % 2 ? z : y);
      break;
    }
    case END:
      discard(s, n->x);
      break;
    case EAT:
      s->t = (s->t + total(x) + n->k) % M;
      discard(s, n->x);
      break;
    case FILL:
      for (; i < x->n && i != 5; i++)
        x->cell[i] = (x->cell[i] + n->k + i) % 100;
      break;
    case SUM:
      s->t = (s->t + total(x)) % M;
      break;
    case LENGTH:
      s->t = (s->t * 7 + x->n) % M;
      break;
    case STORE_:
      if (!position(s, n, &i))
        return false;
      x->cell[i] = (s->t + 1) % 100;
      break;
    case READ:
      if (!position(s, n, &i))
        return false;
      s->t = (s->t * 31 + x->cell[i]) % M;
      break;
    case SHORT:
      s->t += s->t % 2 == 0 && x->n > 3;
      discard(s, n->x);
      break;
    case EITHER:
      if (!run(s, s->t % 3 == n->k ? n->body : n->other))
        return false;
      if (!s->done)
        only(s, n->held);
      break;
    case LEAVE:
      if (s->t % 3 != n->k)
        break;
      if (!run(s, n->body))
        return false;
      s->done = true;
      break;
    case LOOP:
      for (; i < n->k && !s->done; i++) {
        if (!run(s, n->body))
          return false;
        if (!s->done)
          only(s, n->held);
      }
      break;
    case REGION:
      if (!allocate(s, n->k, n->at, n->end))
        return false;
      s->t += n->k;
      if (!run(s, n->body))
        return false;
      if (!s->done)
        only(s, n->held);
      s->live -= n->k;
      break;
    case PROBE:
      if (!allocate(s, n->k, n->at, n->end))
        return false;
      s->live -= n->k;
      break;
    default:
      if (!(s->t % 3))
        return trap(s, 402, n->at, n->end);
      s->t = (s->t + 1) / (s->t % 3) % M;
      break;
    }
  }
  return true;
}

static void program(unsigned index, char *expected, size_t capacity) {
  static const char *const elements[] = {"u64", "u8", "i32", "u16"};
  seed = UINT64_C(0x9e3779b97f4a7c15) * (index + 1);
  used = owners = names = looping = probes = nscope = 0;
  held = 0;
  length = 0;
  refused = 0;
  memset(&state, 0, sizeof state);
  const char *e = element = elements[pick(4)];
  say("fn sum(b: %s[]) -> u64 {\nlet mut t = 0\nlet mut i = 0\n"
      "while i < len(b) {\nt = t + cast(u64, b[i])\ni = i + 1\n}\nt\n}\n",
      e);
  /* Leaves early, from inside a loop, after five elements. */
  say("fn fill(b: mut %s[], k: u64) {\nlet mut i = 0\nwhile i < len(b) {\n"
      "if i == 5 { return }\n"
      "b[i] = cast(%s, (cast(u64, b[i]) + k + i) %% 100)\ni = i + 1\n}\n}\n",
      e, e);
  say("fn end(b: own %s[]) { let c = move(b) }\n", e);
  say("fn eat(b: own %s[], k: u64) -> u64 {\nlet t = sum(b[..]) + k\n"
      "end(move(b))\nt\n}\n",
      e);
  say("fn grow(b: own %s[], n: u64) -> own %s[] {\nlet mut c = ", e, e);
  token("own", &grow_at, &grow_end);
  say("(%s, n)\nlet mut i = 0\nwhile i < n && i < len(b) {\nc[i] = b[i]\n"
      "i = i + 1\n}\nlet old = move(b)\nmove(c)\n}\n",
      e);
  say("fn choose(a: own %s[], b: own %s[], k: u64) -> own %s[] {\n"
      "if k %% 2 == 0 { return move(a) }\nlet c = move(a)\nmove(b)\n}\n",
      e, e, e);
  say("fn big(b: own %s[]) -> bool {\nlet c = move(b)\nlen(c) > 3\n}\n", e);
  say("fn main() -> u64 {\n");
  state.t = pick(100);
  say("let mut t = %" PRIu64 "\n", state.t);
  /* Every helper is used once, so that no type is left open without the
     annotations. */
  static const int first[] = {MAKE_, FILL, SUM,    MAKE_, GROW,
                              MAKE_, END,  CHOOSE, MAKE_, EAT};
  Node *body = NULL, **link = &body;
  for (unsigned k = 0; k < sizeof first / sizeof *first; k++) {
    Node *n;
    while (!(n = simple(first[k])))
      ;
    *link = n;
    link = &n->next;
  }
  *link = simple(SHORT);
  if (!*link)
    fatal("no buffer left to start with");
  (*link)->next = statements(3, 5 + pick(10));
  say("return t\n}\n");
  if (refused)
    snprintf(expected, capacity, "E%u %u %u\n", refused, refused_at,
             refused_end);
  else if (!run(&state, body))
    snprintf(expected, capacity, "E%u %u %u\n", state.code, state.at,
             state.end);
  else
    snprintf(expected, capacity, "%" PRIu64 "\n", state.t);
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
                    size_t capacity) {
  Run r = {.fuel = FUEL, .fail_at = fail_at};
  uint64_t result = 0;
  Error e;
  if (evaluate_run(p, &r, &result, &e))
    snprintf(got, capacity, "%" PRIu64 "\n", result);
  else
    snprintf(got, capacity, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  if (r.allocations != r.releases)
    fatal("interpreter leaked");
  if (r.abandoned)
    fatal("a buffer outlived its owner");
  if (!fail_at && !refused && r.allocations != state.allocations)
    fatal("interpreter allocated another number of buffers");
}
static bool same(unsigned n, const char *got, const char *want) {
  if (strcmp(got, want))
    fprintf(stderr, "case %u: got %s want %s%s", n, got, want, text);
  return !strcmp(got, want);
}
int main(int argc, char **argv) {
  if (argc != 4 && argc != 6)
    fatal("usage");
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           wanted = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned first = argc == 6 ? (unsigned)strtoul(argv[4], NULL, 10) : 0,
           units = argc == 6 ? (unsigned)strtoul(argv[5], NULL, 10) : 0;
  unsigned seen[6] = {0}, failures = 0, written = 0, moved = 0, busy = 0;
  campaign_open(argv[1], checked, units);
  FILE *sinks[2] = {tmpfile(), tmpfile()};
  if (!sinks[0] || !sinks[1])
    fatal("cannot open sink");
  for (unsigned n = 0; n < checked; n++) {
    char expected[64], got[64];
    program(first + n, expected, sizeof expected);
    Error e;
    Program *p = compile((const unsigned char *)text, length, &e);
    if (!p) {
      snprintf(got, sizeof got, "E%u %u %u\n", e.code, e.at.start, e.at.end);
      if (!same(n, got, expected))
        return 1;
    } else if (refused)
      return !same(n, "accepted\n", expected);
    /* The same program without a type in any function header. */
    static char bare[sizeof text];
    memcpy(bare, text, length + 1);
    erase(bare);
    Program *q = compile((const unsigned char *)bare, length, &e);
    if (refused) {
      moved += refused == 226;
      busy += refused == 228;
      if (!campaign_step(n))
        return 1;
      snprintf(got, sizeof got, "E%u %u %u\n", e.code, e.at.start, e.at.end);
      if (q || !same(n, got, expected))
        return 1;
      continue;
    }
    if (!q || !same_c(p, q, sinks[0], sinks[1])) {
      fprintf(stderr, "case %u: inference differs\n%s", n, bare);
      return 1;
    }
    release(q);
    seen[state.code ? state.code - 400 : 0]++;
    observe(p, 0, got, sizeof got);
    if (!same(n, got, expected))
      return 1;
    /* Failing allocation k must be reported at its own source span. */
    for (unsigned k = 1; k <= state.allocations; k++, failures++) {
      char want[64];
      snprintf(want, sizeof want, "E406 %u %u\n", state.at_of[k - 1],
               state.end_of[k - 1]);
      observe(p, k, got, sizeof got);
      if (!same(n, got, want))
        return 1;
    }
    if (!campaign_check(p, n, first + n, text, expected, &state.maps) ||
        !campaign_step(n))
      return 1;
    release(p);
    if (written < wanted) {
      save(argv[1], written, "ery", n % 2 ? bare : text);
      save(argv[1], written, "expected", expected);
      /* An allocation the program reaches, for native injection. */
      unsigned k = pick(state.allocations + 1);
      char inject[80] = "0\n";
      if (k)
        snprintf(inject, sizeof inject, "%u E406 %u %u\n", k,
                 state.at_of[k - 1], state.end_of[k - 1]);
      save(argv[1], written++, "inject", inject);
    }
  }
  campaign_report();
  if (fclose(sinks[0]) || fclose(sinks[1]))
    fatal("cannot close sink");
  printf("checked %u: %u values, E402 %u, E403 %u, E405 %u, refused E226 %u, "
         "E228 %u; %u injected host failures\n",
         checked, seen[0], seen[2], seen[3], seen[5], moved, busy, failures);
  /* A generator that stops reaching an outcome no longer tests it. */
  return seen[0] && seen[2] && seen[3] && seen[5] && moved && busy &&
                 failures && written == wanted
             ? 0
             : 1;
}
