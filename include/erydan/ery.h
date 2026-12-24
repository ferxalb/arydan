#ifndef ERY_H
#define ERY_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
enum {
  BYTES = 65536,
  TERMS = 1024,
  OPS = 3072,
  FUNCS = 64,
  ARGS = 8,
  WORK = 100000,
  BLOCKS = 1024,
  SLOTS = 4096,
  NEST = 32,
  REGIONS = 64,         /* region blocks per file */
  ARRAY_CELLS = 4096,   /* fixed array elements per file */
  HEAP_CELLS = 1 << 20, /* live buffer elements, part of program meaning */
  ALLOCS = 4096,        /* live buffer allocations, part of program meaning */
  FUEL = 10000000,      /* interpreter only, not part of program meaning */
  TYPES = 64,           /* struct and enum declarations per file */
  FIELDS = 256,         /* struct fields per file */
  MEMBERS = 32,         /* fields per struct */
  VARIANTS = 256,       /* enum variants per file */
  TYPE_NEST = 8,        /* structs within structs */
  AGG_BYTES = 256,      /* bytes of one struct */
  AGG_CELLS = 16384,    /* scalar members of all struct registers and slots */
  OPERANDS = TERMS      /* struct construction operands per file */
};
typedef struct {
  unsigned start, end;
} Span;
typedef struct {
  unsigned code;
  Span at;
  const char *message;
} Error;
typedef struct Program Program;
Program *compile(const unsigned char *, size_t, Error *);
void release(Program *);
Span entry(const Program *);
unsigned terms(const Program *);
/* How a call uses an argument. Scalars are copied. A slice is a loan of the
   caller's elements for the length of the call. An owned buffer, or a struct
   that has some, is given to the callee for good. */
typedef enum {
  ACCESS_COPY,
  ACCESS_SHARED,
  ACCESS_EXCLUSIVE,
  ACCESS_MOVE
} AccessMode;
/* A type as the source spells it: a built-in name, or the span of the name of
   a declared type. The result of a function that returns nothing is "()", which
   no source can spell. */
typedef struct {
  const char *builtin; /* NULL for a declared type */
  Span declared;
  bool slice; /* elements of this type: a window, or an owned buffer */
  bool owned; /* an owned buffer, or a struct that has some */
} TypeName;
typedef struct {
  Span name;
  TypeName type;
  AccessMode access;
  bool inferred; /* not written in the source */
} Parameter;
typedef struct {
  Span name;
  unsigned arity;
  Parameter parameters[ARGS];
  TypeName returns;
  bool returns_inferred;
} Signature;
unsigned functions(const Program *);
Signature signature(const Program *, unsigned function); /* in source order */
bool evaluate(const Program *, uint64_t *, Error *);
bool emit_c(const Program *, FILE *);
/* Experimental System V AMD64 assembly body for a validated main. */
bool emit_x64_body(const Program *, FILE *);
#endif
