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
  TK_EQ,
  TK_NE,
  TK_LE,
  TK_GE,
  TK_AND,
  TK_OR,
  TK_BAD,
  SYMS = 2048
};
/* A visible name. type == 0 means unbound. index is a register, or a slot. */
typedef struct {
  unsigned char type;
  bool mut;
  uint16_t index;
} Bind;
/* Slots definitely initialized on the current path. */
typedef struct {
  uint64_t bits[SLOTS / 64];
} Init;
typedef struct {
  uint16_t reg;
  unsigned char type;
  Span at; /* first token of the expression */
} Value;
typedef struct {
  IR *ir;
  const unsigned char *src;
  Error *err;
  Span tok, names[SYMS];
  unsigned ns, kind;
  Bind bind[SYMS];
  unsigned scope[SYMS], nscope; /* names in declaration order */
  Init init;
  Function *fn;
  unsigned block;
  bool live;    /* the current point is reachable */
  bool pending; /* an identifier was consumed to look for '=' */
  unsigned pending_id;
  Span pending_at;
} Parser;
bool fail(Parser *, unsigned code, Span, const char *);
bool utf8(Parser *);
bool word(Parser *, const char *);
void advance(Parser *);
bool take(Parser *, unsigned);
bool need(Parser *, unsigned);
bool name(Parser *, unsigned *);
bool type(Parser *, unsigned char *);
bool push(Parser *, Inst, uint16_t *);
bool open_block(Parser *, Span);
void close_block(Parser *, unsigned term, unsigned value, Span);
bool initialized(const Parser *, unsigned);
void initialize(Parser *, unsigned);
bool new_slot(Parser *, unsigned char type, Span, uint16_t *);
bool store(Parser *, uint16_t slot, uint16_t value, Span);
bool expression(Parser *, Value *, unsigned depth);
#endif
