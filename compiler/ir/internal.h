#ifndef INTERNAL_H
#define INTERNAL_H
#include "erydan/ery.h"
/* Type identities. A declared struct or enum is TYPE_FIRST plus its position in
   declaration order. OWN is owning element storage, VIEW a read-only window
   onto it and LOAN an exclusive writable window that lasts for one call. HEAP
   is an independently owned buffer, which a function may also return. The
   element type of each is kept beside it. None can be held in a slot. UNIT is
   the result of a function that returns nothing, and no register holds it.
   BUFFER + T is a field that is an owned buffer of T. It occurs only in the
   field table and in REPLACE.

   A struct with such a field, or with a field that is such a struct, is owning:
   its registers own all of its buffers or none. */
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
  TYPE_FIRST = 16,
  BUFFER = 128 /* above every declared type */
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
  CAST,      /* from the type elem to type */
  SIZE_OF,   /* of the type target */
  ALIGN_OF,  /* of the type target */
  MAKE,      /* struct from the registers at operands[arg[0]] */
  FIELD,     /* member target of a struct */
  INSERT,    /* copy of a struct with member target replaced */
  BORROW,    /* a LOAN, only ever an argument of a call */
  NEW,       /* zeroed buffer that its register owns */
  MOVE,      /* what another register owns, which gives it up */
  REFILL,    /* puts what arg[1] owns into arg[0], which owns nothing */
  DROP,      /* releases a buffer, or all of a struct, last member first */
  EXTRACT,   /* a copy of the member of an owning struct at leaf target */
  REPLACE,   /* arg[1] becomes that member, and what it owned is released */
  READ_IN,   /* standard input into the parameter arg[0], a LOAN of u8 */
  WRITE_OUT, /* the parameter arg[0], a slice of u8, to standard output */
  WRITE_ERR, /* the same to standard error */
  /* EryIR 10. The first gives a number, and the others an AccessOutcome above
     OUTCOME_SHIFT and a count below it. */
  ARG_COUNT,   /* how many arguments the program has */
  ARG_GET,     /* argument arg[0], a u64, into the parameter arg[1] */
  READ_FILE,   /* the file named by the parameter arg[0] into arg[1] */
  CREATE_FILE, /* a new one with that name and the bytes of arg[1] */
  /* EryIR 11. The first gives nanoseconds, and the others a NetOutcome above
     OUTCOME_SHIFT and a count below it. A cell is a parameter that is a slice
     of u8. The host knows the socket by the first byte of the cell, and a
     release of the buffer with that byte closes it. */
  CLOCK,        /* the monotonic clock */
  NET_LISTEN,   /* at the endpoint arg[0], a u64, in the cell arg[1], a LOAN */
  NET_CONNECT,  /* to it, in the same way, or how far that is */
  NET_WAIT,     /* until the time arg[0], a u64, for any socket whose cell is a
                   byte of arg[1], a LOAN, as that byte asks, and tells it */
  NET_READABLE, /* waits until the time arg[0], a u64, for the cell arg[1] */
  NET_WRITABLE, /* the same for room to send */
  NET_ACCEPT,   /* from the cell arg[0] into the cell arg[1], a LOAN */
  NET_RECEIVE,  /* from the cell arg[0] into the parameter arg[1], a LOAN */
  NET_SEND,     /* to the cell arg[0], the bytes of the parameter arg[1] */
  NET_CLOSE,    /* the socket of the cell arg[0], a LOAN */
  /* EryIR 12. */
  PUT_BYTES, /* the bytes of the parameter arg[2], a slice of u8, into another
                one, the LOAN arg[0], from the place arg[1] on, and whether they
                fit there. If not, nothing is written */
  /* EryIR 13. Scalable dual-stack sockets, DNS, persistent kqueue/epoll,
     cancellation, graceful shutdown and platform TLS (std::netx). */
  NETX_BIND,       /* host VIEW, port u64, flags u64 -> outcome|handle */
  NETX_CONNECT,    /* host VIEW, port u64, flags u64 -> outcome|handle */
  NETX_ACCEPT,     /* listener u64, flags u64 -> outcome|handle */
  NETX_RECV,       /* handle u64, buf LOAN -> outcome|count */
  NETX_SEND,       /* handle u64, buf VIEW -> outcome|count */
  NETX_WAIT,       /* deadline u64, events LOAN -> outcome|count */
  NETX_CTL,        /* cmd u64, handle u64, arg u64 -> outcome|value */
  NETX_TLS_CONFIG, /* mode u64, data VIEW, pass VIEW -> outcome|0 */
  NETX_RESOLVE,    /* host VIEW, out LOAN -> outcome|bytes */
  /* EryIR 14. Reusable read-only bulk byte operations. */
  FIND_BYTE,    /* first index >= arg[2] in u8 PARAM arg[0] equal to u8 arg[1],
                   or len(arg[0]). Never traps. */
  COUNT_BYTE,   /* count of u8 arg[1] in u8 PARAM arg[0] from u64 arg[2]. */
  EQUAL_BYTES,  /* whether u8 PARAMs arg[0] and arg[1] hold identical bytes. */
  PREFIX_BYTES, /* whether u8 PARAM arg[1] is a prefix of u8 PARAM arg[0]. */
  OPCODES
};
/* The host operations. Each asks the host once for a transfer of at most the
   whole parameter and gives the bytes moved, or HOST_CLOSED or HOST_FAILED. */
static inline bool is_host(unsigned op) {
  return op >= READ_IN && op <= WRITE_ERR;
}
/* The operations on arguments and files. Whatever names bytes is a parameter
   that is a slice of u8: a LOAN where they are written, and another one than
   the name. */
static inline bool is_access(unsigned op) {
  return op >= ARG_COUNT && op <= CREATE_FILE;
}
/* The operations on sockets and the clock. */
static inline bool is_net(unsigned op) {
  return op >= CLOCK && op <= NET_CLOSE;
}
/* The operations on scalable sockets, DNS, persistent readiness and TLS. */
static inline bool is_netx(unsigned op) {
  return op >= NETX_BIND && op <= NETX_RESOLVE;
}
/* Reusable read-only bulk byte operations. */
static inline bool is_bulk_read(unsigned op) {
  return op >= FIND_BYTE && op <= PREFIX_BYTES;
}
enum { JUMP = 1, BRANCH, RETURN };
/* The most names and numbers a bound may be a sum of, for two ranges to be
   shown apart by it. */
enum { BOUND_TERMS = 16 };
/* The most dataflow words the validator keeps for one block: one bit per
   register and slot, then one bit per register for stale windows. */
enum { FLOW = (OPS + SLOTS + 63) / 64 + (OPS + 63) / 64 };
typedef struct {
  Span at;
  /* elem: the element type of a storage result, a SET or a REFILL, the operand
     type of a comparison, the source type of a CAST, the slot type of a STORE
     and the member type of a REPLACE. Zero everywhere else. */
  unsigned char op, type, n, elem;
  /* callee for CALL, slot for LOAD and STORE, region for ALLOC and
     REGION_ENTER and REGION_EXIT, type for SIZE_OF and ALIGN_OF, member for
     FIELD and INSERT, first leaf of the member for EXTRACT and REPLACE. For
     LEN, INDEX, SET, SLICE and BORROW on an owning struct, which of its buffers
     is meant.
   */
  uint32_t target;
  union {
    uint64_t value;
    uint32_t arg[ARGS];
  };
} Inst;
typedef struct {
  Span at;
  unsigned first, end;
  unsigned char term;
  uint32_t value, to, other;
} Block;
typedef struct {
  Span name; /* in the source of its module */
  unsigned first, end, block, block_end, slot, slot_end, arity, symbol;
  unsigned char returns, elem; /* elem: of a HEAP result, otherwise 0 */
  uint16_t inferred; /* one bit per parameter, then the result at bit ARGS */
  uint16_t module;
  uint16_t text;    /* parameters and result (bit ARGS) that are Text. Only the
                       frontend reads it */
  bool shared;      /* public: modules that import this one may call it */
  bool specialized; /* an instance of a generic function */
} Function;
/* A declaration. A struct owns a contiguous range of fields and an enum a
   contiguous range of variants. No size or offset is stored: see layout.c. */
typedef struct {
  Span name;
  uint16_t first, count, symbol;
  unsigned char kind, backing;
  uint16_t module;
} Type;
/* One source of a program. It imports only modules before it. */
typedef struct {
  unsigned bytes, source; /* its length, and its place among the sources */
  uint64_t imports[(MODULES + 63) / 64];
} Module;
/* The large tables are sized to the program and share its allocation, or grow
   while it is built: see arena.c. `cap` says how many records each has room
   for, so that no count can send a reader past the end. */
typedef struct {
  Function *f;
  Inst *ins;
  Block *blocks;
  unsigned char *slots;
  uint32_t *operands; /* consumed by each MAKE in instruction order */
  struct {
    unsigned f, ins, blocks, slots, operands;
  } cap;
  unsigned nf, count, nb, ns, nr, main_id, terms; /* regions are 1..nr */
  unsigned bytes;                                 /* of the root source */
  unsigned nt, nfields, nvariants, noperands;
  unsigned nm; /* modules; 0 and 1 both mean one module of `bytes` bytes */
  Type types[TYPES];
  unsigned char field_type[FIELDS];
  uint16_t field_name[FIELDS], variant_name[VARIANTS];
  uint64_t variant_value[VARIANTS];
  Module mod[MODULES];
} IR;
struct Program {
  IR ir;
};
static inline unsigned module_count(const IR *p) { return p->nm ? p->nm : 1; }
static inline unsigned module_bytes(const IR *p, unsigned m) {
  return p->nm > 1 ? p->mod[m].bytes : p->bytes;
}
static inline bool imported(const IR *p, unsigned by, unsigned m) {
  return p->mod[by].imports[m / 64] >> (m % 64) & 1;
}
/* arena.c. Room for `need` records, keeping those there are. False without host
   memory, and then nothing changes. */
bool ir_grow(void **table, unsigned *cap, unsigned need, size_t size);
/* A program of exactly the size of what was built, as one allocation. */
Program *ir_compact(const IR *);
void ir_discard(IR *);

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
/* A register of this type names element storage. */
static inline bool reference(unsigned t) {
  return t - OWN <= VIEW - OWN || t - LOAN <= HEAP - LOAN;
}
/* A type that a register, slot, parameter or result can hold by value. */
static inline bool is_value(const IR *p, unsigned t) {
  return is_primitive(t) || declared(p, t);
}

/* A loop over instructions keeps its few values in registers only while the
   larger and rarer paths stay out of it. Only speed depends on the hint. */
#if defined(__GNUC__)
#define OUTLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define OUTLINE __declspec(noinline)
#else
#define OUTLINE
#endif

/* Layout, computed from the type table alone. */
typedef struct {
  uint16_t size;   /* bytes, padding included */
  uint16_t leaves; /* scalars and buffers, nested ones expanded */
  unsigned char align, depth;
  unsigned char buffers; /* how many of the leaves own a buffer */
} Shape;
typedef struct {
  Shape type[TYPES];
  uint16_t offset[FIELDS];      /* byte offset of a field in its struct */
  uint16_t leaf[FIELDS];        /* index of its first leaf */
  unsigned char buffer[FIELDS]; /* index of its first buffer, if it has any */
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
/* An owned buffer in a struct is an address and a length of eight bytes each on
   every host, so a struct holds at most this many. */
enum { HANDLE_BYTES = 16, HANDLES = AGG_BYTES / HANDLE_BYTES };
/* The buffers in a value of this type, which has none unless it is owning. */
static inline unsigned buffers_in(const IR *p, const Layout *l, unsigned t) {
  return is_struct(p, t) ? l->type[t - TYPE_FIRST].buffers : 0;
}
/* A register of this type owns something, or has given it up. */
static inline bool is_owner(const IR *p, const Layout *l, unsigned t) {
  return t == HEAP || (t >= TYPE_FIRST && buffers_in(p, l, t));
}
/* Where a member lies in a struct that may be nested: the field to take at each
   level, its type and the index of its first buffer. */
typedef struct {
  unsigned n, type, buffer;
  unsigned char member[TYPE_NEST];
} Place;
/* The member of this type whose first leaf is this one. A leaf and a type name
   one member, since no struct contains itself. */
bool find_member(const IR *, const Layout *, unsigned type, unsigned leaf,
                 unsigned member_type, Place *);
/* A buffer by its index in declaration order, nested ones expanded. */
bool find_buffer(const IR *, const Layout *, unsigned type, unsigned index,
                 Place *);

typedef enum { IR_VALID, IR_INVALID, IR_NO_MEMORY } Verdict;
Verdict check_ir(const IR *);
bool validate(const IR *);
/* Lowers the sources into empty tables that grow as needed. The caller checks
   the result, compacts it and discards the tables, also after a failure. */
bool parse(IR *, const Source *, unsigned count, const Dialect *, Error *);
bool evaluate_fuel(const Program *, uint64_t fuel, uint64_t *, Error *);
/* Test seam: fail one host allocation and count allocations and releases. */
typedef struct {
  uint64_t fuel;
  unsigned fail_at; /* 1-based allocation that reports host failure, 0 never */
  unsigned allocations, releases;
  unsigned abandoned; /* buffers still owned when the program returned */
  uint64_t order;   /* a digest of the lengths released, in order of release */
  const Host *host; /* the standard streams, or NULL for a pure program */
  const Grants *grants; /* the rest, or NULL. Not its streams */
} Run;
bool evaluate_run(const Program *, Run *, uint64_t *, Error *);
#endif
