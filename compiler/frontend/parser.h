#ifndef PARSER_H
#define PARSER_H
#include "semantic/infer.h"
#include <string.h>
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
  INDEXED = 2 * SYMS, /* a power of two, so the index is at most half full */
  /* Owned buffers visible at once. Every one but a parameter costs an atom. */
  OWNERS = TERMS + ARGS
};
/* A visible name. type == 0 means unbound, and may be an open term, as may
   elem. index is a register, or a slot. nominal is the declared type this name
   spells, which no value may reuse. */
typedef struct {
  uint16_t type, elem;
  uint16_t index; /* register or slot */
  uint16_t root;  /* for a slice, the register whose storage it reads. For an
                     owned buffer, its position among the owners */
  unsigned char nominal;
  bool mut : 1;
  bool lend : 1; /* a parameter that may be lent exclusively or written */
} Bind;
/* Owned buffers that still hold their storage on the current path, by position.
 */
typedef struct {
  uint64_t bits[(OWNERS + 63) / 64];
} Kept;
/* Slots definitely initialized on the current path. */
typedef struct {
  uint64_t bits[SLOTS / 64];
} Init;
typedef struct {
  uint16_t reg;
  uint16_t type, elem;
  uint16_t root;    /* meaningful for a slice */
  bool lend, fresh; /* for a slice: of writable storage, made here. For an owned
                       buffer: no binding held it */
  Span at;          /* first token of the expression */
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
  /* Storage read by the finished arguments of calls still being parsed. */
  unsigned nheld;
  uint16_t held[(NEST + 1) * ARGS];
  unsigned exclusive; /* parameters this function writes or lends, by bit */
  /* Parameters without a type that the body moves, by bit. The body is read
     again once one is found. */
  unsigned owned;
  bool again;
  unsigned nowners;
  Kept kept;
  enum { NOTHING_YET, NO_VALUE, A_VALUE } result; /* what returns carry */
  uint16_t returns; /* result of the current function, which may be open */
  uint16_t returns_elem;
  unsigned nopen;
  /* Large arrays last: parse clears only what precedes them. names and bind
     are written when a name is first seen, before any read, and a layout when
     its type is declared. */
  Span names[SYMS];
  Bind bind[SYMS];
  uint16_t scope[SYMS];    /* names in declaration order */
  Types types;             /* cells are written when a variable opens */
  uint16_t index[INDEXED]; /* by name hash: symbol plus one, 0 empty */
  Layout layout;
  uint16_t owner[OWNERS]; /* the register of each visible owner */
  uint16_t moved[OWNERS]; /* where the last "move" of it starts */
} Parser;
/* name[index] or name[low..high], with the name already consumed. */
typedef struct {
  uint16_t base, index, high;
  bool slice, lend; /* lend: the storage is writable */
  uint16_t elem;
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
/* The type of a term as an instruction holds it: 0 while it is open, which
   elaborate fills in later. */
static inline unsigned char fixed(Parser *p, uint16_t term) {
  return term < OPEN ? (unsigned char)term : decided(&p->types, term);
}
/* Adds the constraint that a value has this type. */
static inline bool is(Parser *p, const Value *v, uint16_t term) {
  return v->type == term || unify(&p->types, v->type, term);
}
/* Adds the constraint that a value has one type of a set. */
static inline bool within(Parser *p, const Value *v, unsigned set) {
  return v->type < PRIMITIVES ? 1u << v->type & set
                              : constrain(&p->types, v->type, set);
}
/* owner.c: which buffers the current path still owns, and their release. */
static inline bool keeps(const Parser *p, unsigned owner) {
  return p->kept.bits[owner / 64] >> (owner % 64) & 1;
}
static inline size_t kept_bytes(const Parser *p) {
  return (p->nowners + 63) / 64 * sizeof(uint64_t);
}
static inline void save_owners(const Parser *p, Kept *k) {
  if (p->nowners)
    memcpy(k->bits, p->kept.bits, kept_bytes(p));
}
static inline void restore_owners(Parser *p, const Kept *k) {
  if (p->nowners)
    memcpy(p->kept.bits, k->bits, kept_bytes(p));
}
/* Whether the current path owns a buffer that the other has given up. */
static inline bool keeps_more(const Parser *p, const Kept *other) {
  uint64_t more = 0;
  for (unsigned w = 0; w < (p->nowners + 63) / 64; w++)
    more |= p->kept.bits[w] & ~other->bits[w];
  return more;
}
uint16_t enroll(Parser *, uint16_t reg);
bool take_owner(Parser *, const Value *, uint16_t *reg);
bool refill(Parser *, const Bind *, Span, const Value *);
bool drop_owners(Parser *, unsigned from, Span);
void forget_owners(Parser *, unsigned from);
bool drop_except(Parser *, const Kept *, Span);
bool transfer(Parser *, Span at, Value *);
bool moved_away(Parser *, const Bind *, Span);
bool element_type(Parser *, uint16_t *);
bool unit_call(Parser *, unsigned id, Span);
void written(Parser *, unsigned root);
bool viewed(Parser *, unsigned root);
bool expression(Parser *, Value *, unsigned depth);
#endif
