/* Seeded random typed programs: every integer width, booleans, an enum, nested
   structs by value, typed arrays, region buffers, slices and calls. The
   expected value or trap comes from a tree evaluator whose integer arithmetic
   is wide.h, which shares no method with the compiler.

   typed DIR CHECKED WRITTEN   check CHECKED programs, write the first WRITTEN
   typed DIR exhaustive        check and write the sweeps of 8-bit operands
                               that do not trap */
#include "erase.h"
#include "erydan/ery.h"
#include "wide.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

/* Types: the eight integer kinds, then bool, one enum and two structs. */
enum { BOOL_ = 8, ENUM_ = 9, S0 = 10, S1 = 11, TYPES_ = 12, ARRAY_ = 16 };
enum { MAXF = 4, LEAVES = 8, VARS = 64, HELPERS = 3, LENGTH_ = 5 };

typedef enum {
  E_LIT,
  E_VAR,
  E_BIN,
  E_UN,
  E_NOT,
  E_AND,
  E_OR,
  E_CAST,
  E_TOENUM,
  E_FIELD,
  E_ELEM,
  E_LEN,
  E_SUM,
  E_CALL,
  E_MAKE,
  S_LET,
  S_STORE_FIELD,
  S_STORE_ELEM,
  S_IF,
  S_WHILE,
  S_ARRAY,
  S_ALLOC,
  S_COPY,
  S_LEND,
  S_SLICE,
  S_RETURN,
  S_REGION
} Shape;

typedef struct Node Node;
struct Node {
  Shape shape;
  Operation op;
  unsigned type, from, at, end;
  int var, other_var, member, inner;
  uint64_t value, high;
  Node *a, *b, *arg[MAXF + 1];
  Node *body, *other, *next;
  unsigned n;
};
typedef struct {
  unsigned type; /* ARRAY_ + element for owners and slices */
  unsigned len;
  bool mut, slice, buffer;
  char name[12];
} Var;
typedef struct {
  unsigned returns, nparams, params[MAXF];
  unsigned nvars;
  Var vars[VARS];
  Node *body, *tail;
} Func;
typedef struct {
  unsigned count, type[MAXF];
} Record;

static Node pool[1 << 14];
static unsigned used, serial, budget;
static char text[1 << 16];
static size_t length;
static uint64_t seed;
static Record records[2];
static unsigned backing, nvariants;
static uint64_t variants[4];
static Func funcs[HELPERS + 1];
static unsigned nfuncs, sum_kind;
static Func *cur;
/* Every other program cannot trap, so its whole result is compared. */
static bool safe;
static unsigned visible[VARS], nvisible;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "typed: %s\n", what);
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
static Node *node(Shape shape, unsigned type) {
  if (used == sizeof pool / sizeof *pool)
    fatal("out of nodes");
  Node *n = &pool[used++];
  memset(n, 0, sizeof *n);
  n->shape = shape;
  n->type = type;
  return n;
}
static void mark(Node *n, const char *token) {
  n->at = (unsigned)length;
  say("%s", token);
  n->end = (unsigned)length;
}
static const char *type_name(unsigned type) {
  static const char *const names[] = {"bool", "E", "A", "B"};
  return type < KINDS ? kinds[type].name : names[type - BOOL_];
}
static unsigned scalar_type(void) {
  unsigned r = pick(11);
  return r < KINDS ? r : r == 8 ? BOOL_ : r == 9 ? ENUM_ : pick(KINDS);
}
static unsigned any_type(void) {
  return pick(5) ? scalar_type() : S0 + pick(2);
}
static unsigned leaves(unsigned type) {
  if (type < S0)
    return 1;
  const Record *r = &records[type - S0];
  unsigned n = 0;
  for (unsigned i = 0; i < r->count; i++)
    n += leaves(r->type[i]);
  return n;
}
static unsigned leaf_offset(unsigned type, unsigned member) {
  unsigned n = 0;
  for (unsigned i = 0; i < member; i++)
    n += leaves(records[type - S0].type[i]);
  return n;
}
/* Declares a binding in the current function and makes it visible. */
static int bind(unsigned type, bool mut) {
  if (cur->nvars == VARS || nvisible == VARS)
    fatal("out of variables");
  Var *v = &cur->vars[cur->nvars];
  memset(v, 0, sizeof *v);
  v->type = type;
  v->mut = mut;
  snprintf(v->name, sizeof v->name, "v%u", serial++);
  visible[nvisible++] = cur->nvars;
  return (int)cur->nvars++;
}
static int find_var(unsigned type, bool need_mut) {
  unsigned found[VARS], n = 0;
  for (unsigned i = 0; i < nvisible; i++) {
    const Var *v = &cur->vars[visible[i]];
    if (v->type == type && (!need_mut || v->mut))
      found[n++] = visible[i];
  }
  return n ? (int)found[pick(n)] : -1;
}
static int find_array(int element, bool need_mut) {
  unsigned found[VARS], n = 0;
  for (unsigned i = 0; i < nvisible; i++) {
    const Var *v = &cur->vars[visible[i]];
    if (v->type >= ARRAY_ &&
        (element < 0 || v->type == ARRAY_ + (unsigned)element) &&
        (!need_mut || (v->mut && !v->slice)))
      found[n++] = visible[i];
  }
  return n ? (int)found[pick(n)] : -1;
}

static Node *expression(unsigned type, unsigned depth);

/* Mostly small values, sometimes the edges of the type. */
static Node *literal(unsigned type) {
  Node *n = node(E_LIT, type);
  if (type == BOOL_) {
    n->value = pick(2);
    say(n->value ? "true" : "false");
    return n;
  }
  if (type == ENUM_) {
    unsigned v = pick(nvariants);
    n->value = variants[v];
    say("E::n%u", v);
    return n;
  }
  const Kind *k = &kinds[type];
  uint64_t top = k->bits == 64 ? UINT64_MAX : (UINT64_C(1) << k->bits) - 1;
  uint64_t max = k->sign ? top >> 1 : top;
  unsigned r = pick(24);
  uint64_t magnitude = r < 18    ? pick(4)
                       : r < 21  ? pick(100)
                       : r == 21 ? max
                       : r == 22 ? max - pick(3)
                                 : max / 2 + 1;
  bool negative = k->sign && !pick(4) && magnitude;
  if (k->sign && !pick(40)) {
    negative = true;
    magnitude = max + 1;
  }
  n->value = negative ? ~magnitude + 1 : magnitude;
  if (type == U64K && !pick(3))
    say("%" PRIu64, magnitude);
  else if (!pick(8))
    say("%s0x%" PRIx64 "%s", negative ? "-" : "", magnitude, k->name);
  else
    say("%s%" PRIu64 "%s", negative ? "-" : "", magnitude, k->name);
  return n;
}
static Node *variable(int var) {
  Node *n = node(E_VAR, cur->vars[var].type);
  n->var = var;
  say("%s", cur->vars[var].name);
  return n;
}
/* A member of a visible struct that has the wanted type, if any. */
static Node *member(unsigned type) {
  unsigned start = pick(2);
  for (unsigned s = 0; s < 2; s++) {
    unsigned st = S0 + (start + s) % 2;
    int var = find_var(st, false);
    if (var < 0)
      continue;
    const Record *r = &records[st - S0];
    for (unsigned i = 0; i < r->count; i++) {
      if (r->type[i] == type) {
        Node *n = node(E_FIELD, type);
        n->a = variable(var);
        n->member = (int)i;
        n->inner = -1;
        say(".m%u", i);
        return n;
      }
      if (r->type[i] == S0)
        for (unsigned j = 0; j < records[0].count; j++)
          if (records[0].type[j] == type) {
            Node *n = node(E_FIELD, type);
            n->a = variable(var);
            n->member = (int)i;
            n->inner = (int)j;
            say(".m%u.m%u", i, j);
            return n;
          }
    }
  }
  return NULL;
}
static Node *index_expression(unsigned len) {
  unsigned r = safe ? pick(39) : pick(40);
  if (r < 30 && len) {
    Node *n = node(E_LIT, U64K);
    n->value = pick(len);
    say("%" PRIu64, n->value);
    return n;
  }
  if (r < 39 && len) {
    Node *n = node(E_BIN, U64K);
    n->op = W_REM;
    n->from = U64K;
    say("(");
    n->a = expression(U64K, 1);
    say(" ");
    mark(n, "%");
    say(" ");
    n->b = node(E_LIT, U64K);
    n->b->value = len;
    say("%u)", len);
    return n;
  }
  Node *n = node(E_LIT, U64K);
  n->value = len + pick(2);
  say("%" PRIu64, n->value);
  return n;
}
static Node *element(int var) {
  Node *n = node(E_ELEM, cur->vars[var].type - ARRAY_);
  n->var = var;
  say("%s", cur->vars[var].name);
  mark(n, "[");
  n->a = index_expression(cur->vars[var].len);
  say("]");
  return n;
}
static Node *call(unsigned type, unsigned depth) {
  unsigned found[HELPERS], count = 0;
  for (unsigned f = 0; f < nfuncs; f++)
    if (funcs[f].returns == type && &funcs[f] != cur)
      found[count++] = f;
  if (!count)
    return NULL;
  unsigned f = found[pick(count)];
  Node *n = node(E_CALL, type);
  n->var = (int)f;
  say("g%u(", f);
  for (unsigned i = 0; i < funcs[f].nparams; i++) {
    if (i)
      say(",");
    n->arg[i] = expression(funcs[f].params[i], depth ? depth - 1 : 0);
  }
  say(")");
  return n;
}
static Node *construct(unsigned type, unsigned depth) {
  const Record *r = &records[type - S0];
  Node *n = node(E_MAKE, type);
  unsigned order[MAXF];
  for (unsigned i = 0; i < r->count; i++)
    order[i] = i;
  for (unsigned i = r->count; i > 1; i--) {
    unsigned j = pick(i), t = order[i - 1];
    order[i - 1] = order[j];
    order[j] = t;
  }
  say("%s{", type_name(type));
  n->n = r->count;
  for (unsigned i = 0; i < r->count; i++) {
    n->arg[i] = node(E_MAKE, type);
    n->arg[i]->member = (int)order[i];
    say("%sm%u:", i ? "," : "", order[i]);
    n->arg[i]->a = expression(r->type[order[i]], depth ? depth - 1 : 0);
  }
  say("}");
  return n;
}
/* An immutable binding compared with, or subtracted from, itself becomes a
   self-comparison in the emitted C, which Clang reports when the driver builds
   it. The programs here must build silently, so that operand shape is not
   generated. */
static Node *distinct(const Node *a, unsigned type, unsigned depth) {
  size_t keep = length;
  Node *b;
  do {
    length = keep;
    b = expression(type, depth);
  } while (a->shape == E_VAR && b->shape == E_VAR && a->var == b->var &&
           !cur->vars[a->var].mut);
  return b;
}
static Node *comparison(unsigned depth) {
  unsigned t = pick(5) ? pick(KINDS) : ENUM_;
  Node *n = node(E_BIN, BOOL_);
  n->from = t;
  n->op = (Operation)(W_EQ + pick(t == ENUM_ ? 2 : 6));
  static const char *const ops[] = {"==", "!=", "<", "<=", ">", ">="};
  say("(");
  n->a = expression(t, depth);
  say(" ");
  mark(n, ops[n->op - W_EQ]);
  say(" ");
  n->b = distinct(n->a, t, depth);
  say(")");
  return n;
}
static Node *operation(unsigned type, unsigned depth) {
  const Kind *k = &kinds[type];
  unsigned r = pick(20);
  if (r < 8) { /* wrapping and bitwise: never trap */
    static const Operation ops[] = {W_WADD, W_WSUB, W_WMUL, W_AND, W_OR, W_XOR};
    static const char *const names[] = {
        "wrapping_add", "wrapping_sub", "wrapping_mul", "&", "|", "^"};
    unsigned o = pick(6);
    Node *n = node(E_BIN, type);
    n->op = ops[o];
    n->from = type;
    if (o < 3) {
      mark(n, names[o]);
      say("(");
      n->a = expression(type, depth);
      say(",");
    } else {
      say("(");
      n->a = expression(type, depth);
      say(" ");
      mark(n, names[o]);
      say(" ");
    }
    n->b = expression(type, depth);
    say(")");
    return n;
  }
  if (r < 13) {
    static const Operation ops[] = {W_ADD, W_SUB, W_MUL, W_DIV, W_REM};
    static const char *const names[] = {"+", "-", "*", "/", "%"};
    unsigned o = safe ? 3 + pick(2) : pick(5);
    Node *n = node(E_BIN, type);
    n->op = ops[o];
    n->from = type;
    say("(");
    n->a = expression(type, depth);
    say(" ");
    mark(n, names[o]);
    say(" ");
    if (safe) {
      n->b = node(E_LIT, type);
      n->b->value = 1 + pick(3);
      say("%" PRIu64 "%s", n->b->value, k->name);
    } else
      n->b = distinct(n->a, type, depth);
    say(")");
    return n;
  }
  if (r < 16) {
    Node *n = node(E_BIN, type);
    n->op = !safe && pick(2) ? W_SHL : W_SHR;
    n->from = type;
    say("(");
    n->a = expression(type, depth);
    say(" ");
    mark(n, n->op == W_SHL ? "<<" : ">>");
    say(" ");
    if (safe || pick(5)) {
      n->b = node(E_LIT, U64K);
      n->b->value = safe       ? pick(k->bits)
                    : pick(12) ? pick(4)
                               : pick(k->bits + 2);
      say("%" PRIu64, n->b->value);
    } else
      n->b = expression(U64K, depth ? depth - 1 : 0);
    say(")");
    return n;
  }
  if (r == 16 || (r == 17 && k->sign && !safe)) {
    Node *n = node(E_UN, type);
    n->op = r == 16 ? W_NOT : W_NEG;
    mark(n, r == 16 ? "~" : "-");
    say("(");
    n->a = expression(type, depth);
    say(")");
    return n;
  }
  Node *n = node(E_CAST, type);
  mark(n, "cast");
  say("(%s,", k->name);
  if (!pick(6)) {
    n->from = backing;
    Node *inner = node(E_CAST, backing);
    mark(inner, "cast");
    say("(%s,", kinds[backing].name);
    inner->from = ENUM_;
    inner->a = expression(ENUM_, depth);
    say(")");
    n->a = inner;
  } else {
    n->from = pick(KINDS);
    /* A safe conversion widens without changing signedness, or from unsigned
       to a wider signed type. */
    while (safe && !(n->from == type || (kinds[n->from].bits < k->bits &&
                                         (k->sign || !kinds[n->from].sign))))
      n->from = pick(KINDS);
    n->a = expression(n->from, depth);
  }
  say(")");
  return n;
}
/* A leaf: a literal, a binding, a member or an element. */
static Node *leaf(unsigned type) {
  unsigned r = pick(8);
  if (type >= S0) {
    int var = find_var(type, false);
    if (var >= 0 && r < 5)
      return variable(var);
    if (type == S0 && r == 5) {
      Node *n = member(S0);
      if (n)
        return n;
    }
    return construct(type, 0);
  }
  if (r < 3) {
    int var = find_var(type, false);
    if (var >= 0)
      return variable(var);
  }
  if (r == 3) {
    Node *n = member(type);
    if (n)
      return n;
  }
  if (r == 4 && type < KINDS) {
    int var = find_array((int)type, false);
    /* No index of an empty slice is in bounds, so only a program that may trap
       reads one. */
    if (var >= 0 && (!safe || cur->vars[var].len))
      return element(var);
  }
  if (r == 5 && type == U64K) {
    int var = find_array(-1, false);
    if (var >= 0) {
      Node *n = node(E_LEN, U64K);
      n->var = var;
      say("len(%s)", cur->vars[var].name);
      return n;
    }
  }
  return literal(type);
}
static Node *expression(unsigned type, unsigned depth) {
  if (budget)
    budget--;
  if (!depth || !budget || !pick(3))
    return leaf(type);
  depth--;
  if (!pick(8)) {
    Node *n = call(type, depth);
    if (n)
      return n;
  }
  if (type >= S0)
    return pick(2) ? construct(type, depth) : leaf(type);
  if (type == BOOL_) {
    unsigned r = pick(5);
    if (r == 0) {
      Node *n = node(E_NOT, BOOL_);
      say("!(");
      n->a = expression(BOOL_, depth);
      say(")");
      return n;
    }
    if (r < 3) {
      Node *n = node(r == 1 ? E_AND : E_OR, BOOL_);
      say("(");
      n->a = expression(BOOL_, depth);
      say(r == 1 ? "&&" : "||");
      n->b = expression(BOOL_, depth);
      say(")");
      return n;
    }
    return comparison(depth);
  }
  if (type == ENUM_) {
    if (pick(3))
      return leaf(type);
    Node *n = node(E_TOENUM, ENUM_);
    mark(n, "cast");
    say("(E,");
    if (safe || pick(8)) {
      n->a = node(E_LIT, backing);
      n->a->value = variants[pick(nvariants)];
      say("%" PRIu64 "%s", n->a->value, kinds[backing].name);
    } else
      n->a = expression(backing, depth);
    say(")");
    return n;
  }
  if (type == sum_kind && !pick(12)) {
    int var = find_array((int)type, false);
    if (var >= 0) {
      Node *n = node(E_SUM, type);
      n->var = var;
      unsigned len = cur->vars[var].len;
      n->value = pick(len + 1);
      n->high = n->value + pick(len + 1 - (unsigned)n->value);
      say("total(%s[%" PRIu64 "..%" PRIu64 "])", cur->vars[var].name, n->value,
          n->high);
      return n;
    }
  }
  return operation(type, depth);
}

static Node *block(unsigned depth, unsigned count);

static Node *declare(unsigned type) {
  Node *n = node(S_LET, type);
  bool mut = pick(4) != 0;
  /* Named after its initializer, which cannot see it. */
  unsigned id = serial++;
  say("let %sv%u=", mut ? "mut " : "", id);
  n->a = expression(type, 3);
  say("\n");
  unsigned keep = serial;
  serial = id;
  n->var = bind(type, mut);
  serial = keep;
  return n;
}
static Node *array_of(bool region, unsigned elem) {
  unsigned len = 1 + pick(LENGTH_);
  unsigned id = serial++;
  Node *n;
  say("let mut v%u=", id);
  if (region) {
    n = node(S_ALLOC, ARRAY_ + elem);
    say("alloc(%s,%u)\n", type_name(elem), len);
  } else if (pick(3)) {
    n = node(S_ARRAY, ARRAY_ + elem);
    Node **tail = &n->body;
    say("[");
    for (unsigned i = 0; i < len; i++) {
      say(i ? "," : "");
      *tail = expression(elem, 1);
      tail = &(*tail)->next;
    }
    say("]\n");
  } else {
    n = node(S_ALLOC, ARRAY_ + elem);
    say("array(%s,%u)\n", type_name(elem), len);
  }
  n->n = len;
  unsigned keep = serial;
  serial = id;
  n->var = bind(ARRAY_ + elem, true);
  serial = keep;
  cur->vars[n->var].len = len;
  cur->vars[n->var].buffer = region;
  return n;
}
static Node *array_declaration(bool region) {
  unsigned elem = pick(10);
  return array_of(region, elem == 9 ? BOOL_ : elem == 8 ? sum_kind : elem);
}
/* Lends part of one array to a call that writes it, next to a shared slice of
   another and a value that may read the first. */
static Node *lending(void) {
  unsigned found[VARS], n = 0;
  int to = find_array((int)sum_kind, true);
  for (unsigned i = 0; i < nvisible; i++)
    if (cur->vars[visible[i]].type == ARRAY_ + sum_kind &&
        (int)visible[i] != to)
      found[n++] = visible[i];
  if (to < 0 || !n)
    return array_of(false, sum_kind);
  Node *s = node(S_LEND, sum_kind);
  s->var = to;
  s->other_var = (int)found[pick(n)];
  unsigned len = cur->vars[to].len, id = serial++;
  s->value = pick(len + 1);
  s->high = s->value + pick(len + 1 - (unsigned)s->value);
  say("let v%u=mix(%s[%" PRIu64 "..%" PRIu64 "],%s[..],", id,
      cur->vars[to].name, s->value, s->high, cur->vars[s->other_var].name);
  s->a = expression(sum_kind, 2);
  say(")\n");
  unsigned keep = serial;
  serial = id;
  s->inner = bind(sum_kind, false);
  serial = keep;
  return s;
}
static Node *statement(unsigned depth) {
  if (!pick(8))
    return lending();
  unsigned r = pick(depth ? 16 : 10);
  if (r < 2)
    return declare(any_type());
  if (r < 4) { /* whole assignment */
    unsigned type = any_type();
    int var = find_var(type, true);
    if (var < 0)
      return declare(type);
    Node *n = node(S_LET, type);
    n->var = var;
    say("%s=", cur->vars[var].name);
    n->a = expression(type, 3);
    say("\n");
    return n;
  }
  if (r < 6) { /* field assignment, one or two levels */
    unsigned st = S0 + pick(2);
    int var = find_var(st, true);
    if (var < 0)
      return declare(st);
    Node *n = node(S_STORE_FIELD, st);
    n->var = var;
    n->member = (int)pick(records[st - S0].count);
    n->inner = -1;
    unsigned type = records[st - S0].type[n->member];
    say("%s.m%d", cur->vars[var].name, n->member);
    if (type == S0 && pick(3)) {
      n->inner = (int)pick(records[0].count);
      type = records[0].type[n->inner];
      say(".m%d", n->inner);
    }
    say("=");
    n->a = expression(type, 3);
    say("\n");
    return n;
  }
  if (r < 8) {
    int var = find_array(-1, true);
    if (var < 0)
      return array_declaration(false);
    Node *n = node(S_STORE_ELEM, cur->vars[var].type - ARRAY_);
    n->var = var;
    say("%s", cur->vars[var].name);
    mark(n, "[");
    n->a = index_expression(cur->vars[var].len);
    say("]=");
    n->b = expression(cur->vars[var].type - ARRAY_, 2);
    say("\n");
    return n;
  }
  if (r == 8)
    return array_declaration(false);
  if (r == 9) {
    int src = find_array(-1, false);
    if (src < 0 || cur->vars[src].slice || cur->vars[src].buffer)
      return declare(scalar_type());
    Node *n = node(S_COPY, cur->vars[src].type);
    n->other_var = src;
    unsigned id = serial++;
    say("let mut v%u=copy(%s)\n", id, cur->vars[src].name);
    unsigned keep = serial;
    serial = id;
    n->var = bind(cur->vars[src].type, true);
    serial = keep;
    cur->vars[n->var].len = cur->vars[src].len;
    return n;
  }
  if (r < 12) {
    Node *n = node(S_IF, 0);
    say("if ");
    n->a = expression(BOOL_, 3);
    say("{\n");
    n->body = block(depth - 1, 1 + pick(3));
    if (pick(2)) {
      say("}else{\n");
      n->other = block(depth - 1, 1 + pick(3));
    }
    say("}\n");
    return n;
  }
  if (r == 12) {
    Node *n = node(S_WHILE, 0);
    unsigned id = serial++;
    n->value = pick(4); /* includes zero iterations */
    say("let mut k%u=0\nwhile k%u<%" PRIu64 "{k%u=k%u+1\n", id, id, n->value,
        id, id);
    n->body = block(depth - 1, 1 + pick(3));
    say("}\n");
    return n;
  }
  if (r == 13) { /* region: buffers, then a frozen slice of one */
    Node *n = node(S_REGION, 0);
    unsigned seen = nvisible;
    say("region{\n");
    Node *first = array_declaration(true);
    n->body = first;
    Node *last = first;
    for (unsigned i = pick(4); i > 0; i--) {
      last->next = statement(0);
      while (last->next)
        last = last->next;
    }
    Var *owner = &cur->vars[first->var];
    unsigned len = owner->len, lo = pick(len + 1);
    unsigned hi = lo + pick(len + 1 - lo);
    if (!safe && !pick(30))
      hi = len + 1;
    Node *s = node(S_SLICE, owner->type);
    s->other_var = first->var;
    s->value = lo;
    s->high = hi;
    unsigned id = serial++;
    say("let v%u=%s[%u", id, owner->name, lo);
    mark(s, "..");
    say("%u]\n", hi);
    bool was = owner->mut;
    owner->mut = false;
    unsigned keep = serial;
    serial = id;
    s->var = bind(owner->type, false);
    serial = keep;
    cur->vars[s->var].slice = true;
    cur->vars[s->var].len = hi >= lo && hi <= len ? hi - lo : 0;
    last->next = s;
    last = s;
    for (unsigned i = 1 + pick(2); i > 0; i--) {
      last->next = declare(scalar_type());
      last = last->next;
    }
    owner->mut = was;
    nvisible = seen;
    say("}\n");
    return n;
  }
  if (r == 14 && depth < 2) { /* a conditional early return */
    Node *n = node(S_IF, 0);
    say("if ");
    n->a = expression(BOOL_, 2);
    say("{\nreturn ");
    n->body = node(S_RETURN, cur->returns);
    n->body->a = expression(cur->returns, 2);
    say("\n}\n");
    return n;
  }
  return declare(scalar_type());
}
static Node *block(unsigned depth, unsigned count) {
  unsigned seen = nvisible;
  Node *head = NULL, **tail = &head;
  for (unsigned i = 0; i < count && budget; i++) {
    *tail = statement(depth);
    while (*tail)
      tail = &(*tail)->next;
  }
  nvisible = seen;
  return head;
}

/* Declarations, helpers, then main, which folds its bindings into one value. */
static Node *folds[VARS];
static unsigned nfolds;
static void fold_scalar(unsigned type, const char *path) {
  if (type < KINDS && kinds[type].sign)
    say("h=wrapping_add(wrapping_mul(h,31),p(cast(i64,%s)))\n", path);
  else if (type < KINDS)
    say("h=wrapping_add(wrapping_mul(h,31),cast(u64,%s))\n", path);
  else if (type == ENUM_)
    say("h=wrapping_add(wrapping_mul(h,31),cast(u64,cast(%s,%s)))\n",
        kinds[backing].name, path);
  else
    say("h=wrapping_mul(h,31)\nif %s{h=wrapping_add(h,1)}\n", path);
}
static void fold_value(unsigned type, const char *path) {
  if (type < S0) {
    fold_scalar(type, path);
    return;
  }
  for (unsigned i = 0; i < records[type - S0].count; i++) {
    char deeper[48];
    snprintf(deeper, sizeof deeper, "%s.m%u", path, i);
    fold_value(records[type - S0].type[i], deeper);
  }
}
static void function(unsigned index, bool is_main) {
  Func *f = &funcs[index];
  memset(f, 0, sizeof *f);
  cur = f;
  nvisible = 0;
  f->returns = is_main ? U64K : any_type();
  if (is_main)
    say("fn main()->u64{\n");
  else {
    say("fn g%u(", index);
    f->nparams = 1 + pick(3);
    for (unsigned i = 0; i < f->nparams; i++) {
      f->params[i] = any_type();
      int var = bind(f->params[i], false);
      say("%s%s:%s", i ? "," : "", f->vars[var].name, type_name(f->params[i]));
    }
    say(")->%s{\n", type_name(f->returns));
  }
  Node *head = NULL, **tail = &head;
  if (is_main) {
    for (unsigned t = S0; t <= S1; t++) {
      *tail = declare(t);
      tail = &(*tail)->next;
    }
    for (unsigned i = 2 + pick(5); i > 0; i--) {
      *tail = declare(scalar_type());
      tail = &(*tail)->next;
    }
    *tail = array_declaration(false);
    tail = &(*tail)->next;
  }
  unsigned count = is_main ? 4 + pick(10) : pick(4);
  for (unsigned i = 0; i < count && budget; i++) {
    *tail = statement(is_main ? 2 : 1);
    while (*tail)
      tail = &(*tail)->next;
  }
  f->body = head;
  if (!is_main) {
    /* Bound first: a tail that starts with - or ( would continue the line
       before it. */
    unsigned id = serial++;
    say("let v%u=", id);
    f->tail = expression(f->returns, 3);
    say("\nv%u\n}\n", id);
    return;
  }
  say("let mut h=0\n");
  nfolds = 0;
  for (unsigned i = 0; i < nvisible; i++) {
    const Var *v = &f->vars[visible[i]];
    Node *n = node(E_VAR, v->type);
    n->var = (int)visible[i];
    folds[nfolds++] = n;
    if (v->type < ARRAY_)
      fold_value(v->type, v->name);
    else
      for (unsigned k = 0; k < v->len; k++) {
        char path[24];
        snprintf(path, sizeof path, "%s[%u]", v->name, k);
        fold_scalar(v->type - ARRAY_, path);
      }
  }
  say("h}\n");
}
static void program(uint64_t n) {
  seed = n * UINT64_C(2654435761) + 17;
  (void)pick(2);
  used = serial = 0;
  safe = n & 1;
  length = 0;
  backing = pick(4);
  nvariants = 2 + pick(3);
  say("enum E:%s{", kinds[backing].name);
  for (unsigned i = 0; i < nvariants; i++) {
    variants[i] = i * 3u + pick(3);
    say("%sn%u=%" PRIu64, i ? "," : "", i, variants[i]);
  }
  say("}\n");
  for (unsigned s = 0; s < 2; s++) {
    Record *r = &records[s];
    r->count = 1 + pick(MAXF - 1);
    say("struct %s{", type_name(S0 + s));
    for (unsigned i = 0; i < r->count; i++) {
      r->type[i] = s && !i ? S0 : scalar_type();
      say("%sm%u:%s", i ? "," : "", i, type_name(r->type[i]));
    }
    say("}\n");
  }
  say("fn p(m:i64)->u64{if m<0i64{return 9223372036854775808+cast(u64,"
      "m+9223372036854775807i64+1i64)}cast(u64,m)}\n");
  sum_kind = pick(KINDS);
  const char *s = kinds[sum_kind].name;
  say("fn total(x:%s[])->%s{let mut i=0 let mut s=0%s while i<len(x){"
      "s=wrapping_add(s,x[i]) i=i+1}s}\n",
      s, s, s);
  say("fn mix(x:mut %s[],y:%s[],v:%s)->%s{let mut i=0 while i<len(x){"
      "x[i]=wrapping_add(x[i],v) if i<len(y){x[i]=wrapping_mul(x[i],y[i])}"
      "i=i+1}total(x)}\n",
      s, s, s, s);
  nfuncs = 0;
  unsigned helpers = pick(HELPERS);
  for (unsigned i = 0; i < helpers; i++) {
    budget = 30;
    function(i, false);
    nfuncs++;
  }
  budget = 110;
  function(nfuncs, true);
}

/* The evaluator. */
typedef struct {
  uint64_t w[LEAVES];
} Value;
typedef struct {
  uint64_t *data;
  unsigned len;
} Array;
typedef struct {
  Value value[VARS];
  Array array[VARS];
  Value returned;
  bool done;
} Frame;
static uint64_t cells[1 << 16];
static unsigned ncells, steps;
static struct {
  unsigned code, at, end;
  bool empty; /* the trap indexes an empty slice */
} state;

static uint64_t *reserve(unsigned n) {
  if (ncells + n > sizeof cells / sizeof *cells)
    fatal("out of cells");
  uint64_t *p = cells + ncells;
  memset(p, 0, n * sizeof *p);
  ncells += n;
  return p;
}
static void trap(const Node *n, unsigned code) {
  if (!state.code) {
    state.code = code;
    state.at = n->at;
    state.end = n->end;
  }
}
static Value scalar(uint64_t v) {
  Value r = {{0}};
  r.w[0] = v;
  return r;
}
static void run(Frame *f, const Func *fn, const Node *s);
static Value invoke(const Func *fn, const Value *args);

static Value eval(Frame *f, const Func *fn, const Node *n) {
  Value r = {{0}};
  if (state.code)
    return r;
  if (++steps > 2000000)
    fatal("evaluation too long");
  switch (n->shape) {
  case E_LIT:
    return scalar(n->value);
  case E_VAR:
    return f->value[n->var];
  case E_BIN: {
    Value a = eval(f, fn, n->a), b = eval(f, fn, n->b);
    if (state.code)
      return r;
    if (n->from == ENUM_)
      return scalar((a.w[0] == b.w[0]) == (n->op == W_EQ));
    unsigned code = oracle_apply(n->op, &kinds[n->from], a.w[0], b.w[0], r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_UN: {
    Value a = eval(f, fn, n->a);
    if (state.code)
      return r;
    unsigned code = oracle_apply(n->op, &kinds[n->type], a.w[0], 0, r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_NOT:
    return scalar(!eval(f, fn, n->a).w[0]);
  case E_AND:
    r = eval(f, fn, n->a);
    return r.w[0] ? eval(f, fn, n->b) : r;
  case E_OR:
    r = eval(f, fn, n->a);
    return r.w[0] ? r : eval(f, fn, n->b);
  case E_CAST: {
    Value a = eval(f, fn, n->a);
    if (state.code)
      return r;
    const Kind *from = &kinds[n->from == ENUM_ ? backing : n->from];
    unsigned code = oracle_cast(from, &kinds[n->type], a.w[0], r.w);
    if (code)
      trap(n, code);
    return r;
  }
  case E_TOENUM: {
    Value a = eval(f, fn, n->a);
    for (unsigned i = 0; i < nvariants; i++)
      if (a.w[0] == variants[i])
        return a;
    if (!state.code)
      trap(n, 409);
    return r;
  }
  case E_FIELD: {
    Value a = eval(f, fn, n->a);
    unsigned type = n->a->type, offset = leaf_offset(type, (unsigned)n->member);
    if (n->inner >= 0)
      offset += leaf_offset(S0, (unsigned)n->inner);
    for (unsigned i = 0; i < leaves(n->type); i++)
      r.w[i] = a.w[offset + i];
    return r;
  }
  case E_ELEM: {
    Value i = eval(f, fn, n->a);
    if (state.code)
      return r;
    if (i.w[0] >= f->array[n->var].len) {
      state.empty = !f->array[n->var].len;
      trap(n, 403);
      return r;
    }
    return scalar(f->array[n->var].data[i.w[0]]);
  }
  case E_LEN:
    return scalar(f->array[n->var].len);
  case E_SUM: {
    uint64_t total = 0;
    for (uint64_t i = n->value; i < n->high; i++)
      (void)oracle_apply(W_WADD, &kinds[n->type], total,
                         f->array[n->var].data[i], &total);
    return scalar(total);
  }
  case E_CALL: {
    Value args[MAXF];
    const Func *g = &funcs[n->var];
    for (unsigned i = 0; i < g->nparams; i++)
      args[i] = eval(f, fn, n->arg[i]);
    return state.code ? r : invoke(g, args);
  }
  case E_MAKE:
    for (unsigned i = 0; i < n->n; i++) {
      unsigned m = (unsigned)n->arg[i]->member;
      Value v = eval(f, fn, n->arg[i]->a);
      unsigned offset = leaf_offset(n->type, m);
      for (unsigned k = 0; k < leaves(records[n->type - S0].type[m]); k++)
        r.w[offset + k] = v.w[k];
    }
    return r;
  default:
    fatal("not an expression");
  }
  return r;
}
static void run(Frame *f, const Func *fn, const Node *s) {
  for (; s && !state.code && !f->done; s = s->next) {
    if (++steps > 2000000)
      fatal("evaluation too long");
    switch (s->shape) {
    case S_LET:
      f->value[s->var] = eval(f, fn, s->a);
      break;
    case S_STORE_FIELD: {
      Value v = eval(f, fn, s->a);
      unsigned offset = leaf_offset(s->type, (unsigned)s->member);
      unsigned type = records[s->type - S0].type[s->member];
      if (s->inner >= 0) {
        offset += leaf_offset(S0, (unsigned)s->inner);
        type = records[0].type[s->inner];
      }
      if (!state.code)
        for (unsigned i = 0; i < leaves(type); i++)
          f->value[s->var].w[offset + i] = v.w[i];
      break;
    }
    case S_STORE_ELEM: {
      Value i = eval(f, fn, s->a), v = eval(f, fn, s->b);
      if (state.code)
        break;
      if (i.w[0] >= f->array[s->var].len)
        trap(s, 403);
      else
        f->array[s->var].data[i.w[0]] = v.w[0];
      break;
    }
    case S_IF:
      if (eval(f, fn, s->a).w[0]) {
        if (!state.code)
          run(f, fn, s->body);
      } else if (!state.code)
        run(f, fn, s->other);
      break;
    case S_WHILE:
      for (uint64_t i = 0; i < s->value && !state.code && !f->done; i++)
        run(f, fn, s->body);
      break;
    case S_ARRAY: {
      uint64_t *data = reserve(s->n);
      unsigned i = 0;
      for (const Node *e = s->body; e; e = e->next, i++) {
        /* The element list is linked through next, so evaluate one. */
        data[i] = eval(f, fn, e).w[0];
      }
      f->array[s->var] = (Array){data, s->n};
      break;
    }
    case S_ALLOC:
      f->array[s->var] = (Array){reserve(s->n), s->n};
      break;
    case S_COPY: {
      Array a = f->array[s->other_var];
      uint64_t *data = reserve(a.len);
      memcpy(data, a.data, a.len * sizeof *data);
      f->array[s->var] = (Array){data, a.len};
      break;
    }
    case S_SLICE: {
      Array a = f->array[s->other_var];
      if (s->value > s->high || s->high > a.len)
        trap(s, 404);
      else
        f->array[s->var] =
            (Array){a.data + s->value, (unsigned)(s->high - s->value)};
      break;
    }
    case S_LEND: {
      Value v = eval(f, fn, s->a);
      if (state.code)
        break;
      Array x = f->array[s->var], y = f->array[s->other_var];
      const Kind *k = &kinds[s->type];
      uint64_t total = 0;
      for (uint64_t i = s->value; i < s->high; i++) {
        uint64_t *w = &x.data[i], at = i - s->value;
        (void)oracle_apply(W_WADD, k, *w, v.w[0], w);
        if (at < y.len)
          (void)oracle_apply(W_WMUL, k, *w, y.data[at], w);
        (void)oracle_apply(W_WADD, k, total, *w, &total);
      }
      f->value[s->inner] = scalar(total);
      break;
    }
    case S_RETURN:
      f->returned = eval(f, fn, s->a);
      f->done = true;
      break;
    case S_REGION:
      run(f, fn, s->body);
      break;
    default:
      fatal("not a statement");
    }
  }
}
static Value invoke(const Func *fn, const Value *args) {
  Frame f;
  memset(&f, 0, sizeof f);
  for (unsigned i = 0; i < fn->nparams; i++)
    f.value[i] = args[i];
  run(&f, fn, fn->body);
  if (f.done)
    return f.returned;
  if (state.code || !fn->tail)
    return scalar(0);
  return eval(&f, fn, fn->tail);
}
static uint64_t fold(uint64_t h, unsigned type, const uint64_t *w) {
  if (type < S0)
    return h * 31 + w[0];
  for (unsigned i = 0; i < records[type - S0].count; i++)
    h = fold(h, records[type - S0].type[i], w + leaf_offset(type, i));
  return h;
}
static void expect(char *out, size_t cap) {
  const Func *m = &funcs[nfuncs];
  static Frame f;
  memset(&f, 0, sizeof f);
  memset(&state, 0, sizeof state);
  ncells = steps = 0;
  run(&f, m, m->body);
  uint64_t h = f.returned.w[0];
  if (!f.done && !state.code) {
    h = 0;
    for (unsigned i = 0; i < nfolds; i++) {
      unsigned var = (unsigned)folds[i]->var, type = folds[i]->type;
      if (type < ARRAY_)
        h = fold(h, type, f.value[var].w);
      else
        for (unsigned k = 0; k < m->vars[var].len; k++)
          h = h * 31 + f.array[var].data[k];
    }
  }
  if (state.code)
    snprintf(out, cap, "E%03u %u %u\n", state.code, state.at, state.end);
  else
    snprintf(out, cap, "%" PRIu64 "\n", h);
}
static void save(const char *dir, unsigned n, const char *suffix,
                 const char *data) {
  char path[1024];
  snprintf(path, sizeof path, "%s/typed%u.%s", dir, n, suffix);
  FILE *f = fopen(path, "wb");
  if (!f || fputs(data, f) < 0 || fclose(f))
    fatal("cannot write");
}
/* Whatever headers are left out, the program must compile to the same C or be
   refused because its uses do not decide a type. */
static unsigned inferred, undecided;
static bool same_without_types(const Program *p, uint64_t keep, FILE *x,
                               FILE *y) {
  static char bare[sizeof text];
  memcpy(bare, text, length + 1);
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
/* Every u8 and i8 operand pair that does not trap, in native code: shift counts
   stop below the width and the unary operators appear once per pair. Each
   program folds the results of one group of operations over all pairs; guards
   written in the program exclude exactly the pairs that would trap. Traps of
   native code are only sampled, by typed.cmake and the generated programs. */
typedef struct {
  Operation op;
  const char *expression, *guard;
} Case;
enum { GROUPS = 4, CASES = 6 };
static const Case groups[2][GROUPS][CASES] = {
    {{{W_WADD, "wrapping_add(a,b)", NULL},
      {W_WSUB, "wrapping_sub(a,b)", NULL},
      {W_WMUL, "wrapping_mul(a,b)", NULL},
      {W_AND, "a&b", NULL},
      {W_OR, "a|b", NULL},
      {W_XOR, "a^b", NULL}},
     {{W_EQ, "a==b", NULL},
      {W_NE, "a!=b", NULL},
      {W_LT, "a<b", NULL},
      {W_LE, "a<=b", NULL},
      {W_GT, "a>b", NULL},
      {W_GE, "a>=b", NULL}},
     {{W_ADD, "a+b", "b<=255u8-a"},
      {W_SUB, "a-b", "b<=a"},
      {W_MUL, "a*b", "cast(u16,a)*cast(u16,b)<=255u16"},
      {W_DIV, "a/b", "b!=0u8"},
      {W_REM, "a%b", "b!=0u8"},
      {W_NOT, "~a", NULL}},
     {{W_SHL, "a<<n", "cast(u16,a)<<n<=255u16"}, {W_SHR, "a>>n", NULL}}},
    /* The shift groups hold fewer than half a group of cases. */
    {{{W_WADD, "wrapping_add(a,b)", NULL},
      {W_WSUB, "wrapping_sub(a,b)", NULL},
      {W_WMUL, "wrapping_mul(a,b)", NULL},
      {W_AND, "a&b", NULL},
      {W_OR, "a|b", NULL},
      {W_XOR, "a^b", NULL}},
     {{W_EQ, "a==b", NULL},
      {W_NE, "a!=b", NULL},
      {W_LT, "a<b", NULL},
      {W_LE, "a<=b", NULL},
      {W_GT, "a>b", NULL},
      {W_GE, "a>=b", NULL}},
     {{W_ADD, "a+b", "fits(cast(i64,a)+cast(i64,b))"},
      {W_SUB, "a-b", "fits(cast(i64,a)-cast(i64,b))"},
      {W_MUL, "a*b", "fits(cast(i64,a)*cast(i64,b))"},
      {W_DIV, "a/b", "b!=0i8&&(a!=-128i8||b!=-1i8)"},
      {W_REM, "a%b", "b!=0i8&&(a!=-128i8||b!=-1i8)"},
      {W_NOT, "~a", NULL}},
     {{W_SHL, "a<<n", "fits(cast(i64,a)<<n)"},
      {W_SHR, "a>>n", NULL},
      {W_NEG, "-a", "a!=-128i8"}}}};
/* Half a group at a time keeps each program within the interpreter's fuel. */
static void exhaustive(const char *dir) {
  unsigned written = 0;
  for (unsigned t = 0; t < 2; t++)
    for (unsigned g = 0; g < 2 * GROUPS; g++) {
      const Kind *k = &kinds[t ? 4 : 0];
      const Case *c = groups[t][g / 2] + (g % 2) * (CASES / 2);
      bool shifts = g / 2 == GROUPS - 1, compares = g / 2 == 1;
      if (g % 2 && !c->expression)
        continue;
      if (g % 2 && shifts && !groups[t][g / 2][CASES / 2].expression)
        continue;
      length = 0;
      say("fn p(m:i64)->u64{if m<0i64{return 9223372036854775808+cast(u64,"
          "m+9223372036854775807i64+1i64)}cast(u64,m)}\n"
          "fn fits(m:i64)->bool{let mut r=true if m<-128i64||m>127i64{r=false}"
          "r}\nfn main()->u64{let mut h=0 let mut i=0\nwhile i<256{\n");
      say(t ? "let a=cast(i8,cast(i64,i)-128i64)\n" : "let a=cast(u8,i)\n");
      say("let mut j=0\nwhile j<%u{\n", shifts ? 8u : 256u);
      if (shifts)
        say("let n=j\n");
      else
        say(t ? "let b=cast(i8,cast(i64,j)-128i64)\n" : "let b=cast(u8,j)\n");
      for (unsigned o = 0; o < CASES / 2 && c[o].expression; o++) {
        if (c[o].guard)
          say("if %s{", c[o].guard);
        if (compares)
          say("h=wrapping_mul(h,31) if %s{h=wrapping_add(h,1)}",
              c[o].expression);
        else
          say("h=wrapping_add(wrapping_mul(h,31),%s%s%s)",
              t ? "p(cast(i64," : "cast(u64,", c[o].expression, t ? "))" : ")");
        say(c[o].guard ? "}\n" : "\n");
      }
      say("j=j+1}\ni=i+1}\nh}\n");
      uint64_t h = 0;
      for (unsigned i = 0; i < 256; i++)
        for (unsigned j = 0; j < (shifts ? 8u : 256u); j++) {
          uint64_t a = t ? (uint64_t)i - UINT64_C(128) : i;
          uint64_t b = !shifts && t ? (uint64_t)j - UINT64_C(128) : j;
          for (unsigned o = 0; o < CASES / 2 && c[o].expression; o++) {
            uint64_t v = 0;
            if (!oracle_apply(c[o].op, k, a, b, &v))
              h = h * 31 + v;
          }
        }
      Error e = {0};
      uint64_t got = 0;
      Program *p = compile((const unsigned char *)text, length, &e);
      if (!p || !evaluate(p, &got, &e) || got != h) {
        fprintf(stderr, "exhaustive %s %u: E%03u %u got %" PRIu64 "\n%s",
                k->name, g, e.code, e.at.start, got, text);
        exit(1);
      }
      release(p);
      char want[32];
      snprintf(want, sizeof want, "%" PRIu64 "\n", h);
      save(dir, written, "ery", text);
      save(dir, written++, "expected", want);
    }
  printf("exhaustive u8 and i8: %u programs\n", written);
}
int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[2], "exhaustive")) {
    exhaustive(argv[1]);
    return 0;
  }
  if (argc != 4)
    fatal("usage");
  unsigned checked = (unsigned)strtoul(argv[2], NULL, 10),
           written = (unsigned)strtoul(argv[3], NULL, 10);
  unsigned seen[10] = {0}, empty = 0;
  FILE *x = tmpfile(), *y = tmpfile();
  if (!x || !y)
    fatal("cannot open a temporary file");
  for (unsigned n = 0; n < checked; n++) {
    char want[64], got[64];
    program(n);
    expect(want, sizeof want);
    seen[state.code ? state.code - 400 : 0]++;
    empty += state.empty;
    if (safe && state.code) {
      fprintf(stderr, "case %u: safe program traps, %s%s", n, want, text);
      return 1;
    }
    Error e = {0};
    Program *p = compile((const unsigned char *)text, length, &e);
    if (!p) {
      fprintf(stderr, "case %u: E%03u %u %s\n%s", n, e.code, e.at.start,
              e.message, text);
      return 1;
    }
    uint64_t value = 0, mask = n * UINT64_C(0x9e3779b97f4a7c15);
    if (evaluate(p, &value, &e))
      snprintf(got, sizeof got, "%" PRIu64 "\n", value);
    else
      snprintf(got, sizeof got, "E%03u %u %u\n", e.code, e.at.start, e.at.end);
    if (!same_without_types(p, 0, x, y) || !same_without_types(p, mask, x, y)) {
      fprintf(stderr, "case %u: differs without its types\n%s", n, text);
      return 1;
    }
    release(p);
    if (strcmp(got, want)) {
      fprintf(stderr, "case %u: interpreter %s oracle %s%s", n, got, want,
              text);
      return 1;
    }
    if (n < written) {
      save(argv[1], n, "ery", text);
      save(argv[1], n, "expected", want);
    }
  }
  printf("checked %u: %u values, E401 %u, E402 %u, E403 %u, E404 %u, E407 %u, "
         "E408 %u, E409 %u, empty slice reads %u\n",
         checked, seen[0], seen[1], seen[2], seen[3], seen[4], seen[7], seen[8],
         seen[9], empty);
  printf("without types: %u equal, %u undecided\n", inferred, undecided);
  /* A generator that stops reaching an outcome no longer tests it. */
  if (checked && (!inferred || !undecided))
    return 1;
  if (!empty)
    return 1;
  for (unsigned i = 0; i < 10; i++)
    if (i != 5 && i != 6 && !seen[i])
      return 1;
  return 0;
}
