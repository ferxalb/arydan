#ifndef PARSER_H
#define PARSER_H
#include "ir/internal.h"
enum {
  TK_ID = 256,
  TK_NUM,
  TK_ARROW,
  TK_FN,
  TK_LET,
  TK_MUT,
  TK_IF,
  TK_ELSE,
  TK_WHILE,
  TK_RETURN,
  TK_TRUE,
  TK_FALSE,
  TK_REGION,
  TK_ALLOC,
  TK_ARRAY,
  TK_LEN,
  TK_COPY,
  TK_DOTS,
  TK_EQ,
  TK_NE,
  TK_LE,
  TK_GE,
  TK_AND,
  TK_OR,
  TK_SHL,
  TK_SHR,
  TK_PATH, /* :: */
  TK_BAD,
  SYMS = 2048,
  INDEXED = 2 * SYMS /* a power of two, so the index is at most half full */
};
/* A visible name. type == 0 means unbound. index is a register, or a slot.
   nominal is the declared type this name spells, which no value may reuse. */
typedef struct {
  unsigned char type;
  bool mut;
  unsigned char elem, nominal;
  uint16_t index; /* register or slot */
  uint16_t root;  /* for a VIEW, the register whose storage it reads */
} Bind;
/* Slots definitely initialized on the current path. */
typedef struct {
  uint64_t bits[SLOTS / 64];
} Init;
typedef struct {
  uint16_t reg;
  unsigned char type, elem;
  uint16_t root; /* meaningful for a VIEW */
  Span at;       /* first token of the expression */
} Value;
typedef struct {
  IR *ir;
  const unsigned char *src;
  Error *err;
  Span tok;
  unsigned ns, kind;
  unsigned nscope;
  unsigned members; /* scalar members of struct registers and slots */
  uint64_t cells;   /* fixed array elements made so far */
  Init init;
  Function *fn;
  unsigned block;
  bool live;    /* the current point is reachable */
  bool pending; /* an identifier was consumed to look for '=' */
  unsigned pending_id;
  unsigned naming; /* symbol plus one of the let whose initializer is read */
  Span pending_at;
  bool parsed; /* an access was consumed to look for '=' */
  Value parsed_value;
  uint16_t open[NEST + 2]; /* regions around the current point */
  unsigned nopen;
  /* Large arrays last: parse clears only what precedes them. names and bind
     are written when a name is first seen, before any read, and a layout when
     its type is declared. */
  Span names[SYMS];
  Bind bind[SYMS];
  unsigned scope[SYMS];    /* names in declaration order */
  uint16_t index[INDEXED]; /* by name hash: symbol plus one, 0 empty */
  Layout layout;
} Parser;
/* name[index] or name[low..high], with the name already consumed. */
typedef struct {
  uint16_t base, index, high;
  bool slice;
  unsigned char elem;
  uint16_t root;
  Span at; /* '[' for an index, '..' for a slice */
} Access;
/* name.field.field, with the name already consumed. */
typedef struct {
  unsigned n;
  uint16_t member[TYPE_NEST];
  unsigned char type[TYPE_NEST + 1]; /* of the name, then of each field */
} Path;
bool fail(Parser *, unsigned code, Span, const char *);
bool utf8(Parser *);
bool word(Parser *, const char *);
void advance(Parser *);
unsigned numeral(Parser *, unsigned start, unsigned letter);
bool take(Parser *, unsigned);
bool need(Parser *, unsigned);
bool name(Parser *, unsigned *);
/* The type the current identifier spells, or 0. Consumes nothing. */
unsigned type_here(Parser *);
bool type(Parser *, unsigned char *);
/* Value of the current TK_NUM token. suffix is 0 without one. False when the
   magnitude exceeds 64 bits. */
bool number_value(const Parser *, Span, uint64_t *, unsigned char *suffix);
bool subscript(Parser *, unsigned id, Span, Access *, unsigned depth);
bool element(Parser *, const Access *, Span, Value *);
bool path(Parser *, unsigned id, Span, Path *);
bool path_value(Parser *, unsigned id, Span, const Path *, unsigned steps,
                Value *);
bool push(Parser *, Inst, uint16_t *);
bool open_block(Parser *, Span);
void close_block(Parser *, unsigned term, unsigned value, Span);
bool initialized(const Parser *, unsigned);
void initialize(Parser *, unsigned);
bool new_slot(Parser *, unsigned char type, Span, uint16_t *);
bool store(Parser *, uint16_t slot, uint16_t value, Span);
bool expression(Parser *, Value *, unsigned depth);
#endif
