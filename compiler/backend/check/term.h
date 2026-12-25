#ifndef TERM_H
#define TERM_H
/* Values as terms, for one block at a time. Two values with one term are equal
   for every input. The converse does not hold: a value may have two terms that
   nothing here knows to be equal, and then code is refused. Private to the
   witness.

   All arithmetic is on 64 bits and wraps. A condition is a term too, for the
   value 0 or 1. The equalities used are those that the constructors below
   state, and these are trusted. */
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t Term; /* 0 is no term */
typedef enum {
  T_NAME = 1, /* something unknown, told apart by kind and number */
  T_CONSTANT,
  T_ADD,
  T_SUB,
  T_MUL,
  T_HIGH, /* the upper 64 bits of an unsigned product */
  T_UDIV,
  T_UREM,
  T_SDIV,
  T_SREM,
  T_AND,
  T_OR,
  T_XOR,
  T_NOT,
  T_NEG,
  T_SHL,
  T_SHR,
  T_SAR,
  T_SIGN, /* the sign of a value in all 64 bits */
  T_BYTE, /* a condition in the low byte, and anything above it */
  T_ZERO, /* + bytes kept: extended with zeros */
  T_EXTEND = T_ZERO + 8, /* + bytes kept: extended with the sign */
  T_AT = T_EXTEND + 8,   /* + the logarithm of the scale: an address, that is
                            a + b * scale + value */
  T_IS = T_AT + 4,       /* + a Condition */
  T_KINDS = T_IS + 16
} TermKind;
/* Each is even. The odd number after it is its negation. */
typedef enum {
  IS_EQUAL = 0,
  IS_BELOW = 2,    /* unsigned */
  IS_LESS = 4,     /* signed */
  IS_CARRY = 6,    /* of an addition */
  IS_ADD_OVER = 8, /* signed overflow, and so on */
  IS_SUB_OVER = 10,
  IS_HIGH = 12, /* an unsigned product needs more than 64 bits */
  IS_MUL_OVER = 14
} Condition;
/* What a name stands for. */
enum {
  NAME_VALUE = 1,
  NAME_RESULT,
  NAME_SAVED,
  NAME_WORD,    /* of an array that is being copied */
  NAME_ADDRESS, /* from here on addresses, of a value */
  NAME_MADE,    /* of a result */
  NAME_AREA     /* of an array in the frame */
};
typedef struct {
  uint32_t kind;
  Term a, b, next;
  uint64_t value;
  bool divides; /* dividing a by b with this quotient cannot fault */
} Node;
typedef struct {
  Node *node; /* from 1 */
  uint32_t *bucket, *used;
  uint32_t count, room, mask;
  bool full; /* a term did not fit, and every later answer is worthless */
} Terms;
void terms_clear(Terms *);
Term t_name(Terms *, unsigned kind, uint32_t number);
Term t_constant(Terms *, uint64_t);
Term t_make(Terms *, TermKind, Term a, Term b);
/* The value cut to its low bytes and extended again. */
Term t_extend(Terms *, Term, unsigned bytes, bool sign);
Term t_is(Terms *, Condition, Term a, Term b);
Term t_not(Terms *, Term condition);
/* Whether a value is not 0, as a condition. */
Term t_truth(Terms *, Term);
static inline bool is_constant(const Terms *t, Term x) {
  return x && t->node[x].kind == T_CONSTANT;
}
/* An address is a name or made from one by t_at, and nothing else is. No other
   term may be made from one: that is what keeps numbers and addresses apart. */
static inline bool is_address(const Terms *t, Term x) {
  if (!x)
    return false;
  const Node *n = &t->node[x];
  return (n->kind >= T_AT && n->kind < T_IS) ||
         (n->kind == T_NAME && n->value >> 32 >= NAME_ADDRESS);
}
/* base + index * scale + distance. No index is 0, and one that is known becomes
   a part of the distance. */
Term t_at(Terms *, Term base, Term index, unsigned scale, uint64_t distance);
/* Whether a condition of order is false whatever the values are. */
bool t_never(const Terms *, Term condition);
static inline bool is_condition(const Terms *t, Term x) {
  return x && t->node[x].kind >= T_IS;
}
#endif
