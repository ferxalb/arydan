/* One node for each term, found by hashing. */
#include "backend/check/term.h"
#include "backend/check/reciprocal.h"
#include <stddef.h>
void terms_clear(Terms *t) {
  for (uint32_t k = 1; k <= t->count; k++)
    t->bucket[t->used[k]] = 0;
  t->count = 0;
}
static Term intern(Terms *t, uint32_t kind, Term a, Term b, uint64_t value) {
  uint64_t h = (kind * UINT64_C(0x9e3779b97f4a7c15)) ^
               ((uint64_t)a << 32 | b) * UINT64_C(0xbf58476d1ce4e5b9) ^
               value * UINT64_C(0x94d049bb133111eb);
  uint32_t at = (uint32_t)(h >> 32 ^ h) & t->mask;
  for (Term x = t->bucket[at]; x; x = t->node[x].next) {
    const Node *n = &t->node[x];
    if (n->kind == kind && n->a == a && n->b == b && n->value == value)
      return x;
  }
  if (t->count == t->room) {
    t->full = true;
    return 0;
  }
  Term x = ++t->count;
  t->node[x] = (Node){kind, a, b, t->bucket[at], value, false};
  t->bucket[at] = x;
  t->used[x] = at;
  return x;
}
Term t_name(Terms *t, unsigned kind, uint32_t number) {
  return intern(t, T_NAME, 0, 0, (uint64_t)kind << 32 | number);
}
Term t_constant(Terms *t, uint64_t v) { return intern(t, T_CONSTANT, 0, 0, v); }
static bool holds(const Terms *t, Term x, uint64_t v) {
  return is_constant(t, x) && t->node[x].value == v;
}
/* The exponent of a power of two above 1, or 0. */
static unsigned power(const Terms *t, Term x) {
  uint64_t v = is_constant(t, x) ? t->node[x].value : 0;
  unsigned k = 0;
  if (v < 2 || v & (v - 1))
    return 0;
  while (v >> k != 1)
    k++;
  return k;
}
/* The constant that x is multiplied by in the upper half of a product. */
static bool scaled(const Terms *t, Term h, Term x, uint64_t *m) {
  const Node *n = &t->node[h];
  Term other = n->a == x ? n->b : n->b == x ? n->a : 0;
  if (n->kind != T_HIGH || !is_constant(t, other))
    return false;
  *m = t->node[other].value;
  return true;
}
/* What a shift by s of this term divides, and by what, or 0. The upper half h
   of x * m is one form. The other is (x - h) / 2 + h, for a multiplier with a
   bit more. That is (x + h) / 2, since h is at most x, and x + h is the upper
   half of x * (2^64 + m), which may have a bit too many for a register. */
static Term divided(const Terms *t, Term of, uint64_t s, uint64_t *d) {
  const Node *n = &t->node[of];
  uint64_t m;
  if (s > 63)
    return 0;
  if (n->kind == T_HIGH) {
    Term x = is_constant(t, n->b) ? n->a : n->b;
    *d = scaled(t, of, x, &m) ? reciprocal_divisor(64, m, false, (unsigned)s)
                              : 0;
    return *d ? x : 0;
  }
  if (n->kind != T_ADD)
    return 0;
  for (unsigned k = 0; k < 2; k++) {
    Term h = k ? n->a : n->b;
    const Node *half = &t->node[k ? n->b : n->a];
    if (half->kind != T_SHR || !holds(t, half->b, 1))
      continue;
    const Node *rest = &t->node[half->a];
    if (rest->kind != T_SUB || rest->b != h || !scaled(t, h, rest->a, &m))
      continue;
    *d = reciprocal_divisor(64, m, true, (unsigned)s + 1);
    return *d ? rest->a : 0;
  }
  return 0;
}
/* What two constants make, for sums and differences, by which the lengths of
   windows are known, and for the operations by which one quotient may be
   reached in two ways: with both known the magic number below could be taken
   for the dividend. */
static bool folds(const Terms *t, TermKind kind, Term a, Term b, uint64_t *v) {
  if (!is_constant(t, a) || !is_constant(t, b))
    return false;
  uint64_t x = t->node[a].value, y = t->node[b].value;
  if (kind == T_HIGH)
    *v = upper_product(x, y);
  else if (kind == T_ADD)
    *v = x + y;
  else if (kind == T_SUB)
    *v = x - y;
  else if (kind == T_SHR && y < 64)
    *v = x >> y;
  else if (kind == T_UDIV && y)
    *v = x / y;
  else
    return false;
  return true;
}
Term t_make(Terms *t, TermKind kind, Term a, Term b) {
  if (!a || is_address(t, a) || is_address(t, b))
    return 0;
  if (!b && kind != T_NOT && kind != T_NEG && kind != T_SIGN && kind != T_BYTE)
    return 0;
  uint64_t v;
  if (folds(t, kind, a, b, &v)) {
    Term x = t_constant(t, v);
    if (x)
      t->node[x].divides = true; /* unsigned, and not by 0 */
    return x;
  }
  if (kind == T_SUB && holds(t, b, 0))
    return a;
  switch (kind) {
  case T_XOR:
    if (is_condition(t, a) && holds(t, b, 1))
      return t_not(t, a);
    if (is_condition(t, b) && holds(t, a, 1))
      return t_not(t, b);
    /* fallthrough */
  case T_ADD:
  case T_MUL:
  case T_HIGH:
  case T_AND:
  case T_OR:
    if (a > b) {
      Term swap = a;
      a = b;
      b = swap;
    }
    if (kind == T_MUL && (holds(t, a, 1) || holds(t, b, 1)))
      return holds(t, a, 1) ? b : a;
    break;
  case T_SHL: /* a product too, as code has one for the other */
    if (is_constant(t, b) && t->node[b].value < 64)
      return t_make(t, T_MUL, a,
                    t_constant(t, UINT64_C(1) << t->node[b].value));
    break;
  case T_UDIV:
    if (power(t, b))
      return t_make(t, T_SHR, a, t_constant(t, power(t, b)));
    break;
  case T_UREM:
    if (power(t, b))
      return t_make(t, T_AND, a, t_constant(t, t->node[b].value - 1));
    if (is_constant(t, b) && t->node[b].value > 1)
      return t_make(t, T_SUB, a, t_make(t, T_MUL, t_make(t, T_UDIV, a, b), b));
    break;
  case T_SHR: {
    Term d = is_constant(t, b) ? divided(t, a, t->node[b].value, &v) : 0;
    if (d)
      return t_make(t, T_UDIV, d, t_constant(t, v));
    break;
  }
  default:
    break;
  }
  return intern(t, kind, a, b, 0);
}
Term t_extend(Terms *t, Term x, unsigned bytes, bool sign) {
  if (!x || is_address(t, x))
    return 0;
  if (bytes == 1 && !sign && t->node[x].kind == T_BYTE)
    return t->node[x].a;
  return intern(t, (sign ? T_EXTEND : T_ZERO) + bytes, x, 0, 0);
}
Term t_not(Terms *t, Term c) {
  if (!is_condition(t, c))
    return 0;
  const Node *n = &t->node[c];
  return intern(t, T_IS + ((n->kind - T_IS) ^ 1), n->a, n->b, 0);
}
Term t_is(Terms *t, Condition c, Term a, Term b) {
  if (!a || !b || is_address(t, a) || is_address(t, b))
    return 0;
  if (c == IS_EQUAL) {
    if (is_condition(t, a) && holds(t, b, 0))
      return t_not(t, a);
    if (is_condition(t, b) && holds(t, a, 0))
      return t_not(t, b);
  }
  if (a > b && c != IS_BELOW && c != IS_LESS && c != IS_SUB_OVER) {
    Term swap = a;
    a = b;
    b = swap;
  }
  /* x * k has an upper half exactly if x is above what 2^64 - 1 has room for k
     times, and code may ask either. */
  bool left = is_constant(t, a), right = is_constant(t, b);
  if (c == IS_HIGH && left != right) {
    Term k = right ? b : a, x = right ? a : b;
    if (t->node[k].value)
      return t_is(t, IS_BELOW, t_constant(t, UINT64_MAX / t->node[k].value), x);
  }
  /* Of two constants only the answer counts, as it can be asked in more than
     one way: 0 < 1 stands for yes and 0 < 0 for no. */
  if ((c == IS_HIGH || c == IS_BELOW) && left && right) {
    const uint64_t x = t->node[a].value, y = t->node[b].value;
    const bool yes = c == IS_BELOW ? x < y : upper_product(x, y) != 0;
    a = t_constant(t, 0);
    b = t_constant(t, yes);
    c = IS_BELOW;
    if (!a || !b)
      return 0;
  }
  return intern(t, T_IS + (uint32_t)c, a, b, 0);
}
Term t_at(Terms *t, Term base, Term index, unsigned scale, uint64_t distance) {
  if (!is_address(t, base) || is_address(t, index))
    return 0;
  if (is_constant(t, index)) {
    distance += t->node[index].value * scale;
    index = 0;
  }
  /* An address is a number modulo 2^64, so what is added to the index can be
     added to the distance instead, whether the sum wrapped or not. */
  while (index) {
    const Node *i = &t->node[index];
    if (i->kind == T_ADD && is_constant(t, i->a)) {
      distance += t->node[i->a].value * scale;
      index = i->b;
    } else if ((i->kind == T_ADD || i->kind == T_SUB) && is_constant(t, i->b)) {
      const uint64_t by = t->node[i->b].value * scale;
      distance += i->kind == T_ADD ? by : 0 - by;
      index = i->a;
    } else
      break;
  }
  if (!index && !distance)
    return base;
  unsigned k = 0;
  while (index && scale >> k > 1)
    k++;
  return intern(t, T_AT + k, base, index, distance);
}
bool t_never(const Terms *t, Term c) {
  if (!is_condition(t, c))
    return false;
  const Node *n = &t->node[c];
  uint32_t is = n->kind - T_IS;
  uint64_t x = t->node[n->a].value, y = t->node[n->b].value;
  if (is_constant(t, n->a) && is_constant(t, n->b))
    return is == IS_BELOW ? x >= y : is == (IS_BELOW ^ 1) && x < y;
  return is == IS_BELOW && (n->a == n->b || (is_constant(t, n->b) && !y));
}
Term t_truth(Terms *t, Term x) {
  return is_condition(t, x) ? x
                            : t_not(t, t_is(t, IS_EQUAL, x, t_constant(t, 0)));
}
