#ifndef INFER_H
#define INFER_H
#include "ir/internal.h"
/* A term is what the frontend knows about a type: a type from ir/internal.h, or
   OPEN plus a variable. Terms never reach EryIR.

   Each unannotated parameter and result has one variable, numbered by its
   function and position, so a signature needs no storage of its own. A variable
   stands for a set of candidate types that constraints only narrow. VIEW stands
   for element storage passed by loan. Whether the loan is shared or exclusive
   is an access mode, decided by use and not by unification. */
enum { OPEN = 8, RESULT = ARGS, VARIABLES = FUNCS * (ARGS + 1) };
enum { SCALAR = 1 << U64 | 1 << BOOL, ANY = SCALAR | 1 << VIEW };
typedef struct {
  /* A representative holds its candidates above CANDIDATES, any other variable
     the index of one nearer to its representative. */
  uint16_t cell[VARIABLES];
  bool used;
} Types;
/* Opens a variable for a position: a parameter, or RESULT. */
uint16_t variable(Types *, unsigned function, unsigned position,
                  unsigned candidates);
uint16_t term_of(unsigned function, unsigned position);
/* The type if it is decided, otherwise a representative variable. */
uint16_t settle(Types *, uint16_t term);
/* The type if it is decided, otherwise 0. */
unsigned char decided(Types *, uint16_t term);
bool possible(Types *, uint16_t term, unsigned type);
/* Each adds one constraint and is false if no candidate would remain. */
bool constrain(Types *, uint16_t term, unsigned candidates);
bool unify(Types *, uint16_t, uint16_t);
/* Writes every type the frontend left as 0 into the IR in one pass. False, with
   the declaration, at the first position with more than one candidate. */
bool elaborate(Types *, IR *, Span *);
#endif
