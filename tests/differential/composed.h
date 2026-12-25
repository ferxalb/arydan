/* A generated program whose structs own buffers, as a tree, and the state of
   its evaluation. The generator in compose.c makes the first, composed.c runs
   it. */
#ifndef COMPOSED_H
#define COMPOSED_H
#include "erydan/ery.h"
#include "mappings.h"
/* What a variable is: a buffer, a struct with one or a struct with that struct
   and two more. A value is its buffers in the order of declaration and its
   numbers. */
enum { BUFFER_, LEAF, PAIR, KINDS };
enum { PARTS = 3, NUMBERS = 2, CAP = 9, OWNERS = 64, ALLOCATIONS = 4096 };
static const unsigned parts[KINDS] = {1, 1, 3};
enum {
  MAKE_,    /* let mut x = a new value */
  RENEW,    /* x = a new value */
  TAKE,     /* let mut x = move(y) */
  PUT,      /* x = move(y), also of itself */
  WRAP,     /* let mut x = a struct made of owners there are */
  REPLACE_, /* x.part = a new buffer */
  GIVE,     /* x.part = move(y) */
  RETAG,    /* x = retag(move(y), k) */
  REFIT,    /* x = refit(move(y), move(z)) */
  END,      /* end(move(x)) */
  MEASURE,  /* t = t + measure(move(x)) */
  NUMBER,   /* x.tag = ... */
  READ_NUMBER,
  STORE_,
  READ,
  LENGTH,
  SUM,
  MIX,  /* two ranges of one buffer */
  JOIN, /* buffers of one struct */
  EITHER,
  LEAVE, /* a block that ends in a return */
  LOOP,
  REGION,
  PROBE, /* a buffer near the budget */
  BOOM
};
enum { M = 1000003 };
typedef struct Node Node;
struct Node {
  int kind;
  unsigned type, x, y, z, part;
  unsigned at[PARTS], end[PARTS]; /* of each allocation, or of the trap */
  uint64_t size[PARTS], k,
      held;              /* what is owned after a join, or on entry to a loop */
  bool literal;          /* the index is k and not (t + k) % len */
  unsigned rem, rem_end; /* that '%' */
  Node *body, *other, *next;
};
/* A buffer is a value, and a struct is its buffers. */
typedef struct {
  uint64_t cell[CAP], n;
} Buffer;
typedef struct {
  Buffer part[PARTS];
  uint64_t number[NUMBERS];
} Value;
typedef struct {
  Value o[OWNERS];
  const unsigned *type_of; /* the type of each owner */
  uint64_t held, live, t, order;
  bool done;
  unsigned code, at, end;
  unsigned allocations, releases, at_of[ALLOCATIONS], end_of[ALLOCATIONS];
  Mappings maps;
} State;
/* False if the program ends in a trap, which `code`, `at` and `end` name. */
bool run(State *s, const Node *n);
/* Ends a scope or a path: only these are still owned. */
void only(State *s, uint64_t keep);
void fatal(const char *what);
#endif
