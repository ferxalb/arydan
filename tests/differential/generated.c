/* Seeded random programs. The expected result comes from a tree evaluator that
   shares no code with the compiler. Checks the interpreter on every program and
   writes the first ones out for native comparison.

   generated DIR CHECKED WRITTEN   generate, check and write
   generated --emit SOURCE OUTPUT  write the backend's C for one source */
#include "erase.h"
#include "erydan/ery.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

enum {
  LIT,
  VAR,
  ADD_,
  SUB_,
  MUL_,
  DIV_,
  REM_,
  CALL_,
  TRUE_,
  FLAG,
  CMP,
  NOT_,
  AND_,
  OR_
};
enum { SET, SETFLAG, IF_, WHILE_, RETURN_, LATE };
typedef struct Node Node;
struct Node {
  int kind, op, var;
  uint64_t value;
  unsigned at, end; /* operator span */
  Node *a, *b;
  Node *body, *other, *next; /* statements */
};
static Node pool[4096];
static unsigned used, loops, lates;
static char text[32768];
static size_t length;
static uint64_t seed;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "generated: %s\n", what);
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
static Node *node(int kind) {
  if (used == sizeof pool / sizeof *pool)
    fatal("out of nodes");
  Node *n = &pool[used++];
  memset(n, 0, sizeof *n);
  n->kind = kind;
  return n;
}
static void operator_(Node *n, const char *s) {
  say(" ");
  n->at = (unsigned)length;
  say("%s", s);
  n->end = (unsigned)length;
  say(" ");
}

/* Printing happens during generation. Binary nodes are fully parenthesized. */
static Node *condition(unsigned depth);
static Node *number(unsigned depth) {
  unsigned r = depth ? pick(10) : pick(2);
  if (r == 0) {
    Node *n = node(LIT);
    n->value = pick(12) ? pick(9) : UINT64_MAX - pick(3);
    say("%" PRIu64, n->value);
    return n;
  }
  if (r == 1) {
    Node *n = node(VAR);
    n->var = (int)pick(4);
    say("a%d", n->var);
    return n;
  }
  if (r == 9) {
    Node *n = node(CALL_);
    say("h(");
    n->a = number(depth - 1);
    say(",");
    n->b = number(depth - 1);
    say(")");
    return n;
  }
  static const char *const ops[] = {"+", "-", "*", "/", "%"};
  unsigned op = r < 5 ? 0 : r - 4;
  Node *n = node(ADD_ + (int)op);
  say("(");
  n->a = number(depth - 1);
  operator_(n, ops[op]);
  n->b = number(depth - 1);
  say(")");
  return n;
}
static Node *condition(unsigned depth) {
  unsigned r = depth ? pick(7) : pick(2);
  if (r == 0) {
    Node *n = node(TRUE_);
    n->value = pick(2);
    say(n->value ? "true" : "false");
    return n;
  }
  if (r == 1) {
    say("f");
    return node(FLAG);
  }
  if (r == 2) {
    Node *n = node(NOT_);
    say("!");
    n->a = condition(depth - 1);
    return n;
  }
  if (r < 5) {
    Node *n = node(r == 3 ? AND_ : OR_);
    say("(");
    n->a = condition(depth - 1);
    operator_(n, r == 3 ? "&&" : "||");
    n->b = condition(depth - 1);
    say(")");
    return n;
  }
  static const char *const ops[] = {"==", "!=", "<", "<=", ">", ">="};
  Node *n = node(CMP);
  n->op = (int)pick(6);
  say("(");
  n->a = number(depth - 1);
  operator_(n, ops[n->op]);
  n->b = number(depth - 1);
  say(")");
  return n;
}
static Node *statements(unsigned depth, unsigned count);
static Node *statement(unsigned depth) {
  unsigned r = depth ? pick(12) : pick(7);
  if (r < 5) {
    Node *n = node(SET);
    n->var = (int)pick(4);
    say("a%d = ", n->var);
    n->a = number(2);
    say("\n");
    return n;
  }
  if (r < 7) {
    Node *n = node(SETFLAG);
    say("f = ");
    n->a = condition(2);
    say("\n");
    return n;
  }
  if (r < 9) {
    Node *n = node(IF_);
    say("if ");
    n->a = condition(2);
    say(" {\n");
    n->body = statements(depth - 1, 1 + pick(3));
    if (pick(2)) {
      say("} else {\n");
      n->other = statements(depth - 1, 1 + pick(3));
    }
    say("}\n");
    return n;
  }
  if (r == 9) {
    Node *n = node(WHILE_);
    unsigned id = loops++;
    n->value = pick(4); /* includes zero iterations */
    say("let mut k%u = 0\nwhile k%u < %" PRIu64 " {\nk%u = k%u + 1\n", id, id,
        n->value, id, id);
    n->body = statements(depth - 1, 1 + pick(3));
    say("}\n");
    return n;
  }
  if (r == 10) {
    Node *n = node(IF_);
    say("if ");
    n->a = condition(2);
    say(" {\nreturn ");
    n->body = node(RETURN_);
    n->body->a = number(2);
    say("\n}\n");
    return n;
  }
  /* Branch-dependent initialization of a fresh binding. */
  Node *n = node(LATE);
  unsigned id = lates++;
  n->var = (int)pick(4);
  say("let mut t%u: u64\nif ", id);
  n->a = condition(2);
  say(" { t%u = ", id);
  n->body = number(2);
  say(" } else { t%u = ", id);
  n->other = number(2);
  say(" }\na%d = t%u\n", n->var, id);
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

typedef struct {
  uint64_t a[4], returned;
  bool flag, done;
  unsigned code, at, end;
} State;
static bool trap(State *s, unsigned code, const Node *n) {
  s->code = code;
  s->at = n->at;
  s->end = n->end;
  return false;
}
/* 32-bit limbs detect a product above 64 bits without dividing. */
static bool product(uint64_t x, uint64_t y, uint64_t *out) {
  uint64_t a = x >> 32, b = x & UINT32_MAX, c = y >> 32, d = y & UINT32_MAX;
  uint64_t low = b * d, mid = a * d + (low >> 32), mid2 = b * c;
  if (a && c)
    return false;
  mid += mid2;
  if (mid < mid2 || mid >> 32)
    return false;
  *out = (mid << 32) | (low & UINT32_MAX);
  return true;
}
/* The helper h(x, y): y - x if x < y, otherwise x - y. */
static uint64_t distance(uint64_t x, uint64_t y) {
  return x < y ? y - x : x - y;
}
static bool value(State *s, const Node *n, uint64_t *out) {
  uint64_t x = 0, y = 0;
  switch (n->kind) {
  case LIT:
  case TRUE_:
    *out = n->value;
    return true;
  case VAR:
    *out = s->a[n->var];
    return true;
  case FLAG:
    *out = s->flag;
    return true;
  case NOT_:
    if (!value(s, n->a, &x))
      return false;
    *out = !x;
    return true;
  case AND_:
  case OR_:
    if (!value(s, n->a, &x))
      return false;
    if ((n->kind == AND_) != (x != 0)) {
      *out = x;
      return true;
    }
    return value(s, n->b, out);
  default:
    break;
  }
  if (!value(s, n->a, &x) || !value(s, n->b, &y))
    return false;
  switch (n->kind) {
  case ADD_:
    *out = x + y;
    return *out >= x || trap(s, 401, n);
  case SUB_:
    *out = x - y;
    return *out <= x || trap(s, 401, n);
  case MUL_:
    return product(x, y, out) || trap(s, 401, n);
  case DIV_:
    if (!y)
      return trap(s, 402, n);
    *out = x / y;
    return true;
  case REM_:
    if (!y)
      return trap(s, 402, n);
    *out = x % y;
    return true;
  case CALL_:
    *out = distance(x, y);
    return true;
  default: {
    bool results[] = {x == y, x != y, x<y, x <= y, x> y, x >= y};
    *out = results[n->op];
    return true;
  }
  }
}
static bool run(State *s, const Node *n) {
  for (; n && !s->done; n = n->next) {
    uint64_t x = 0;
    if (n->kind != WHILE_ && !value(s, n->a, &x))
      return false;
    switch (n->kind) {
    case SET:
      s->a[n->var] = x;
      break;
    case SETFLAG:
      s->flag = x != 0;
      break;
    case IF_:
      if (!run(s, x ? n->body : n->other))
        return false;
      break;
    case WHILE_:
      for (uint64_t k = 0; k < n->value && !s->done; k++)
        if (!run(s, n->body))
          return false;
      break;
    case RETURN_:
      s->returned = x;
      s->done = true;
      break;
    default:
      if (!value(s, x ? n->body : n->other, &s->a[n->var]))
        return false;
    }
  }
  return true;
}

/* Returns the trap code, or 0, and writes the native stdout expectation. */
static unsigned program(unsigned index, char *expected, size_t size) {
  seed = UINT64_C(0x9e3779b97f4a7c15) * (index + 1);
  used = loops = lates = 0;
  length = 0;
  say("fn h(x: u64, y: u64) -> u64 {\nif x < y { return y - x }\nx - y\n}\n"
      "fn main() -> u64 {\n");
  State s = {{0}, 0, false, false, 0, 0, 0};
  for (unsigned v = 0; v < 4; v++) {
    s.a[v] = pick(20);
    say("let mut a%u = %" PRIu64 "\n", v, s.a[v]);
  }
  s.flag = pick(2) != 0;
  say("let mut f = %s\n", s.flag ? "true" : "false");
  Node *body = statements(3, 3 + pick(5));
  say("return ");
  /* Mix all variables without overflow. */
  say("(a0 %% 1000) + (a1 %% 1000) * 1000 + (a2 %% 1000) * 1000000 + "
      "(a3 %% 1000) * 1000000000\n}\n");
  if (run(&s, body) && !s.done)
    s.returned = s.a[0] % 1000 + s.a[1] % 1000 * 1000 +
                 s.a[2] % 1000 * 1000000 + s.a[3] % 1000 * 1000000000;
  if (s.code)
    snprintf(expected, size, "E%u %u %u\n", s.code, s.at, s.end);
  else
    snprintf(expected, size, "%" PRIu64 "\n", s.returned);
  return s.code;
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
static int emit(const char *source, const char *out) {
  static unsigned char buf[BYTES + 1];
  FILE *in = fopen(source, "rb");
  if (!in)
    fatal("cannot read source");
  size_t n = fread(buf, 1, sizeof buf, in);
  fclose(in);
  Error e;
  Program *p = compile(buf, n, &e);
  FILE *f = p ? fopen(out, "wb") : NULL;
  bool ok = f && emit_c(p, f);
  if (f && fclose(f))
    ok = false;
  release(p);
  return ok ? 0 : 1;
}
int main(int argc, char **argv) {
  if (argc != 4)
    fatal("usage");
  if (!strcmp(argv[1], "--emit"))
    return emit(argv[2], argv[3]);
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           written = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned traps[3] = {0}, undecided = 0;
  FILE *sinks[2] = {tmpfile(), tmpfile()};
  if (!sinks[0] || !sinks[1])
    fatal("cannot open sink");
  for (unsigned n = 0; n < checked; n++) {
    char expected[64], got[64];
    unsigned code = program(n, expected, sizeof expected);
    traps[code == 0 ? 0 : code == 401 ? 1 : 2]++;
    Error e;
    Program *p = compile((const unsigned char *)text, length, &e);
    uint64_t result = 0;
    if (!p) {
      fprintf(stderr, "case %u: E%03u %u\n%s", n, e.code, e.at.start, text);
      return 1;
    }
    /* The same program without a type in any function header. A helper that
       nothing calls may leave its integer type open. */
    static char bare[sizeof text];
    memcpy(bare, text, length + 1);
    erase(bare);
    Program *q = compile((const unsigned char *)bare, length, &e);
    bool open = !q && e.code == 224;
    undecided += open;
    if (!open && (!q || !same_c(p, q, sinks[0], sinks[1]))) {
      fprintf(stderr, "case %u: inference differs\n%s", n, bare);
      return 1;
    }
    release(q);
    if (evaluate(p, &result, &e))
      snprintf(got, sizeof got, "%" PRIu64 "\n", result);
    else
      snprintf(got, sizeof got, "E%u %u %u\n", e.code, e.at.start, e.at.end);
    release(p);
    if (strcmp(got, expected)) {
      fprintf(stderr, "case %u: interpreter %s oracle %s%s", n, got, expected,
              text);
      return 1;
    }
    if (n < written) {
      save(argv[1], n, "ery", n % 2 && !open ? bare : text);
      save(argv[1], n, "expected", expected);
    }
  }
  if (fclose(sinks[0]) || fclose(sinks[1]))
    fatal("cannot close sink");
  printf(
      "checked %u: %u values, %u E401, %u E402, %u undecided without types\n",
      checked, traps[0], traps[1], traps[2], undecided);
  /* A generator that stops reaching an outcome no longer tests it. */
  return traps[0] && traps[1] && traps[2] ? 0 : 1;
}
