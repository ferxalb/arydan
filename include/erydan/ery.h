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
  WORK = 100000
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
bool evaluate(const Program *, uint64_t *, Error *);
bool emit_c(const Program *, FILE *);
#endif
