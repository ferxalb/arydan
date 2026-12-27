/* Seeded random programs of the native scalar profile: every integer width and
   booleans, checked and wrapping arithmetic, comparisons, conversions, shifts,
   mutable variables, branches, loops, early returns, calls with up to eight
   arguments, functions that return nothing, modules and generic functions.

   The expected value or trap comes from a tree evaluator whose arithmetic is
   wide.h, which shares no method with the compiler. Each program runs in the
   interpreter and, on Linux and macOS on x86-64, as native code inside this
   process. Its C goes into a unit with that of many others, which checks
   itself.

   scalar FIRST COUNT DIR UNITS HOSTED
     check programs FIRST .. FIRST+COUNT, write their C to UNITS files in DIR
     and the first HOSTED of them as sources for complete builds */
#include "../conformance/arm64_machine.h"
#include "../conformance/once.h"
#include "erydan/ery.h"
#include "run.h"
#include "wide.h"
#include <inttypes.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>

/* Types: the eight integer kinds, then these. ANY is the type of a generic
   function's parameters, which a call decides. */
enum { BOOL_ = 8, ANY, NONE_ };
enum { VARS = 160, FUNCTIONS = 12, SOURCES = 4, STEPS = 60000 };
typedef enum {
  E_LIT,
  E_VAR,
  E_BIN,
  E_UN,
  E_NOT,
  E_AND,
  E_OR,
  E_CAST,
  E_CALL,
  S_LET,
  S_IF,
  S_WHILE,
  S_RETURN,
  S_CALL
} Shape;
typedef struct Node Node;
struct Node {
  Shape shape;
  Operation op;
  unsigned type, from, at, end, var;
  uint64_t value;
  Node *a, *b, *arg[8];
  Node *body, *other, *next;
};
typedef struct {
  unsigned source, returns, nparams, nvars;
  unsigned type[VARS]; /* of its variables, the parameters first */
  bool generic, assignable[VARS];
  Node *body, *tail;
} Func;
static Node pool[1 << 13];
static unsigned used, budget, nfuncs, nsources, current, loops;
static Func funcs[FUNCTIONS], *cur;
static char text[SOURCES][1 << 15];
static size_t length[SOURCES];
static uint64_t seed, number;
static bool safe, large, small; /* how much a program holds */
static unsigned visible[VARS], nvisible;

static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "scalar: program %" PRIu64 ": %s\n", number, what);
  for (unsigned s = 0; s < nsources; s++)
    fprintf(stderr, "--- source %u\n%.*s\n", s, (int)length[s], text[s]);
  exit(1);
}
static void crashed(int signal_number) {
  (void)signal_number;
  fatal("the native code raised a signal");
}
static void say(const char *format, ...) {
  va_list args;
  va_start(args, format);
  size_t room = sizeof text[0] - length[current];
  int n = vsnprintf(text[current] + length[current], room, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= room)
    fatal("source too long");
  length[current] += (size_t)n;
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
  n->at = (unsigned)length[current];
  say("%s", token);
  n->end = (unsigned)length[current];
}
static unsigned some_type(void) {
  unsigned r = pick(cur->generic ? 14 : 10);
  return r < 8 ? r : r == 8 ? BOOL_ : r == 9 ? U64K : ANY;
}
static unsigned declare(unsigned type, bool assignable) {
  if (cur->nvars == VARS)
    fatal("out of variables");
  cur->type[cur->nvars] = type;
  cur->assignable[cur->nvars] = assignable;
  visible[nvisible++] = cur->nvars;
  return cur->nvars++;
}
static int find(unsigned type, bool assignable) {
  unsigned found[VARS], n = 0;
  for (unsigned k = 0; k < nvisible; k++)
    if (cur->type[visible[k]] == type &&
        (!assignable || cur->assignable[visible[k]]))
      found[n++] = visible[k];
  return n ? (int)found[pick(n)] : -1;
}
static uint64_t largest(unsigned type) {
  return UINT64_MAX >> (64 - kinds[type].bits + kinds[type].sign);
}
static Node *number_literal(unsigned type, uint64_t magnitude, bool negative) {
  Node *n = node(E_LIT, type);
  n->value = negative ? ~magnitude + 1 : magnitude;
  if (type == U64K && pick(2))
    say("%" PRIu64, magnitude);
  else
    say("%s%" PRIu64 "%s", negative ? "-" : "", magnitude, kinds[type].name);
  return n;
}
static Node *literal(unsigned type) {
  if (type == BOOL_) {
    Node *n = node(E_LIT, type);
    n->value = pick(2);
    say(n->value ? "true" : "false");
    return n;
  }
  uint64_t max = largest(type);
  unsigned r = pick(20);
  uint64_t m = r < 8    ? pick(12)
               : r < 12 ? pick(200) & max
               : r < 14 ? max - pick(3)
               : r < 16
                   ? UINT64_C(1) << pick(kinds[type].bits - kinds[type].sign)
                   : (seed ^ seed >> 29) & max;
  bool negative = kinds[type].sign && m && !pick(3);
  if (kinds[type].sign && !pick(12)) {
    negative = true;
    m = max + 1;
  }
  return number_literal(type, m, negative);
}
static Node *expression(unsigned type, unsigned depth);
static Node *leaf(unsigned type) {
  int v = type == ANY || pick(4) ? find(type, false) : -1;
  if (v < 0)
    return literal(type);
  Node *n = node(E_VAR, type);
  n->var = (unsigned)v;
  say("v%d", v);
  return n;
}
static Node *binary(unsigned type, unsigned from, Operation op) {
  Node *n = node(E_BIN, type);
  n->from = from;
  n->op = op;
  return n;
}
/* (x OP number), which keeps x in a range where the operation around it cannot
   trap. */
static Node *tamed(unsigned type, Operation op, const char *token,
                   uint64_t with, unsigned depth) {
  Node *n = binary(type, type, op);
  say("(");
  n->a = expression(type, depth);
  say(" ");
  mark(n, token);
  say(" ");
  n->b = number_literal(type, with, false);
  say(")");
  return n;
}
static Node *arithmetic(unsigned type, unsigned depth) {
  static const char *const names[] = {"+", "-", "*", "/", "%"};
  Operation op = (Operation)(W_ADD + pick(5));
  bool raw = type == ANY || (!safe && !pick(3));
  Node *n = binary(type, type, op);
  say("(");
  if (raw) {
    n->a = expression(type, depth);
  } else {
    switch (op) {
    case W_ADD:
      n->a = tamed(type, W_DIV, "/", 4, depth);
      break;
    case W_SUB:
      n->a = kinds[type].sign
                 ? tamed(type, W_DIV, "/", 4, depth)
                 : tamed(type, W_OR, "|", largest(type) / 2 + 1, depth);
      break;
    case W_MUL:
      n->a = tamed(type, W_REM, "%", 11, depth);
      break;
    default:
      n->a = expression(type, depth);
    }
  }
  say(" ");
  mark(n, names[op - W_ADD]);
  say(" ");
  if (raw)
    n->b = expression(type, depth);
  else if (op == W_ADD || op == W_SUB)
    n->b = tamed(type, W_DIV, "/", 4, depth);
  else if (op == W_MUL)
    n->b = tamed(type, W_REM, "%", 1 + pick(11), depth);
  else if (pick(2) || type == ANY)
    n->b = number_literal(type,
                          pick(3)   ? 1 + pick(100)
                          : pick(2) ? UINT64_C(1) << pick(kinds[type].bits - 1)
                                    : largest(type) - pick(3),
                          false);
  else if (kinds[type].sign) {
    /* 1 .. 4 whatever the operand is */
    Node *sum = binary(type, type, W_ADD);
    say("(");
    Node *low = binary(type, type, W_AND);
    say("(");
    low->a = expression(type, depth);
    say(" ");
    mark(low, "&");
    say(" ");
    low->b = number_literal(type, 3, false);
    say(")");
    sum->a = low;
    say(" ");
    mark(sum, "+");
    say(" ");
    sum->b = number_literal(type, 1, false);
    say(")");
    n->b = sum;
  } else
    n->b = tamed(type, W_OR, "|", 1 + 2 * pick(3), depth);
  say(")");
  return n;
}
static Node *shift(unsigned type, unsigned depth) {
  unsigned bits = type == ANY ? 8 : kinds[type].bits;
  Operation op = pick(2) ? W_SHR : W_SHL;
  bool raw = !safe && !pick(3);
  if (type == ANY && !raw)
    op = W_SHR;
  Node *n = binary(type, type, op);
  say("(");
  n->a = raw || op == W_SHR ? expression(type, depth)
                            : tamed(type, W_REM, "%", 4, depth);
  say(" ");
  mark(n, op == W_SHR ? ">>" : "<<");
  say(" ");
  if (raw)
    n->b = pick(4) ? number_literal(U64K, pick(bits + 1), false)
                   : expression(U64K, depth);
  else if (op == W_SHL)
    n->b = number_literal(U64K, pick(bits - 3), false);
  else if (pick(2))
    n->b = number_literal(U64K, pick(bits), false);
  else
    n->b = tamed(U64K, W_REM, "%", bits, depth);
  say(")");
  return n;
}
static Node *conversion(unsigned type, unsigned depth) {
  unsigned from = cur->generic && !pick(3) ? ANY : pick(KINDS);
  if (safe && (from == ANY || kinds[from].sign > kinds[type].sign ||
               largest(from) > largest(type)))
    from = type;
  Node *n = node(E_CAST, type);
  n->from = from;
  mark(n, "cast");
  say("(%s,", kinds[type].name);
  n->a = expression(from, depth);
  say(")");
  return n;
}
static void arguments(Node *n, const Func *f, unsigned any, unsigned depth) {
  if (f->source != current)
    say("m%u::", f->source);
  say("g%u(", n->var);
  for (unsigned k = 0; k < f->nparams; k++) {
    if (k)
      say(",");
    unsigned t = f->type[k];
    n->arg[k] = expression(t == ANY ? any : t, depth ? depth - 1 : 0);
  }
  say(")");
}
static Node *call(unsigned type, unsigned depth) {
  unsigned found[FUNCTIONS], n = 0;
  if (cur->generic || type == ANY || loops > 1)
    return NULL;
  for (unsigned k = 0; k < nfuncs; k++)
    if (funcs[k].returns == type || (funcs[k].returns == ANY && type != BOOL_))
      found[n++] = k;
  if (!n)
    return NULL;
  Node *c = node(E_CALL, type);
  c->var = found[pick(n)];
  c->from = funcs[c->var].returns == ANY ? type : pick(KINDS);
  arguments(c, &funcs[c->var], c->from, depth);
  return c;
}
static Node *wrapping(unsigned type, unsigned depth) {
  static const char *const names[] = {
      "wrapping_add", "wrapping_sub", "wrapping_mul", "&", "|", "^"};
  static const Operation ops[] = {W_WADD, W_WSUB, W_WMUL, W_AND, W_OR, W_XOR};
  unsigned o = pick(6);
  Node *n = binary(type, type, ops[o]);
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
static Node *truth(unsigned depth) {
  unsigned r = pick(10);
  Node *n;
  if (r < 7) {
    static const char *const ops[] = {"==", "!=", "<", "<=", ">", ">="};
    n = binary(BOOL_, cur->generic && pick(2) ? ANY : pick(KINDS),
               (Operation)(W_EQ + pick(6)));
    say("(");
    n->a = expression(n->from, depth);
    say(" ");
    mark(n, ops[n->op - W_EQ]);
    say(" ");
    n->b = expression(n->from, depth);
    say(")");
  } else if (r == 7) {
    n = node(E_NOT, BOOL_);
    say("!");
    n->a = expression(BOOL_, depth);
  } else {
    n = node(r == 8 ? E_AND : E_OR, BOOL_);
    say("(");
    n->a = expression(BOOL_, depth);
    say(r == 8 ? " && " : " || ");
    n->b = expression(BOOL_, depth);
    say(")");
  }
  return n;
}
/* Not a number, whose sign a minus before it would be. */
static Node *negatable(unsigned type) {
  Node *n = node(E_UN, type);
  n->op = W_NOT;
  mark(n, "~");
  n->a = leaf(type);
  return n;
}
static Node *expression(unsigned type, unsigned depth) {
  if (budget)
    budget--;
  if (!depth || !budget || !pick(5))
    return leaf(type);
  depth--;
  Node *n = pick(6) ? NULL : call(type, depth);
  if (n)
    return n;
  if (type == BOOL_)
    return truth(depth);
  unsigned r = pick(20);
  if (r < 7)
    return wrapping(type, depth);
  if (r < 12 && (type != ANY || !safe))
    return arithmetic(type, depth);
  if (r < 15)
    return shift(type, depth);
  if (r < 18 && type != ANY)
    return conversion(type, depth);
  if (r == 18 && type != ANY && kinds[type].sign) {
    n = node(E_UN, type);
    n->op = W_NEG;
    say("(");
    mark(n, "-");
    n->a =
        safe || pick(2) ? tamed(type, W_DIV, "/", 2, depth) : negatable(type);
    say(")");
    return n;
  }
  n = node(E_UN, type);
  n->op = W_NOT;
  mark(n, "~");
  n->a = expression(type, depth);
  return n;
}
static Node *block(unsigned depth, unsigned statements);
static Node *statement(unsigned depth) {
  unsigned r = pick(20), levels = 1 + pick(large ? 5 : small ? 2 : 3);
  Node *n;
  if (r < 8 || !budget) {
    n = node(S_LET, some_type());
    bool assignable = pick(2);
    say("let %sv%u=", assignable ? "mut " : "", cur->nvars);
    n->a = expression(n->type, levels);
    n->var = declare(n->type, assignable);
  } else if (r < 13) {
    n = node(S_LET, some_type());
    int v = find(n->type, true);
    if (v < 0)
      return statement(depth);
    n->var = (unsigned)v;
    say("v%d=", v);
    n->a = expression(n->type, levels);
  } else if (r < 16 && depth) {
    n = node(S_IF, NONE_);
    say("if ");
    n->a = expression(BOOL_, levels);
    n->body = block(depth - 1, 1 + pick(3));
    if (pick(2)) {
      say(" else");
      n->other = block(depth - 1, 1 + pick(3));
    }
  } else if (r < 18 && depth && loops < 2) {
    unsigned counter = cur->nvars;
    n = node(S_WHILE, NONE_);
    n->value = pick(6);
    n->var = counter;
    say("let mut v%u=0 while v%u<%" PRIu64, counter, counter, n->value);
    declare(U64K, false);
    if (!pick(3)) {
      say(" && ");
      n->a = expression(BOOL_, 1);
    }
    loops++;
    n->body = block(depth - 1, 1 + pick(3));
    loops--;
    length[current]--; /* the counter goes before the closing brace */
    say(" v%u=v%u+1}", counter, counter);
  } else if (r == 18 && depth && pick(2)) {
    n = node(S_IF, NONE_);
    say("if ");
    n->a = expression(BOOL_, levels);
    say("{return");
    n->body = node(S_RETURN, cur->returns);
    if (cur->returns != NONE_) {
      say(" ");
      n->body->a = expression(cur->returns, 1);
    }
    say("}");
  } else {
    unsigned found[FUNCTIONS], count = 0;
    for (unsigned k = 0; k < nfuncs && !cur->generic && loops < 2; k++)
      if (funcs[k].returns == NONE_)
        found[count++] = k;
    if (!count)
      return statement(depth);
    n = node(S_CALL, NONE_);
    n->var = found[pick(count)];
    n->from = pick(KINDS);
    arguments(n, &funcs[n->var], n->from, levels);
  }
  say(" ");
  return n;
}
static Node *block(unsigned depth, unsigned statements) {
  Node *first = NULL, **last = &first;
  unsigned scope = nvisible;
  say("{");
  while (statements--) {
    *last = statement(depth);
    last = &(*last)->next;
  }
  say("}");
  nvisible = scope;
  return first;
}
/* One function, or main when `last`. */
static void function(bool last) {
  cur = &funcs[nfuncs];
  memset(cur, 0, sizeof *cur);
  cur->source = current;
  cur->generic = !last && !pick(4);
  nvisible = 0;
  loops = 0;
  if (!last) {
    unsigned r = pick(8);
    cur->nparams = cur->generic ? 1 + pick(4) : pick(9);
    cur->returns = cur->generic ? (r ? ANY : BOOL_)
                   : r == 7     ? NONE_
                   : r == 6     ? BOOL_
                                : pick(KINDS);
  } else {
    cur->returns = U64K;
  }
  if (current && !last)
    say("pub ");
  if (cur->generic)
    say("generic ");
  if (last)
    say("fn main(");
  else
    say("fn g%u(", nfuncs);
  for (unsigned k = 0; k < cur->nparams; k++) {
    unsigned t = cur->generic ? ANY : pick(9);
    declare(t, false);
    say("%sv%u", k ? "," : "", k);
    if (t != ANY)
      say(":%s", t == BOOL_ ? "bool" : kinds[t].name);
  }
  say(")");
  if (cur->returns < ANY)
    say("->%s", cur->returns == BOOL_ ? "bool" : kinds[cur->returns].name);
  say("{");
  budget = large ? 60 + pick(300) : small ? 3 + pick(12) : 10 + pick(40);
  Node **tail = &cur->body;
  if (large && pick(2)) /* many values that live until the end */
    for (unsigned k = 6 + pick(30); k > 0; k--) {
      Node *n = node(S_LET, some_type());
      say("let v%u=", cur->nvars);
      n->a = expression(n->type, 1 + pick(2));
      say(" ");
      n->var = declare(n->type, false);
      *tail = n;
      tail = &n->next;
    }
  for (unsigned k = pick(large ? 9 : small ? 3 : 5); k > 0; k--) {
    *tail = statement(3);
    tail = &(*tail)->next;
  }
  if (cur->returns != NONE_) {
    unsigned scope = nvisible;
    if (pick(2) || cur->returns == BOOL_) {
      say("return ");
      cur->tail = expression(cur->returns, 3);
    } else { /* a tail that starts with a letter, after any statement */
      Node *n = binary(cur->returns, cur->returns, W_WADD);
      mark(n, "wrapping_add");
      say("(");
      n->a = expression(cur->returns, 3);
      say(",");
      /* and one that reads as much as there is */
      n->b = leaf(cur->returns);
      say(")");
      cur->tail = n;
    }
    nvisible = scope;
  }
  say("}\n");
  nfuncs++;
}
static void generate(void) {
  used = nfuncs = 0;
  safe = pick(2);
  unsigned r = pick(60);
  large = !r;
  small = r > 9;
  nsources = pick(small ? 6 : 3) ? 1 : 2 + pick(SOURCES - 1);
  memset(length, 0, sizeof length);
  for (unsigned s = 1; s < nsources; s++) {
    current = s;
    for (unsigned from = 1; from < s; from++)
      say("import m%u\n", from);
    for (unsigned k = small ? 1 : 1 + pick(2); k > 0; k--)
      function(false);
  }
  current = 0;
  for (unsigned from = 1; from < nsources; from++)
    say("import m%u\n", from);
  for (unsigned k = pick(small ? 2 : 4); k > 0; k--)
    function(false);
  function(true);
}

/* The evaluator. */
typedef struct {
  uint64_t v[VARS];
  unsigned any;
  const Func *f;
} Frame;
static unsigned trap_code, trap_source, steps;
static Span trap_at;
static bool exhausted;
static uint64_t invoke(unsigned function, const uint64_t *arguments,
                       unsigned any);
static uint64_t trapped(const Frame *f, const Node *n, unsigned code) {
  trap_code = code;
  trap_source = f->f->source;
  trap_at = (Span){n->at, n->end};
  return 0;
}
static unsigned actual(const Frame *f, unsigned type) {
  return type == ANY ? f->any : type;
}
static uint64_t eval(Frame *f, const Node *n) {
  uint64_t x, y = 0, r = 0;
  if (++steps > STEPS)
    exhausted = true;
  if (exhausted || trap_code)
    return 0;
  switch (n->shape) {
  case E_LIT:
    return n->value;
  case E_VAR:
    return f->v[n->var];
  case E_NOT:
    return !eval(f, n->a);
  case E_AND:
    return eval(f, n->a) && eval(f, n->b);
  case E_OR:
    return eval(f, n->a) || eval(f, n->b);
  case E_CALL:
  case S_CALL: {
    uint64_t arguments[8] = {0};
    for (unsigned k = 0; k < funcs[n->var].nparams; k++)
      arguments[k] = eval(f, n->arg[k]);
    return exhausted || trap_code ? 0 : invoke(n->var, arguments, n->from);
  }
  default:
    break;
  }
  x = eval(f, n->a);
  if (n->shape == E_BIN)
    y = eval(f, n->b);
  if (exhausted || trap_code)
    return 0;
  unsigned code;
  if (n->shape == E_CAST)
    code = oracle_cast(&kinds[actual(f, n->from)], &kinds[n->type], x, &r);
  else
    code = oracle_apply(
        n->op, &kinds[actual(f, n->shape == E_BIN ? n->from : n->type)], x, y,
        &r);
  return code ? trapped(f, n, code) : r;
}
/* True when the function has returned, with its result in *r. */
static bool execute(Frame *f, const Node *n, uint64_t *r) {
  for (; n; n = n->next) {
    if (++steps > STEPS)
      exhausted = true;
    if (exhausted || trap_code)
      return true;
    switch (n->shape) {
    case S_LET:
      f->v[n->var] = eval(f, n->a);
      break;
    case S_IF:
      if (execute(f, eval(f, n->a) ? n->body : n->other, r))
        return true;
      break;
    case S_WHILE:
      for (f->v[n->var] = 0;
           f->v[n->var] < n->value && (!n->a || eval(f, n->a)); f->v[n->var]++)
        if (execute(f, n->body, r))
          return true;
      break;
    case S_RETURN:
      *r = n->a ? eval(f, n->a) : 0;
      return true;
    default:
      eval(f, n);
    }
  }
  return exhausted || trap_code;
}
static uint64_t invoke(unsigned function, const uint64_t *arguments,
                       unsigned any) {
  Frame f = {.any = any, .f = &funcs[function]};
  memcpy(f.v, arguments, 8 * sizeof *arguments);
  uint64_t r = 0;
  if (execute(&f, f.f->body, &r))
    return r;
  return f.f->tail ? eval(&f, f.f->tail) : 0;
}

/* What the emitted C needs to run many programs in one process. */
static const char prelude[] =
    "#include <inttypes.h>\n#include <setjmp.h>\n#include <stdio.h>\n"
    "#include <stdlib.h>\n#include <string.h>\n"
    "static jmp_buf out;static char got[64];\n"
    "static int hook_puts(const char*s){return snprintf(got,sizeof got,"
    "\"%s\",s);}\n"
    "static void hook_exit(int n){longjmp(out,n+1);}\n"
    "static int hook_value(uint64_t v){return snprintf(got,sizeof got,"
    "\"%\" PRIu64,v);}\n"
    "#define puts(s) hook_puts(s)\n#define exit(n) hook_exit(n)\n"
    "#undef printf\n#define printf(f,v) hook_value(v)\n";
static const char coda[] =
    "#undef printf\n#undef exit\n"
    "int main(void){unsigned n=sizeof all/sizeof*all;\n"
    "for(unsigned k=0;k<n;k++){int s=setjmp(out);if(!s)s=all[k].run()?9:1;\n"
    "if(strcmp(got,all[k].want)||s!=(*got=='E')+1){\n"
    "fprintf(stderr,\"program %u: C gave %s, expected %s\\n\",all[k].id,got,"
    "all[k].want);return 1;}}\n"
    "return printf(\"%u\\n\",n)<0;}\n";
static unsigned emitted; /* functions of the program, instances included */
/* The functions that C needs for signed arithmetic. */
static const char *const helpers[] = {"ery_magnitude", "ery_div", "ery_rem",
                                      "ery_mul_overflows"};
static void emit_unit(FILE *unit, const Program *p) {
  char *c = NULL;
  size_t bytes = 0;
  static FILE *memory; /* one for all, written again from its start */
  if (!memory && !(memory = tmpfile()))
    fatal("no file");
  rewind(memory);
  if (!emit_c(p, memory))
    fatal("no C");
  bytes = (size_t)ftell(memory);
  c = malloc(bytes + 1);
  rewind(memory);
  if (!c || fread(c, 1, bytes, memory) != bytes)
    fatal("no C");
  c[bytes] = 0;
  fprintf(unit, "#define main p%" PRIu64 "\n", number);
  for (unsigned k = 0; k < emitted; k++)
    fprintf(unit, "#define f%u p%" PRIu64 "_%u\n", k, number, k);
  for (unsigned k = 0; k < sizeof helpers / sizeof *helpers; k++)
    fprintf(unit, "#define %s p%" PRIu64 "_%s\n", helpers[k], number,
            helpers[k]);
  /* Only the lines that include headers are left out. */
  const char *body = c;
  while (!strncmp(body, "#include", 8))
    body = strchr(body, '\n') + 1;
  fputs(body, unit);
  fputs("#undef main\n", unit);
  for (unsigned k = 0; k < emitted; k++)
    fprintf(unit, "#undef f%u\n", k);
  for (unsigned k = 0; k < sizeof helpers / sizeof *helpers; k++)
    fprintf(unit, "#undef %s\n", helpers[k]);
  free(c);
}
static void write_source(const char *dir, const char *name, unsigned s) {
  char path[4096];
  snprintf(path, sizeof path, "%s/%" PRIu64 "/%s.ery", dir, number, name);
  FILE *f = fopen(path, "wb");
  if (!f || fwrite(text[s], 1, length[s], f) != length[s] || fclose(f))
    fatal("cannot write a source");
}
static FILE *open_unit(const char *dir, unsigned k, const char *suffix) {
  char path[4096];
  snprintf(path, sizeof path, "%s/unit%u.%s", dir, k, suffix);
  FILE *f = fopen(path, "wb");
  if (!f)
    fatal("cannot write a unit");
  return f;
}
int main(int argc, char **argv) {
  if (argc != 6) {
    fprintf(stderr, "usage: scalar FIRST COUNT DIR UNITS HOSTED\n");
    return 2;
  }
  uint64_t first = strtoull(argv[1], NULL, 10);
  uint64_t count = strtoull(argv[2], NULL, 10);
  const char *dir = argv[3];
  unsigned units = (unsigned)strtoul(argv[4], NULL, 10), trapping = 0,
           native = 0, followed = 0, several = 0, skipped = 0;
  uint64_t hosted = strtoull(argv[5], NULL, 10);
#if RUNS_NATIVE
  static Loaded loaded;
#endif
  FILE *unit = NULL, *want = NULL;
  static struct {
    uint64_t id;
    char want[48];
  } table[1 << 16];
  size_t rows = 0;
  if (!units || count / units >= 1 << 16)
    return 2;
  signal(SIGSEGV, crashed);
  signal(SIGILL, crashed);
  signal(SIGTRAP, crashed);
  signal(SIGFPE, crashed);
  signal(SIGBUS, crashed);
  for (uint64_t k = 0; k < count; k++) {
    number = first + k;
    seed = number * UINT64_C(0x9e3779b97f4a7c15) + 12345;
    uint64_t none[8] = {0}, value;
    /* A program too long for the evaluator gives way to the next one that the
       same seed makes. */
    for (;; skipped++) {
      generate();
      trap_code = steps = 0;
      exhausted = false;
      value = invoke(nfuncs - 1, none, 0);
      if (!exhausted)
        break;
    }
    Source sources[SOURCES];
    static const char *const names[] = {"root", "m1", "m2", "m3"};
    for (unsigned s = 0; s < nsources; s++)
      sources[s] =
          (Source){names[s], (const unsigned char *)text[s], length[s]};
    Error e = {0};
    Program *p = compile_modules(sources, nsources, &e);
    if (!p) {
      fprintf(stderr, "E%u %u %u in %u: %s\n", e.code, e.at.start, e.at.end,
              e.source, e.message);
      fatal("rejected");
    }
    uint64_t got = 0;
    bool ok = evaluate(p, &got, &e);
    if (trap_code ? ok || e.code != trap_code || e.at.start != trap_at.start ||
                        e.at.end != trap_at.end || e.source != trap_source
                  : !ok || got != value)
      fatal("the interpreter disagrees");
    char expected[48];
    int n = trap_code ? snprintf(expected, sizeof expected, "E%u %u %u",
                                 trap_code, trap_at.start, trap_at.end)
                      : snprintf(expected, sizeof expected, "%" PRIu64, value);
    if (trap_code && trap_source) {
      unsigned m = 0;
      while (module_source(p, m) != trap_source)
        m++;
      snprintf(expected + n, sizeof expected - (size_t)n, " m%u", m);
    }
    trapping += trap_code != 0;
    several += nsources > 1;
    Object object;
    if (!emit_once(p, find_target("x86_64-linux"), &object, &e)) {
      fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end,
              e.message);
      fatal("no native code");
    }
#if RUNS_NATIVE
    if (!run_load(&loaded, &object, NULL, 0))
      fatal("cannot map the code");
    Outcome o = run_call(&loaded, loaded.entry[loaded.functions - 1], none);
    unsigned source = o.module ? module_source(p, o.module - 1) : 0;
    if (o.trapped != (trap_code != 0) || o.broken ||
        (o.trapped ? o.code != trap_code || o.start != trap_at.start ||
                         o.end != trap_at.end || source != trap_source
                   : o.value != value)) {
      fprintf(stderr, "expected %s, got %" PRIu64 " E%u %u %u m%u, broken %u\n",
              expected, o.value, o.code, o.start, o.end, o.module, o.broken);
      fatal("native code disagrees");
    }
    native++;
#endif
    if (number % 10 == 0) { /* and for ARM64, on every host */
      snprintf(expected + strlen(expected), 2, "\n");
      const char *why = arm64_differs(p, expected, 0);
      if (why) {
        fprintf(stderr, "expected %s: %s\n", expected, why);
        fatal("the code for ARM64 disagrees");
      }
      expected[strcspn(expected, "\n")] = 0;
      followed++;
    }
    /* The functions that the object names, the trap routine and the entry. */
    uint64_t table_at = 0, symbols = 0;
    for (unsigned b = 8; b-- > 0;)
      table_at = table_at << 8 | object.bytes[40 + b];
    for (unsigned b = 8; b-- > 0;)
      symbols = symbols << 8 | object.bytes[table_at + 192 + 32 + b];
    emitted = (unsigned)(symbols / 24) - 3;
    free_object(&object);
    if (!unit) {
      unit = open_unit(dir, (unsigned)(k * units / count), "c");
      fputs(prelude, unit);
      rows = 0;
    }
    emit_unit(unit, p);
    release(p);
    table[rows].id = number;
    strcpy(table[rows++].want, expected);
    if (k + 1 == count || k * units / count != (k + 1) * units / count) {
      fputs("static const struct{unsigned id;int(*run)(void);const "
            "char*want;}all[]={\n",
            unit);
      for (size_t r = 0; r < rows; r++)
        fprintf(unit, "{%" PRIu64 ",p%" PRIu64 ",\"%s\"},\n", table[r].id,
                table[r].id, table[r].want);
      fputs("};\n", unit);
      fputs(coda, unit);
      if (ferror(unit) || fclose(unit))
        fatal("cannot write a unit");
      unit = NULL;
    }
    if (k < hosted) {
      for (unsigned s = 0; s < nsources; s++)
        write_source(dir, s ? names[s] : "main", s);
      char path[4096];
      snprintf(path, sizeof path, "%s/%" PRIu64 "/expected", dir, number);
      want = fopen(path, "wb");
      if (!want || fprintf(want, "%s\n", expected) < 0 || fclose(want))
        fatal("cannot write a result");
    }
  }
  printf("checked %" PRIu64 " programs, native %u, trapping %u, of several "
         "modules %u, replaced %u, followed for arm64 %u\n",
         count, native, trapping, several, skipped, followed);
  return 0;
}
