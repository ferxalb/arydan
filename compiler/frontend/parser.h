#ifndef PARSER_H
#define PARSER_H
#include "semantic/infer.h"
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
  TK_BAD,
  SYMS = 2048,
  INDEXED = 2 * SYMS /* a power of two, so the index is at most half full */
};
/* A visible name. type == 0 means unbound, and may be an open term. index is a
   register, or a slot. */
typedef struct {
  uint16_t type;
  bool mut;
  bool lend;      /* a parameter that may be lent exclusively or written */
  uint16_t index; /* register or slot */
  uint16_t root;  /* for a slice, the register whose storage it reads */
} Bind;
/* Slots definitely initialized on the current path. */
typedef struct {
  uint64_t bits[SLOTS / 64];
} Init;
typedef struct {
  uint16_t reg;
  uint16_t type;
  uint16_t root;    /* meaningful for a slice */
  bool lend, fresh; /* for a slice: of writable storage, made here */
  Span at;          /* first token of the expression */
} Value;
typedef struct {
  IR *ir;
  const unsigned char *src;
  Error *err;
  Span tok;
  unsigned ns, kind;
  unsigned nscope;
  uint64_t cells; /* fixed array elements made so far */
  Init init;
  Function *fn;
  unsigned block;
  bool live;    /* the current point is reachable */
  bool pending; /* an identifier was consumed to look for '=' */
  unsigned pending_id;
  Span pending_at;
  bool parsed; /* an element access was consumed to look for '=' */
  Value parsed_value;
  uint16_t open[NEST + 2]; /* regions around the current point */
  /* Storage read by the finished arguments of calls still being parsed. */
  unsigned nheld;
  uint16_t held[(NEST + 1) * ARGS];
  unsigned exclusive; /* parameters this function writes or lends, by bit */
  uint16_t returns;   /* result of the current function, which may be open */
  unsigned nopen;
  /* Large arrays last: parse clears only what precedes them. names and bind
     are written when a name is first seen, before any read. */
  Span names[SYMS];
  Bind bind[SYMS];
  uint16_t scope[SYMS];    /* names in declaration order */
  Types types;             /* cells are written when a variable opens */
  uint16_t index[INDEXED]; /* by name hash: symbol plus one, 0 empty */
} Parser;
/* name[index] or name[low..high], with the name already consumed. */
typedef struct {
  uint16_t base, index, high;
  bool slice, lend; /* lend: the storage is writable */
  uint16_t root;
  Span at; /* '[' for an index, '..' for a slice */
} Access;
bool fail(Parser *, unsigned code, Span, const char *);
bool utf8(Parser *);
bool word(Parser *, const char *);
void advance(Parser *);
bool take(Parser *, unsigned);
bool need(Parser *, unsigned);
bool name(Parser *, unsigned *);
bool type(Parser *, unsigned char *);
bool subscript(Parser *, unsigned id, Span, Access *, unsigned depth);
bool element(Parser *, const Access *, Span, Value *);
bool push(Parser *, Inst, uint16_t *);
bool open_block(Parser *, Span);
void close_block(Parser *, unsigned term, unsigned value, Span);
bool initialized(const Parser *, unsigned);
void initialize(Parser *, unsigned);
bool new_slot(Parser *, unsigned char type, Span, uint16_t *);
bool store(Parser *, uint16_t slot, uint16_t value, Span);
static inline bool is(Parser *p, const Value *v, uint16_t term) {
  return v->type == term || unify(&p->types, v->type, term);
}
void written(Parser *, unsigned root);
bool viewed(Parser *, unsigned root);
bool expression(Parser *, Value *, unsigned depth);
#endif
