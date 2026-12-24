/* Loans of ranges of one storage, by enumeration. Random bounds are compiled in
   a call that is lent up to four windows. A model with dense linear forms says
   which calls must be accepted, and for every accepted call each assignment of
   small values that gives valid ranges must keep exclusive ranges disjoint.

   separate CASES */
#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>
/* Variables: two parameters, a slot, what it held before its last store, a name
   for a quotient and one for a product. Every product written in a bound is a
   number of its own. */
enum { N, K, SLOT, OLD, HALF, NAMED, VARIABLES, PRODUCTS = 128 };
enum { ATOMS = VARIABLES + PRODUCTS, NODES = 1024, WINDOWS = 4, LENGTH = 9 };
typedef struct {
  char op; /* + - * v c */
  unsigned a, b, value;
} Node;
typedef struct {
  int constant, of[ATOMS];
} Form;
typedef struct {
  int low, high; /* NODES when it is not written */
  bool write;
} Window;
static Node nodes[NODES];
static unsigned used, products;
static char text[4096];
static uint64_t seed = 29;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
static void fatal(const char *what) {
  fprintf(stderr, "separate: %s\n%s\n", what, text);
  exit(1);
}
static void say(const char *s) {
  if (strlen(text) + strlen(s) >= sizeof text)
    fatal("source too long");
  strcat(text, s);
}
static int leaf(char op, unsigned value) {
  if (used == NODES)
    fatal("out of nodes");
  nodes[used] = (Node){.op = op, .value = value};
  return (int)used++;
}
static int both(char op, int a, int b) {
  if (used == NODES || products == PRODUCTS)
    fatal("out of nodes");
  nodes[used] = (Node){.op = op, .a = (unsigned)a, .b = (unsigned)b};
  if (op == '*')
    nodes[used].value = products++;
  return (int)used++;
}
static int expression(unsigned depth) {
  if (!depth || !pick(3))
    return pick(3) ? leaf('v', pick(VARIABLES)) : leaf('c', pick(4));
  int a = expression(depth - 1), b = expression(depth - 1);
  return both("+++--*"[pick(6)], a, b);
}
static int clone(int x) {
  Node n = nodes[x];
  return n.op == 'v' || n.op == 'c'
             ? leaf(n.op, n.value)
             : both(n.op, clone((int)n.a), clone((int)n.b));
}
static void show(int x) {
  static const char *const names[] = {"n", "k", "s", "o", "h", "p"};
  const Node *n = &nodes[x];
  char number[16];
  if (n->op == 'v') {
    say(names[n->value]);
  } else if (n->op == 'c') {
    snprintf(number, sizeof number, "%u", n->value);
    say(number);
  } else {
    say("(");
    show((int)n->a);
    say((char[]){n->op, 0});
    show((int)n->b);
    say(")");
  }
}
/* False when the checked arithmetic of the language would trap. */
static bool value(int x, const unsigned *v, unsigned *out) {
  const Node *n = &nodes[x];
  unsigned a, b;
  if (n->op == 'v' || n->op == 'c') {
    *out = n->op == 'v' ? v[n->value] : n->value;
    return true;
  }
  if (!value((int)n->a, v, &a) || !value((int)n->b, v, &b) ||
      (n->op == '-' && a < b))
    return false;
  *out = n->op == '+' ? a + b : n->op == '-' ? a - b : a * b;
  return true;
}
static void linear(int x, int sign, Form *f) {
  const Node *n = &nodes[x];
  if (n->op == 'c')
    f->constant += sign * (int)n->value;
  else if (n->op == 'v')
    f->of[n->value] += sign;
  else if (n->op == '*')
    f->of[VARIABLES + n->value] += sign;
  else {
    linear((int)n->a, sign, f);
    linear((int)n->b, n->op == '+' ? sign : -sign, f);
  }
}
/* What two bounds show: a high end is at or below a low end for every value of
   the variables. A low end that is not written is 0. */
static bool ordered(int a, int b) {
  Form f = {0};
  if (a == NODES)
    return false; /* the length, of which nothing is known */
  if (b != NODES)
    linear(b, 1, &f);
  linear(a, -1, &f);
  for (unsigned k = 0; k < ATOMS; k++)
    if (f.of[k] < 0)
      return false;
  return f.constant >= 0;
}
static bool accepted(const Window *w, unsigned n) {
  bool before[WINDOWS][WINDOWS] = {{false}};
  for (unsigned a = 0; a < n; a++)
    for (unsigned b = 0; b < n; b++)
      if (a != b)
        before[a][b] = ordered(w[a].high, w[b].low);
  for (unsigned via = 0; via < n; via++)
    for (unsigned a = 0; a < n; a++)
      for (unsigned b = 0; b < n; b++)
        before[a][b] |= before[a][via] && before[via][b];
  for (unsigned a = 0; a < n; a++)
    for (unsigned b = a + 1; b < n; b++)
      if ((w[a].write || w[b].write) && !before[a][b] && !before[b][a])
        return false;
  return true;
}
/* Every assignment of small values under which the call is reached. */
static unsigned long enumerate(const Window *w, unsigned n) {
  unsigned long reached = 0;
  for (unsigned c = 0; c < 6 * 6 * 6; c++) {
    unsigned v[VARIABLES] = {
        [N] = c % 6, [K] = c / 6 % 6, [SLOT] = c / 36, [OLD] = c / 6 % 6};
    v[HALF] = v[N] / 2;
    v[NAMED] = v[N] * v[K];
    unsigned low[WINDOWS], high[WINDOWS], a = 0;
    for (; a < n; a++) {
      low[a] = 0, high[a] = LENGTH;
      if ((w[a].low != NODES && !value(w[a].low, v, &low[a])) ||
          (w[a].high != NODES && !value(w[a].high, v, &high[a])) ||
          low[a] > high[a] || high[a] > LENGTH)
        break;
    }
    if (a < n)
      continue;
    reached++;
    for (a = 0; a < n; a++)
      for (unsigned b = a + 1; b < n; b++)
        for (unsigned at = 0; at < LENGTH; at++)
          if ((w[a].write || w[b].write) && at >= low[a] && at < high[a] &&
              at >= low[b] && at < high[b])
            fatal("lent an element twice");
  }
  return reached;
}
int main(int argc, char **argv) {
  if (argc != 2)
    fatal("usage");
  unsigned long cases = strtoul(argv[1], NULL, 10), taken = 0, reached = 0,
                chained = 0;
  for (unsigned long c = 0; c < cases; c++) {
    Window w[WINDOWS];
    unsigned n = 2 + pick(WINDOWS - 1);
    used = products = 0;
    /* Bounds repeat, or almost, often enough to be next to each other. */
    int bounds[WINDOWS + 1];
    for (unsigned k = 0; k <= n; k++)
      bounds[k] = k && pick(4) ? both('+', bounds[k - 1], expression(1))
                               : expression(2);
    for (unsigned k = 0; k < n; k++) {
      unsigned place = pick(4) ? k : pick(n);
      w[k].low = bounds[place];
      w[k].high = bounds[place + 1];
      if (!pick(8))
        w[k].low = expression(2);
      if (!pick(8))
        w[k].high = expression(2);
      if (!pick(10))
        w[k].low = NODES;
      if (!pick(10))
        w[k].high = NODES;
      w[k].write = pick(3);
    }
    for (unsigned k = n; k > 1; k--) {
      unsigned other = pick(k);
      Window swap = w[k - 1];
      w[k - 1] = w[other];
      w[other] = swap;
    }
    /* A product is a number of its own each time it is written. */
    for (unsigned k = 0; k < n; k++)
      for (int *x = &w[k].low; x; x = x == &w[k].low ? &w[k].high : NULL)
        if (*x != NODES)
          *x = clone(*x);
    *text = 0;
    say("fn w(");
    static const char *const letters[] = {"a", "b", "c", "d"};
    for (unsigned k = 0; k < n; k++) {
      say(letters[k]);
      say(w[k].write ? ":mut u64[]," : ":u64[],");
    }
    say("x:u64){}fn f(a:mut u64[],n:u64,k:u64,z:u64){let mut s=k let o=s s=z "
        "let h=n/2 let p=n*k "
        "w(");
    for (unsigned k = 0; k < n; k++) {
      say("a[");
      if (w[k].low != NODES)
        show(w[k].low);
      say("..");
      if (w[k].high != NODES)
        show(w[k].high);
      say("],");
    }
    say("0) s=0}fn main(){0}");
    Error e;
    Program *p = compile((const unsigned char *)text, strlen(text), &e);
    if (!p && e.code != 223)
      fatal("another refusal");
    if (p) {
      unsigned long times = enumerate(w, n);
      taken++;
      reached += times != 0;
      release(p);
    }
    if (accepted(w, n) != (p != NULL))
      fatal(p ? "accepted without a reason" : "refused in spite of a reason");
    /* Accepted only through a window between two others. */
    if (p && n > 2)
      for (unsigned a = 0; a < n; a++)
        for (unsigned b = a + 1; b < n; b++)
          if ((w[a].write || w[b].write) && !ordered(w[a].high, w[b].low) &&
              !ordered(w[b].high, w[a].low)) {
            chained++;
            a = n - 1;
            break;
          }
  }
  printf("calls %lu, accepted %lu, reached %lu, by way of a third window %lu\n",
         cases, taken, reached, chained);
  return taken > cases / 50 && reached > taken / 4 && chained ? 0 : 1;
}
