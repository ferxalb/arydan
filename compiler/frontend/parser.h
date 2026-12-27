#ifndef PARSER_H
#define PARSER_H
#include "frontend/program.h"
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
  TK_PATH,  /* :: */
  TK_BYTES, /* b"..." */
  TK_CHAR,  /* 'a', '\n', '\xHH' */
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
  uint32_t index; /* register or slot */
  uint32_t root;  /* for a slice, the origin it reads. For an owner, its
                     position among the owners */
  unsigned char nominal;
  bool mut : 1;
  bool lend : 1;  /* a parameter that may be lent exclusively or written */
  bool owner : 1; /* an owned buffer, or a struct that has some */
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
  uint32_t reg;
  uint16_t type, elem;
  uint32_t root;    /* meaningful for a slice */
  bool lend, fresh; /* for a slice: of writable storage, made here. For an
                       owner: no binding held it */
  bool owner;       /* whoever receives it has to keep or release it */
  Span at;          /* first token of the expression */
} Value;
typedef struct {
  IR *ir;
  Frontend *front;
  const unsigned char *src;
  unsigned length; /* of src */
  unsigned module;
  bool library;   /* of the standard library, which has the host operations */
  unsigned limit; /* items of the module in reach */
  unsigned declared; /* functions and generics of the module so far */
  unsigned ordinal;  /* of the current function, which numbers its variables */
  uint32_t functions[FUNCS];          /* by ordinal */
  unsigned terms_base, operands_base; /* where the current function began */
  const Instance *as;                 /* the instance being read, or NULL */
  unsigned preset; /* parameters whose types it gives, by bit */
  /* A source is read as before contextual numbers existed: one without a suffix
     is a u64. If that ends in a type mismatch and there was such a number, the
     source is read once more, and each takes its type from its uses. */
  bool contextual; /* this is the second reading */
  bool plain;      /* there was a number without a suffix */
  bool mismatch;   /* the first reading ended as said */
  bool whole; /* the argument being read is a name or path and nothing else, and
                 its parameter can be a slice */
  bool wanted; /* the reading stopped for an instance to be made */
  Instance want;
  Span want_at;
  Error *err;
  Span tok;
  unsigned ns, kind;
  unsigned nscope;
  Init init;
  Function *fn;
  unsigned block;
  bool live;    /* the current point is reachable */
  bool pending; /* an identifier was consumed to look for '=' */
  unsigned pending_id;
  unsigned naming; /* symbol plus one of the let whose initializer is read */
  Span pending_at;
  bool owning; /* a struct declared so far has buffers of its own */
  bool parsed; /* an access was consumed to look for '=' */
  Value parsed_value;
  uint16_t open[NEST + 2]; /* regions around the current point */
  /* Storage read by the finished arguments of calls still being parsed. */
  unsigned nheld;
  uint32_t held[(NEST + 1) * ARGS];
  unsigned exclusive; /* parameters this function writes or lends, by bit */
  unsigned takes;     /* parameters that are owners, by bit */
  /* Parameters without a type that turned out to be owners, by bit. The body is
     read again once one is found. */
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
  uint16_t global[SYMS];   /* each name's identity in the program */
  Types types;             /* cells are written when a variable opens */
  uint16_t index[INDEXED]; /* by name hash: symbol plus one, 0 empty */
  Layout layout;
  uint32_t owner[OWNERS]; /* the register of each visible owner */
  uint16_t moved[OWNERS]; /* where the last "move" of it starts */
  uint32_t cells[];       /* of `types`: see new_parser */
} Parser;
/* name[index] or name[low..high], with the name already consumed. */
typedef struct {
  uint32_t base, index, high;
  bool slice, lend; /* lend: the storage is writable */
  uint16_t elem;
  uint16_t part; /* which buffer of an owning struct, otherwise 0 */
  uint32_t root; /* the origin */
  Span at;       /* '[' for an index, '..' for a slice */
} Access;
/* name.field.field, with the name already consumed. */
typedef struct {
  unsigned n;
  uint16_t member[TYPE_NEST];
  unsigned char type[TYPE_NEST + 1]; /* of the name, then of each field */
} Path;
/* An origin names the storage a slice reads: the register of an array, buffer
   or parameter, or of an owning struct with the index of one of its buffers.
   Two origins never share an element. */
enum { ORIGIN_SHIFT = 24 };
_Static_assert(PROGRAM_OPS <= 1 << ORIGIN_SHIFT && AGG_BYTES / 16 <= 1 << 8,
               "an origin fits 32 bits");
static inline uint32_t origin_of(unsigned reg, unsigned part) {
  return reg | part << ORIGIN_SHIFT;
}
static inline unsigned origin_reg(unsigned origin) {
  return origin & ((1u << ORIGIN_SHIFT) - 1);
}
static inline unsigned origin_part(unsigned origin) {
  return origin >> ORIGIN_SHIFT;
}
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
/* The byte that starts at `at` in a byte literal, and the bytes of source it
   takes. The literal is well formed, as its token has been read. */
unsigned literal_byte(const Parser *, unsigned at, unsigned char *value);
/* After the current identifier, whether only fields follow, then the end of an
   argument. Lexes nothing. */
bool names_whole(const Parser *);
/* The storage is the binding's own, or the member that a path names. */
bool subscript(Parser *, unsigned id, Span, const Path *, Access *,
               unsigned depth);
bool element(Parser *, const Access *, Span, Value *);
/* A slice of all the storage that an access without bounds names. */
bool all_of(Parser *, Access *, Span, Value *);
bool path(Parser *, unsigned id, Span, Path *);
bool path_value(Parser *, unsigned id, Span, const Path *, Value *);
/* What a consumed path stands for: a member, or with '[' the current token an
   element or a slice of one. */
bool member_value(Parser *, unsigned id, Span, const Path *, Value *,
                  unsigned depth);
/* All of the storage that a name or a path stands for, as [..] would write it.
 */
bool whole(Parser *, unsigned id, Span, const Path *, Value *);
/* A path to a buffer, with '[' the current token. */
bool path_opens(const Parser *, const Path *);
/* The first leaf and the first buffer of the member that a path names. */
void locate(const Parser *, const Path *, unsigned *leaf, unsigned *part);
bool push(Parser *, Inst, uint32_t *);
bool open_block(Parser *, Span);
void close_block(Parser *, unsigned term, unsigned value, Span);
bool initialized(const Parser *, unsigned);
void initialize(Parser *, unsigned);
bool new_slot(Parser *, unsigned char type, Span, uint32_t *);
bool store(Parser *, uint32_t slot, uint32_t value, Span);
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
uint16_t enroll(Parser *, uint32_t reg);
bool take_owner(Parser *, const Value *, uint32_t *reg);
bool refill(Parser *, const Bind *, Span, const Value *);
bool replace(Parser *, const Bind *, Span, const Path *, const Value *);
bool drop_owners(Parser *, unsigned from, Span);
void forget_owners(Parser *, unsigned from);
bool drop_except(Parser *, const Kept *, Span);
bool transfer(Parser *, Span at, Value *);
bool moved_away(Parser *, const Bind *, Span);
bool element_type(Parser *, uint16_t *);
bool unit_call(Parser *, unsigned id, Span);
void written(Parser *, unsigned origin);
bool viewed(Parser *, unsigned origin);
/* The same for `n` buffers of an owner from `first` on. */
bool viewed_parts(Parser *, unsigned reg, unsigned first, unsigned n);
/* Adds the constraint that a value becomes a member of this type. */
bool receives(Parser *, const Value *, unsigned member_type);
/* Two element types agree where the type of their owner, or slice, has any. */
bool same_elements(Parser *, uint16_t type, uint16_t, uint16_t);
/* apart.c: which slices made for one call end before which others begin, by
   bit, and whether two of them then never share an element. */
void order_slices(Parser *, const Value *args, unsigned n,
                  unsigned char next[ARGS]);
bool apart(const unsigned char next[ARGS], unsigned a, unsigned b);
bool expression(Parser *, Value *, unsigned depth);
static inline bool require(Parser *p, const Value *v, unsigned t, Span at) {
  return is(p, v, (uint16_t)t) || fail(p, 208, at, "type mismatch");
}
/* A new register's value: nothing lent, nothing it was made from. */
static inline void made(Value *out, uint16_t type, unsigned char elem) {
  *out = (Value){.type = type, .elem = elem, .at = out->at};
}
static inline bool emit(Parser *p, Inst i, Value *out) {
  made(out, i.type, i.type == VIEW ? i.elem : 0);
  return push(p, i, &out->reg);
}
/* A result of a type that may still be open. */
static inline bool emit_open(Parser *p, Inst i, uint16_t term, Value *out) {
  i.type = fixed(p, term);
  made(out, term, 0);
  return push(p, i, &out->reg);
}
static inline bool load_slot(Parser *p, uint32_t slot, uint16_t term, Span at,
                             Value *out) {
  return emit_open(p, (Inst){.op = LOAD, .at = at, .target = slot}, term, out);
}
/* `n` more atoms and member accesses, within the budget of one function. */
static inline bool terms_fit(const Parser *p, unsigned n) {
  return p->ir->terms - p->terms_base + n <= TERMS;
}
static inline bool counted(Parser *p, Span at) {
  p->ir->terms++;
  return terms_fit(p, 0) || fail(p, 2, at, "too many terms");
}
/* expr.c: what a name stands for, with the name already consumed. */
bool named(Parser *, unsigned id, Span, Value *, unsigned depth);
/* access.c */
int member(const Parser *, const Type *, unsigned id);
bool length_of(Parser *, Value *, unsigned depth);
bool reads(Parser *, Value *);
/* call.c */
bool new_owner(Parser *, Inst, uint16_t type, uint16_t elem, Value *);
/* A call of a function or generic function, with '(' consumed. */
bool call_function(Parser *, const Item *callee, unsigned module, Span, Value *,
                   unsigned depth);
/* types.c */
bool annotation(Parser *, unsigned char *);
bool own_word(Parser *);
bool elements(Parser *, unsigned char *elem);
bool declaration(Parser *, bool shared);
/* storage.c: binds what a fixed array or region buffer initializer makes. */
bool new_storage(Parser *, unsigned id, bool mut, unsigned char declared_);
/* A byte literal as an argument: an array that no name holds, and a read-only
   slice of all of it. */
bool byte_argument(Parser *, Value *);
/* statement.c */
void declare(Parser *, unsigned id, Bind);
bool body(Parser *);
/* function.c */
bool function(Parser *, bool shared);
bool instance_body(Parser *, const Generic *);
/* generic.c */
bool generic_declaration(Parser *, bool shared);
bool specialize(Frontend *, const Instance *, Span at, unsigned source);
/* parser.c */
/* `numbers` is how many numbers without a suffix a contextual reading may meet,
   and 0 for a first reading. */
Parser *new_parser(Frontend *, unsigned module, unsigned numbers);
/* Whether the reading that has just failed is to be followed by a contextual
   one. Clears the error if so. */
bool read_again(const Parser *);
/* Writes every type that was open into the first `n` functions of the module.
 */
bool elaborated(Parser *, unsigned n);
/* scope.c: names as this point of the module sees them. */
const Item *here(const Parser *, unsigned id, unsigned kinds);
bool declare_item(Parser *, Item, unsigned id);
bool add_name(Parser *, Span, unsigned *id);
/* With '::' the current token after the name of an imported module: the public
   item of one of these kinds that follows, and where its name is. */
const Item *qualified(Parser *, const Item *import, unsigned kinds,
                      unsigned missing, Span *where);
bool sees_type(const Parser *, unsigned k);
#endif
