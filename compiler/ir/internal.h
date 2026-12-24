#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
/* Type identities. A declared struct or enum is TYPE_FIRST plus its position in
   declaration order. OWN is owning element storage, VIEW a read-only window
   onto it and LOAN an exclusive writable window that lasts for one call. HEAP
   is an independently owned buffer, which a function may also return. The
   element type of each is kept beside it. None can be held in a slot or a
   field. UNIT is the result of a function that returns nothing, and no register
   holds it. */
enum {
  U64 = 1,
  BOOL,
  OWN,
  VIEW,
  U8,
  U16,
  U32,
  I8,
  I16,
  I32,
  I64,
  PRIMITIVES,
  LOAN = PRIMITIVES,
  HEAP,
  UNIT,
  TYPE_FIRST = 16
};
enum { STRUCT = 1, ENUM };
enum {
  PARAM = 1,
  CONSTANT,
  ADD,
  SUB,
  MUL,
  DIV,
  REM,
  EQ,
  NE,
  LT,
  LE,
  GT,
  GE,
  NOT,
  LOAD,
  STORE,
  CALL,
  REGION_ENTER,
  REGION_EXIT,
  ALLOC, /* zeroed buffer in the innermost region */
  ARRAY, /* zeroed fixed array of value elements */
  COPY,  /* independent copy of a fixed array */
  LEN,
  INDEX,
  SET,   /* owner, index, value */
  SLICE, /* a VIEW */
  BAND,
  BOR,
  BXOR,
  SHL,
  SHR,
  BNOT,
  NEG,
  WADD,
  WSUB,
  WMUL,
  CAST,     /* from the type elem to type */
  SIZE_OF,  /* of the type target */
  ALIGN_OF, /* of the type target */
  MAKE,     /* struct from the registers at operands[arg[0]] */
  FIELD,    /* member target of a struct */
  INSERT,   /* copy of a struct with member target replaced */
  BORROW,   /* a LOAN, only ever an argument of a call */
  NEW,      /* zeroed buffer that its register owns */
  MOVE,     /* the buffer of another register, which gives it up */
  REFILL,   /* puts the buffer of arg[1] into arg[0], which owns none */
  DROP,     /* releases a buffer */
  OPCODES
};
enum { JUMP = 1, BRANCH, RETURN };
/* The most dataflow words the validator keeps for one block: one bit per
   register and slot, then one bit per register for stale windows. */
enum { FLOW = (OPS + SLOTS + 63) / 64 + (OPS + 63) / 64 };
typedef struct {
  Span at;
  /* elem: the element type of a storage result, a SET or a REFILL, the operand
     type of a comparison, the source type of a CAST and the slot type of a
     STORE. Zero everywhere else. */
  unsigned char op, type, n, elem;
  /* callee for CALL, slot for LOAD and STORE, region for ALLOC and
     REGION_ENTER and REGION_EXIT, type for SIZE_OF and ALIGN_OF, member for
     FIELD and INSERT */
  uint16_t target;
  union {
    uint64_t value;
    uint16_t arg[ARGS];
  };
} Inst;
typedef struct {
  Span at;
  unsigned first, end;
  unsigned char term;
  uint16_t value, to, other;
} Block;
typedef struct {
  Span name;
  unsigned first, end, block, block_end, slot, slot_end, arity, symbol;
  unsigned char returns, elem; /* elem: of a HEAP result, otherwise 0 */
  uint16_t inferred; /* one bit per parameter, then the result at bit ARGS */
} Function;
/* A declaration. A struct owns a contiguous range of fields and an enum a
   contiguous range of variants. No size or offset is stored: see layout.c. */
typedef struct {
  Span name;
  uint16_t first, count, symbol;
  unsigned char kind, backing;
} Type;
typedef struct {
  Function f[FUNCS];
  Inst ins[OPS];
  Block blocks[BLOCKS];
  unsigned char slots[SLOTS];
  unsigned nf, count, nb, ns, nr, main_id, bytes, terms; /* regions are 1..nr */
  unsigned nt, nfields, nvariants, noperands;
  Type types[TYPES];
  unsigned char field_type[FIELDS];
  uint16_t field_name[FIELDS], variant_name[VARIANTS];
  uint64_t variant_value[VARIANTS];
  uint16_t operands[OPERANDS]; /* consumed by each MAKE in instruction order */
} IR;
struct Program {
  IR ir;
};

/* Integer facts. A scalar is held in 64 bits: zero-extended when unsigned and
   sign-extended when signed. */
static inline bool is_integer(unsigned t) {
  return t == U64 || (t >= U8 && t <= I64);
}
static inline bool is_signed(unsigned t) { return t >= I8 && t <= I64; }
static inline bool is_primitive(unsigned t) {
  return t == BOOL || is_integer(t);
}
static inline unsigned type_bytes(unsigned t) {
  static const unsigned char bytes[PRIMITIVES] = {
      [U64] = 8, [BOOL] = 1, [U8] = 1,  [U16] = 2, [U32] = 4,
      [I8] = 1,  [I16] = 2,  [I32] = 4, [I64] = 8};
  return t < PRIMITIVES ? bytes[t] : 0;
}
/* All ones in the width of an integer type, and 1 for bool. */
static inline uint64_t type_mask(unsigned t) {
  return t == BOOL ? 1 : UINT64_MAX >> (64 - 8 * type_bytes(t));
}
/* The sign bit of a signed type, and 0 otherwise. */
static inline uint64_t type_sign(unsigned t) {
  return is_signed(t) ? UINT64_C(1) << (8 * type_bytes(t) - 1) : 0;
}
/* Whether 64 bits are the canonical form of a primitive value. */
static inline bool canonical(unsigned t, uint64_t v) {
  return v + type_sign(t) <= type_mask(t);
}

/* Declared type of an id, or NULL. */
static inline const Type *declared(const IR *p, unsigned t) {
  return t >= TYPE_FIRST && t - TYPE_FIRST < p->nt ? &p->types[t - TYPE_FIRST]
                                                   : NULL;
}
static inline bool is_struct(const IR *p, unsigned t) {
  const Type *d = declared(p, t);
  return d && d->kind == STRUCT;
}
static inline bool is_enum(const IR *p, unsigned t) {
  const Type *d = declared(p, t);
  return d && d->kind == ENUM;
}
/* A type that a register, slot, parameter or result can hold by value. */
static inline bool is_value(const IR *p, unsigned t) {
  return is_primitive(t) || declared(p, t);
}

/* Layout, computed from the type table alone. */
typedef struct {
  uint16_t size;   /* bytes, padding included */
  uint16_t leaves; /* scalar members, nested ones expanded */
  unsigned char align, depth;
} Shape;
typedef struct {
  Shape type[TYPES];
  uint16_t offset[FIELDS]; /* byte offset of a field in its struct */
  uint16_t leaf[FIELDS];   /* leaf index of its first scalar */
} Layout;
typedef enum {
  LAYOUT_OK,
  LAYOUT_FIELD, /* not a type that a field may have here */
  LAYOUT_SIZE,
  LAYOUT_DEPTH
} LayoutFault;
/* Shape of declaration k, using those of the declarations before it. */
LayoutFault layout_type(const IR *, unsigned k, Layout *);
/* Every declaration in order. The type table must already be validated. */
void layout_all(const IR *, Layout *);
Shape shape_of(const IR *, const Layout *, unsigned type);

typedef enum { IR_VALID, IR_INVALID, IR_NO_MEMORY } Verdict;
Verdict check_ir(const IR *);
bool validate(const IR *);
bool parse(IR *, const unsigned char *, Error *);
int resolve(const IR *, unsigned);
bool evaluate_fuel(const Program *, uint64_t fuel, uint64_t *, Error *);
/* Test seam: fail one host allocation and count allocations and releases. */
typedef struct {
  uint64_t fuel;
  unsigned fail_at; /* 1-based allocation that reports host failure, 0 never */
  unsigned allocations, releases;
  unsigned abandoned; /* buffers still owned when the program returned */
} Run;
bool evaluate_run(const Program *, Run *, uint64_t *, Error *);
#endif
