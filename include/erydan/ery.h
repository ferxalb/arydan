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
  HEAP_CELLS = 1 << 20, /* live region elements, part of program meaning */
  ALLOCS = 4096,        /* live region allocations, part of program meaning */
  FUEL = 10000000       /* interpreter only, not part of program meaning */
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
   caller's elements for the length of the call. */
typedef enum { ACCESS_COPY, ACCESS_SHARED, ACCESS_EXCLUSIVE } AccessMode;
typedef struct {
  Span name;
  const char *type; /* "u64", "bool" or "u64[]" */
  AccessMode access;
  bool inferred; /* not written in the source */
} Parameter;
typedef struct {
  Span name;
  unsigned arity;
  Parameter parameters[ARGS];
  const char *returns;
  bool returns_inferred;
} Signature;
unsigned functions(const Program *);
Signature signature(const Program *, unsigned function); /* in source order */
bool evaluate(const Program *, uint64_t *, Error *);
bool emit_c(const Program *, FILE *);
#endif
