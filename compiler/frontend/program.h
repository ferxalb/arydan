#ifndef PROGRAM_H
#define PROGRAM_H
/* What lives for one program and outlasts the parser of each module: the
   sources, what every module declares, the generic functions and the instances
   made of them. Only the frontend includes this. */
#include "semantic/names.h"
/* A generic function. Its body is read once for each instance. */
typedef struct {
  unsigned module;
  unsigned item; /* its place in the module: it sees only what is before */
  Span name;     /* in the module's source; reading starts here */
  unsigned arity;
  unsigned open;    /* parameters without a type, by bit: they make the key */
  unsigned windows; /* those that can be slices, by bit: open or T[] */
  bool shared;
  uint64_t callable; /* earlier functions of the module whose types were all
                        decided where the generic is declared, by ordinal */
} Generic;
/* One generic with the types of its open parameters. `elem` is set for a slice
   (VIEW) and an owned buffer (HEAP). */
typedef struct {
  unsigned generic;
  unsigned char type[ARGS], elem[ARGS];
  unsigned function;
} Instance;
typedef struct {
  IR *ir;
  const Source *source;
  unsigned given; /* sources of the caller, which the library follows */
  Source *joined; /* both, if a module imports any of it */
  Error *err;
  Names names;
  Scope *scope; /* one per module, in dependency order */
  Generic *generic;
  unsigned ngeneric, cgeneric;
  Instance *instance;
  unsigned ninstance, cinstance;
  /* Budgets of the whole program. */
  unsigned members; /* scalar members of struct registers and slots */
  uint64_t cells;   /* fixed array elements */
  unsigned nest;    /* instances being read inside one another */
  bool open;        /* some type was decided after its instruction was made */
} Frontend;
/* How far the program has been built. Reading a module or a function again
   starts from here. Names keep their identities, as the same source names the
   same things again. */
typedef struct {
  unsigned nf, count, nb, ns, nr, main_id, terms;
  unsigned nt, nfields, nvariants, noperands;
  unsigned items; /* of the module being read */
  unsigned ngeneric, ninstance, members;
  uint64_t cells;
} Mark;
Mark mark(const Frontend *, unsigned module);
void rewind_to(Frontend *, unsigned module, const Mark *);
/* Whether a type of this module is one that only it can name. */
bool hidden(const Frontend *, unsigned type, unsigned module);
/* link.c: orders the sources so that each imports only earlier ones, and makes
   their scopes. */
bool link_modules(Frontend *, unsigned count);
/* lexer.c: what imports() reads, with the modules of the library. */
bool head_imports(const unsigned char *, size_t, Span names[MODULES],
                  bool standard[MODULES], unsigned *count, Error *);
#endif
