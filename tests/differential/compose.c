/* Seeded random programs whose structs own buffers. The generator keeps its own
   account of who holds what, so it knows what the compiler must refuse and
   where. An evaluator that shares no code with the compiler predicts the rest:
   values, traps, every allocation and the order of every release. It checks the
   interpreter on every program, including a host failure at each allocation,
   and writes the first valid ones out for native comparison.

   compose_generated DIR CHECKED WRITTEN */
#include "campaign.h"
#include "composed.h"
#include "erase.h"
#include "ir/internal.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* The buffers and numbers by path. The one in the middle is always u64. */
static const char *const buffer_path[KINDS][PARTS] = {
    {""}, {".data"}, {".left.data", ".right", ".more"}};
static const unsigned numbers[KINDS] = {0, 1, 2};
static const char *const number_path[KINDS][NUMBERS] = {
    {NULL}, {".tag"}, {".left.tag", ".gap"}};
static Node pool[2048];
static unsigned used, owners, names, looping, probes, type_of[OWNERS];
static unsigned scope[OWNERS], nscope;
static uint64_t held;             /* owned here, as the program is written */
static unsigned moved_at[OWNERS]; /* the last "move" of each */
static char text[32768];
static size_t length;
static uint64_t seed;
/* The refusal the program must meet with, once it has one. */
static unsigned refused, refused_at, refused_end;
static const char *element;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
void fatal(const char *what) {
  fprintf(stderr, "compose: %s\n", what);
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
/* A visible owner of one of the types that holds a value, or OWNERS. Rarely one
   that does not. */
static unsigned holder(unsigned types) {
  unsigned found[OWNERS], n = 0;
  bool wrong = !refused && !pick(300);
  for (unsigned k = 0; k < nscope; k++)
    if (types >> type_of[scope[k]] & 1 && !(held & bit(scope[k])) == wrong)
      found[n++] = scope[k];
  return n ? found[pick(n)] : OWNERS;
}
/* Any visible owner of the type, to be filled. */
static unsigned place_for(unsigned type) {
  unsigned found[OWNERS], n = 0;
  for (unsigned k = 0; k < nscope; k++)
    if (type_of[scope[k]] == type)
      found[n++] = scope[k];
  return n ? found[pick(n)] : OWNERS;
}
/* The name of an owner where it must hold a value. */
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
static unsigned declare(unsigned type) {
  scope[nscope++] = owners;
  held |= bit(owners);
  type_of[owners] = type;
  return owners++;
}
static uint64_t size(void) { return pick(CAP); }
static const char *element_of(unsigned type, unsigned part) {
  return type == PAIR && part == 1 ? "u64" : element;
}
static void buffer(Node *n, unsigned part) {
  n->size[part] = size();
  token("own", &n->at[part], &n->end[part]);
  say("(%s, %" PRIu64 ")", element_of(n->type, part), n->size[part]);
}
static void leaf(Node *n) {
  say("Leaf { tag: %" PRIu64 ", data: ", n->k);
  buffer(n, 0);
  say(" }");
}
/* Members in the order of declaration, so allocations are numbered alike. */
static void fresh(Node *n) {
  n->k = pick(100);
  if (n->type == BUFFER_)
    buffer(n, 0);
  else if (n->type == LEAF)
    leaf(n);
  else {
    say("Pair { left: ");
    leaf(n);
    say(", gap: 5u8, right: ");
    buffer(n, 1);
    say(", more: ");
    buffer(n, 2);
    say(" }");
  }
}
static Node *statements(unsigned depth, unsigned count);
/* A block with a scope of its own. */
static Node *block(unsigned depth, unsigned count) {
  unsigned mark = nscope;
  Node *n = statements(depth, count);
  while (nscope > mark)
    held &= ~bit(scope[--nscope]);
  return n;
}
static void path(const Node *n, unsigned part) {
  mention(n->x);
  say("%s", buffer_path[n->type][part]);
}
static void place(Node *n) {
  path(n, n->part);
  token("[", &n->at[0], &n->end[0]);
  n->literal = !pick(12);
  n->k = pick(n->literal ? 5 : 20);
  if (n->literal)
    say("%" PRIu64, n->k);
  else {
    say("(t + %" PRIu64 ") ", n->k);
    token("%", &n->rem, &n->rem_end);
    say(" len(o%u%s)", n->x, buffer_path[n->type][n->part]);
  }
  say("]");
}
/* A struct made of the owners there are. */
static Node *wrap(Node *n) {
  unsigned type = 1 + pick(2);
  unsigned from[PARTS] = {holder(1u << (type == PAIR ? LEAF : BUFFER_)), OWNERS,
                          type == PAIR ? holder(1u << BUFFER_) : OWNERS};
  if (from[0] == OWNERS || (type == PAIR && from[2] == OWNERS))
    return NULL;
  n->type = type;
  n->y = from[0];
  n->z = from[2];
  n->k = pick(100);
  if (type == LEAF) {
    say("let mut o%u = Leaf { data: ", owners);
    move_(n->y);
    say(", tag: %" PRIu64 " }\n", n->k);
  } else {
    say("let mut o%u = Pair { more: ", owners);
    move_(n->z);
    say(", right: ");
    buffer(n, 1);
    say(", gap: 5u8, left: ");
    move_(n->y);
    say(" }\n");
  }
  n->x = declare(type);
  return n;
}
static Node *simple(int kind) {
  bool creates = kind == MAKE_ || kind == TAKE || kind == WRAP;
  if (creates && owners == OWNERS)
    return NULL;
  Node *n = node(kind);
  if (kind == WRAP)
    return wrap(n);
  if (kind == MAKE_ || kind == RENEW) {
    n->type = pick(KINDS);
    n->x = kind == MAKE_ ? owners : place_for(n->type);
    if (n->x == OWNERS)
      return NULL;
    say(kind == MAKE_ ? "let mut o%u = " : "o%u = ", n->x);
    fresh(n);
    say("\n");
    if (kind == MAKE_)
      declare(n->type);
    held |= bit(n->x);
    return n;
  }
  if (kind == PROBE) {
    n->size[0] = (uint64_t)HEAP_CELLS - pick(60);
    say("endl(Leaf { tag: 0, data: ");
    token("own", &n->at[0], &n->end[0]);
    say("(%s, %" PRIu64 ") })\n", element, n->size[0]);
    return n;
  }
  if (kind == BOOM) {
    say("t = (t + 1) ");
    token("/", &n->at[0], &n->end[0]);
    say(" (t %% 3) %% 1000003\n");
    return n;
  }
  unsigned some = kind == REPLACE_ || kind == GIVE || kind == NUMBER ||
                          kind == READ_NUMBER || kind == RETAG
                      ? 1u << LEAF | 1u << PAIR
                  : kind == REFIT || kind == JOIN ? 1u << PAIR
                                                  : 7u;
  n->x = holder(kind == RETAG ? 1u << LEAF : some);
  if (n->x == OWNERS)
    return NULL;
  n->type = type_of[n->x];
  n->part = pick(parts[n->type]);
  n->k = pick(100);
  switch (kind) {
  case TAKE:
    n->y = n->x;
    say("let mut o%u = ", owners);
    move_(n->y);
    say("\n");
    n->x = declare(n->type);
    break;
  case PUT:
  case RETAG:
    n->y = n->x;
    n->x = pick(2) ? n->y : place_for(n->type);
    say(kind == PUT ? "o%u = " : "o%u = retag(", n->x);
    move_(n->y);
    if (kind == RETAG)
      say(", %" PRIu64 ")", n->k);
    say("\n");
    held |= bit(n->x);
    break;
  case REFIT:
    n->y = n->x;
    n->z = holder(1u << LEAF);
    if (n->z == OWNERS)
      return NULL;
    say("o%u = refit(", n->x);
    move_(n->y);
    say(", ");
    move_(n->z);
    say(")\n");
    held |= bit(n->x);
    break;
  case REPLACE_:
    mention(n->x);
    say("%s = ", buffer_path[n->type][n->part]);
    buffer(n, n->part);
    say("\n");
    break;
  case GIVE:
    /* The middle buffer has an element type of its own. */
    if (n->type == PAIR && n->part == 1)
      n->part = 2;
    n->y = holder(1u << BUFFER_);
    if (n->y == OWNERS)
      return NULL;
    /* What moves in is computed before the place is looked at. */
    {
      unsigned at = (unsigned)length;
      say("o%u", n->x);
      if (!(held & bit(n->x)))
        refuse(226, at, (unsigned)length);
    }
    say("%s = ", buffer_path[n->type][n->part]);
    move_(n->y);
    say("\n");
    break;
  case END:
    say(n->type == PAIR ? "endp(" : n->type == LEAF ? "endl(" : "end(");
    move_(n->x);
    say(")\n");
    break;
  case MEASURE:
    if (n->type != PAIR)
      return NULL;
    say("t = (t + measure(");
    move_(n->x);
    say(")) %% 1000003\n");
    break;
  case NUMBER:
    mention(n->x);
    say(".%stag = t %% 100\n", n->type == PAIR ? "left." : "");
    break;
  case READ_NUMBER:
    n->part = pick(numbers[n->type]);
    say("t = (t * 5 + cast(u64, ");
    mention(n->x);
    say("%s)) %% 1000003\n", number_path[n->type][n->part]);
    break;
  case STORE_:
    place(n);
    say(" = cast(%s, (t + 1) %% 100)\n", element_of(n->type, n->part));
    break;
  case READ:
    say("t = (t * 31 + cast(u64, ");
    place(n);
    say(")) %% 1000003\n");
    break;
  case LENGTH:
    say("t = (t * 7 + len(");
    path(n, n->part);
    say(")) %% 1000003\n");
    break;
  case SUM:
    if (n->type == PAIR && n->part == 1)
      n->part = 2;
    say("t = (t + sum(");
    path(n, n->part);
    say("[..])) %% 1000003\n");
    break;
  case MIX: {
    if (n->type == PAIR && n->part == 1)
      n->part = 0;
    /* mix(b[..c], b[c+gap..]) in either order. Rarely they overlap by one. */
    n->k = pick(5);
    n->literal = pick(2);
    bool over = !refused && !pick(80);
    n->z = over ? 0 : pick(3);
    unsigned id = names++;
    say("let c%u = %s%" PRIu64 "\nt = (t + mix(", id,
        n->literal ? "" : "t % 3 + ", n->k);
    unsigned at = (unsigned)length;
    n->y = pick(2);
    bool swapped = n->y;
    for (unsigned side = 0; side < 2; side++) {
      unsigned first = (unsigned)length;
      path(n, n->part);
      if (!side && over)
        refuse(223, at, first + 1 + (n->x > 9) + 1);
      if ((side == 0) != swapped) {
        say("[");
        token("..", &n->at[0], &n->end[0]);
        say(over ? "c%u + 1]" : "c%u]", id);
      } else {
        say("[c%u + %u", id, n->z);
        token("..", &n->at[1], &n->end[1]);
        say("]");
      }
      if (!side)
        say(", ");
    }
    say(")) %% 1000003\n");
    break;
  }
  default:
    say("t = (t + mix(");
    mention(n->x);
    say(".left.data[..], ");
    mention(n->x);
    say(".more[..])) %% 1000003\n");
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
      Node *f = node(RENEW);
      f->x = x;
      f->type = type_of[x];
      say("o%u = ", x);
      fresh(f);
      say("\n");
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
  n->size[0] = 1 + pick(4);
  unsigned id = names++;
  say("region {\nlet r%u = ", id);
  token("alloc", &n->at[0], &n->end[0]);
  say("(%" PRIu64 ")\nt = t + len(r%u)\n", n->size[0], id);
  n->body = block(depth - 1, 1 + pick(4));
  say("}\n");
  n->held = held;
  return n;
}
/* What may not be done with a struct that holds what it should. */
static void misused(void) {
  unsigned x = holder(1u << LEAF | 1u << PAIR);
  if (x == OWNERS || refused || !(held & bit(x)))
    return;
  const char *member = buffer_path[type_of[x]][type_of[x] == PAIR ? 2 : 0];
  unsigned code, at, end;
  switch (pick(4)) {
  case 0:
    say("end(move(");
    code = 229;
    break;
  case 1:
    say("if t < 5000000 {\nlet v = o%u%s[..]\nlet w = move(", x, member);
    code = 228;
    break;
  case 2:
    say("if t < 5000000 {\nlet v = o%u%s[..]\n", x, member);
    code = 228;
    member = "";
    break;
  default:
    say("end(");
    code = 213;
    break;
  }
  at = (unsigned)length;
  say("o%u", x);
  end = (unsigned)length;
  if (code == 228 && *member)
    say(")\n}\n");
  else if (code == 228)
    say(type_of[x] == LEAF
            ? " = Leaf { tag: 0, data: own(%s, 1) }\n}\n"
            : " = Pair { left: Leaf { tag: 0, data: own(%s, 1) }, gap: 0u8, "
              "right: own(u64, 1), more: own(%s, 1) }\n}\n",
        element, element);
  else
    say("%s%s\n", member, code == 229 ? "))" : ")");
  refuse(code, at, end);
}
static Node *statement(unsigned depth) {
  static const int plain[] = {
      MAKE_,    MAKE_,    RENEW,       TAKE,   PUT,    WRAP,  WRAP,  WRAP,
      REPLACE_, REPLACE_, GIVE,        GIVE,   RETAG,  REFIT, REFIT, END,
      MEASURE,  NUMBER,   READ_NUMBER, STORE_, STORE_, READ,  READ,  LENGTH,
      SUM,      MIX,      MIX,         JOIN,   JOIN,   SUM};
  if (!pick(300))
    misused();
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

static State state;
static void program(unsigned index, char *expected, size_t capacity) {
  static const char *const elements[] = {"u64", "u8", "i32", "u16"};
  seed = UINT64_C(0x9e3779b97f4a7c15) * (index + 1);
  used = owners = names = looping = probes = nscope = 0;
  held = 0;
  length = 0;
  refused = 0;
  memset(&state, 0, sizeof state);
  state.type_of = type_of;
  const char *e = element = elements[pick(4)];
  say("struct Leaf { tag: u64, data: own %s[] }\n"
      "struct Pair { left: Leaf, gap: u8, right: own u64[], more: own %s[] }\n",
      e, e);
  say("fn sum(b: %s[]) -> u64 {\nlet mut t = 0\nlet mut i = 0\n"
      "while i < len(b) {\nt = t + cast(u64, b[i])\ni = i + 1\n}\nt\n}\n",
      e);
  say("fn mix(a: mut %s[], b: mut %s[]) -> u64 {\nlet mut i = 0\n"
      "while i < len(a) && i < len(b) {\n"
      "a[i] = cast(%s, (cast(u64, a[i]) + cast(u64, b[i]) + 1) %% 100)\n"
      "b[i] = a[i]\ni = i + 1\n}\ni\n}\n",
      e, e, e);
  say("fn end(b: own %s[]) { let c = move(b) }\n", e);
  say("fn endl(l: Leaf) { let n = len(l.data) }\n"
      "fn endp(p: Pair) { let q = move(p) let n = q.gap }\n"
      "fn retag(l: Leaf, k: u64) -> Leaf {\nlet mut m = move(l)\n"
      "m.tag = (m.tag + k) %% 100\nmove(m)\n}\n"
      "fn refit(p: Pair, l: Leaf) -> Pair {\nlet mut q = move(p)\n"
      "q.left = move(l)\nmove(q)\n}\n"
      "fn measure(p: Pair) -> u64 {\n"
      "p.left.tag * 3 + cast(u64, p.gap) + sum(p.more[..])\n}\n"
      "fn main() -> u64 {\n");
  state.t = pick(100);
  say("let mut t = %" PRIu64 "\n", state.t);
  /* A call of each helper, so that no type is left open without annotations. */
  Node *body = NULL, **link = &body;
  for (unsigned type = 0; type < 9; type++) {
    Node *n = node(MAKE_);
    n->type = type % 3;
    n->x = owners;
    say("let mut o%u = ", n->x);
    fresh(n);
    say("\n");
    declare(n->type);
    *link = n;
    link = &n->next;
  }
  static const int first[] = {SUM, JOIN, RETAG, REFIT, MEASURE, END, END, END};
  for (unsigned k = 0; k < sizeof first / sizeof *first; k++) {
    unsigned was = used;
    size_t before = length;
    Node *n = NULL;
    uint64_t kept = held;
    static const unsigned wanted[] = {PAIR, PAIR,    LEAF, PAIR,
                                      PAIR, BUFFER_, LEAF, PAIR};
    for (;;) {
      n = simple(first[k]);
      if (n && (n->type == wanted[k] || refused))
        break;
      used = was;
      length = before;
      text[length] = 0;
      held = kept;
    }
    *link = n;
    link = &n->next;
  }
  *link = statements(3, 6 + pick(10));
  say("return t\n}\n");
  if (refused)
    snprintf(expected, capacity, "E%u %u %u\n", refused, refused_at,
             refused_end);
  else if (!run(&state, body))
    snprintf(expected, capacity, "E%u %u %u\n", state.code, state.at,
             state.end);
  else {
    if (!state.done)
      only(&state, 0);
    snprintf(expected, capacity, "%" PRIu64 "\n", state.t);
    if (state.live || state.allocations != state.releases)
      fatal("the evaluator lost count");
  }
}

static void save(const char *dir, unsigned index, const char *ext,
                 const char *content) {
  char name[4096];
  if ((size_t)snprintf(name, sizeof name, "%s/case%u.%s", dir, index, ext) >=
      sizeof name)
    fatal("path too long");
  FILE *f = fopen(name, "wb");
  if (!f || fputs(content, f) < 0 || fclose(f))
    fatal("cannot write case");
}
static bool same(unsigned n, const char *got, const char *want) {
  if (strcmp(got, want))
    fprintf(stderr, "case %u: got %s want %s%s", n, got, want, text);
  return !strcmp(got, want);
}
static void observe(const Program *p, unsigned fail_at, char *got,
                    size_t capacity) {
  Run r = {.fuel = FUEL, .fail_at = fail_at};
  uint64_t result = 0;
  Error e;
  bool ok = evaluate_run(p, &r, &result, &e);
  if (ok)
    snprintf(got, capacity, "%" PRIu64 "\n", result);
  else
    snprintf(got, capacity, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  if (r.allocations != r.releases)
    fatal("interpreter leaked");
  if (r.abandoned)
    fatal("a buffer outlived its owner");
  if (!fail_at && r.allocations != state.allocations)
    fatal("interpreter allocated another number of buffers");
  if (!fail_at && ok && r.order != state.order) {
    fprintf(stderr, "%s", text);
    fatal("released in another order");
  }
}
int main(int argc, char **argv) {
  if (argc != 4 && argc != 6)
    fatal("usage");
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           wanted = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned first = argc == 6 ? (unsigned)strtoul(argv[4], NULL, 10) : 0,
           units = argc == 6 ? (unsigned)strtoul(argv[5], NULL, 10) : 0;
  unsigned seen[6] = {0}, no[230] = {0}, failures = 0, written = 0;
  campaign_open(argv[1], checked, units);
  FILE *sinks[2] = {tmpfile(), tmpfile()};
  if (!sinks[0] || !sinks[1])
    fatal("cannot open sink");
  for (unsigned n = 0; n < checked; n++) {
    char expected[64], got[64];
    program(first + n, expected, sizeof expected);
    /* The program, and the same without a type in any function header. */
    static char bare[sizeof text];
    memcpy(bare, text, length + 1);
    erase(bare);
    Program *p[2];
    for (unsigned k = 0; k < 2; k++) {
      Error e;
      p[k] = compile((const unsigned char *)(k ? bare : text), length, &e);
      if (!p[k] != (refused != 0) || !p[k]) {
        snprintf(got, sizeof got, "E%u %u %u\n", e.code, e.at.start, e.at.end);
        if (!same(n, p[k] ? "accepted\n" : got, expected))
          return 1;
      }
    }
    if (refused) {
      no[refused]++;
      if (!campaign_step(n))
        return 1;
      continue;
    }
    if (!same_c(p[0], p[1], sinks[0], sinks[1])) {
      fprintf(stderr, "case %u: inference differs\n%s", n, bare);
      return 1;
    }
    release(p[1]);
    seen[state.code ? state.code - 400 : 0]++;
    observe(p[0], 0, got, sizeof got);
    if (!same(n, got, expected))
      return 1;
    /* Failing allocation k must be reported at its own source span. */
    for (unsigned k = 1; k <= state.allocations; k++, failures++) {
      char want[64];
      snprintf(want, sizeof want, "E406 %u %u\n", state.at_of[k - 1],
               state.end_of[k - 1]);
      observe(p[0], k, got, sizeof got);
      if (!same(n, got, want))
        return 1;
    }
    if (!campaign_check(p[0], n, first + n, text, expected, &state.maps) ||
        !campaign_step(n))
      return 1;
    release(p[0]);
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
  printf("checked %u: %u values, E402 %u, E403 %u, E404 %u, E405 %u, refused "
         "E213 %u, E223 %u, E226 %u, E228 %u, E229 %u; %u injected host "
         "failures\n",
         checked, seen[0], seen[2], seen[3], seen[4], seen[5], no[213], no[223],
         no[226], no[228], no[229], failures);
  /* A generator that stops reaching an outcome no longer tests it. */
  return seen[0] && seen[2] && seen[3] && seen[4] && seen[5] && no[213] &&
                 no[223] && no[226] && no[228] && no[229] && failures &&
                 written == wanted
             ? 0
             : 1;
}
