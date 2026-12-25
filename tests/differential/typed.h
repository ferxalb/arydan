/* A generated typed program as a tree, and what the files around it share:
   typed_program.c makes one and writes its text, typed_run.c evaluates it, and
   typed_pairs.c writes the sweeps of 8-bit operands. typed.c compares. */
#ifndef TYPED_H
#define TYPED_H
#include "erydan/ery.h"
#include "mappings.h"
#include "wide.h"
#include <inttypes.h>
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
/* The program at hand, which only `program` writes. */
enum { SOURCE = 1 << 16 };
extern char written_text[SOURCE];
extern size_t length;
extern Record records[2];
extern unsigned backing, nvariants;
extern uint64_t variants[4];
extern Func funcs[HELPERS + 1];
extern unsigned nfuncs, sum_kind;
/* Every other program cannot trap, so its whole result is compared. */
extern bool safe;
/* What main folds into its result. */
extern Node *folds[VARS];
extern unsigned nfolds;
void program(uint64_t n);
void say(const char *format, ...);
_Noreturn void fatal(const char *what);
unsigned leaves(unsigned type);
/* Where a member begins among the leaves of its struct. */
unsigned leaf_offset(unsigned type, unsigned member);
/* How the last evaluation ended, which only `expect` writes. */
typedef struct {
  unsigned code, at, end;
  bool empty; /* the trap indexes an empty slice */
  Mappings maps;
} Ending;
extern Ending state;
void expect(char *out, size_t cap);
void save(const char *dir, unsigned n, const char *suffix, const char *data);
void exhaustive(const char *dir);
#endif
