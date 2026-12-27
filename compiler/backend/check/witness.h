#ifndef WITNESS_H
#define WITNESS_H
/* Shared by the parts of the witness and by nothing else. witness.c walks a
   function, machine.c follows its instructions, memory.c says which address
   each of them reaches, meaning.c and storage.c what EryIR requires of them,
   and parts.c counts the values. */
#include "backend/check/check.h"
#include "backend/check/decode.h"
#include "backend/check/reciprocal.h"
#include "backend/check/term.h"
/* A term that belongs to the block being followed, or to an earlier one. */
typedef struct {
  Term term;
  uint32_t stamp;
} Cell;
/* What set the flags last. */
typedef enum { F_NONE, F_ADD, F_SUB, F_LOGIC, F_MUL, F_IMUL } Setter;
/* Registers that hand over arguments and results. The stack has the rest. There
   are more than the 16 of x86-64 on ARM64: see machine_arm64.c. */
enum { GENERAL = 29, KEPT = 10, ARGUMENTS = 6, RESULTS = 3 };
enum {
  R_AX,
  R_CX,
  R_DX,
  R_BX,
  R_SP,
  R_BP,
  R_SI,
  R_DI,
  R_8,
  R_9,
  R_10,
  R_11,
  R_12,
  R_13,
  R_14,
  R_15
};
/* An unbroken run of discriminants. */
typedef struct {
  uint64_t low, span;
} Stretch;
#define NO_WINDOW UINT32_MAX
/* What facts.c has shown in the block being followed. The numbers are above
   what a maker may count on: see the limits in native/facts.c. */
enum { ORDERS = 640, ORDER_NODES = 512, ELEMENTS = 16 };
typedef struct {
  int64_t by; /* the node `from` and this much more is at most the node `to` */
  uint32_t from, to;
} Order;
typedef struct {
  Term where, value;
  unsigned type;
} Element;
struct Witness {
  const IR *p;
  IR *own; /* the same if this was made here, and otherwise NULL */
  const Layout *layout;
  const Claim *c;
  const Function *f;
  const char *reason;
  Terms terms;
  uint32_t stamp;    /* of the block being followed */
  Term reg[GENERAL]; /* what each register holds, 0 when that is not known */
  Cell *frame;       /* by word, from the entry stack pointer down */
  Cell *value;       /* by value of the function */
  /* The words above the return address, where arguments arrive that no register
     carries and where a result goes that is more than three values. */
  Cell *above;
  uint32_t arriving, leaving; /* how many of each */
  struct {
    Setter by;
    Term a, b, result;
  } flags;
  /* By instruction, as parts.c finds them. */
  uint32_t *base;     /* the first value of its register */
  uint32_t *extent;   /* of an array */
  uint32_t *root;     /* the register that owns what a window reaches */
  uint32_t *part;     /* and which buffer of it */
  uint32_t *windows;  /* the first window into it */
  uint32_t *window;   /* the next window into the same */
  uint32_t *listed;   /* the next of one of these three lists */
  uint32_t *rank;     /* its number among the arrays */
  uint32_t *reads;    /* of a LOAD: the first of its block with this value */
  uint32_t *reading;  /* by slot, while `reads` is found */
  bool read_known;    /* whether `reads` is of this function */
  uint32_t *position; /* by block: where in the order of the code it lies */
  uint32_t *open;     /* by block: the innermost region that is open, or 0 */
  unsigned char *visited;           /* by block, while `open` is found */
  uint32_t around[REGIONS + 1];     /* by region: the one that it opens in */
  uint32_t owners, buffers, arrays; /* owners, region buffers and arrays */
  uint32_t *slot;                   /* by slot: its first value */
  unsigned char *address;           /* by value: whether it is an address */
  uint32_t *crosses;   /* by value: its place in the list of a claim, + 1 */
  uint32_t *area;      /* by word of the frame: the array it belongs to, + 1 */
  uint32_t room;       /* words that `frame` and `area` have */
  uint32_t marked;     /* words of `area` that may not be 0 */
  bool stateful;       /* r15 is the state of the runtime and no one else's */
  unsigned char *ends; /* by block: whether a return can follow it */
  uint64_t *made;      /* by block: a row of the arrays that exist on entry */
  uint64_t *now;       /* and of those that exist here */
  uint32_t row;        /* words of one */
  Stretch run[VARIANTS]; /* discriminants, by enum and from the lowest up */
  uint16_t runs[TYPES];
  unsigned depth; /* words from the entry stack pointer to rsp */
  unsigned saved; /* the first of them hold registers of the caller */
  unsigned char kept[KEPT];
  uint32_t at, end;       /* the next instruction and the end of the block */
  bool arm64;             /* the code is for that and not for x86-64 */
  bool bare;              /* and this function has no frame there */
  uint32_t first;         /* or its first step down, in bytes */
  Term upper, of[2];      /* the last upper half there, and of which product */
  unsigned char upper_in; /* the register that has it */
  bool upper_tested;      /* the flags are from its comparison */
  uint32_t link;          /* the next link */
  uint32_t linked; /* how many of them belong to a call that was followed */
  /* facts.c */
  bool learned, learns; /* whether the claim leaves anything out, and whether
                           this block needs to know why */
  bool dead;            /* what has been checked in this block cannot be */
  uint32_t *numbered;   /* by term: its number among the nodes, or any */
  Order order[ORDERS];
  Term nodes[ORDER_NODES]; /* the first is the number 0 */
  int64_t far[ORDER_NODES];
  Term far_from;             /* `far` is for this node, or for none if 0 */
  bool far_sound;            /* what `distances` found for it */
  Element element[ELEMENTS]; /* the oldest first */
  uint32_t norders, nnodes, nelements;
};
typedef enum {
  E_REFUSED,
  E_END,    /* of the code of the block */
  E_BRANCH, /* conditional: `when` */
  E_JUMP,
  E_CALL,  /* followed, with the registers as they were before */
  E_READ,  /* of an element into the register `into` */
  E_WRITE, /* of `value` to an element */
  E_FILL,  /* `count` words from `where` on become 0 */
  E_COPY,  /* and the same from `value` on, an address */
  E_PUT,    /* the bytes of a slice into another one, if they fit */
  E_FIND,   /* first match of a byte in a slice from an index, or len */
  E_COUNT,  /* count of a byte in a slice from an index */
  E_EQ,     /* byte equality of two slices */
  E_PREFIX, /* whether the second slice is a prefix of the first */
  E_LEAVE,  /* the first instruction of a return, not yet followed */
} EventKind;
typedef struct {
  EventKind kind;
  Term when;
  uint32_t to;       /* an offset, or the target of a call */
  Term where, value; /* the address, and what is written */
  unsigned char bytes, into;
  bool sign; /* of a value read: how it is extended */
  uint64_t count;
} Event;
/* Keeps the first reason and returns false. */
bool refuse(Witness *, const char *);
/* machine.c. Follows instructions up to one that leaves the straight line. */
Event step_machine(Witness *);
/* The first instructions of a function, up to its first block. */
bool prologue(Witness *);
/* From E_LEAVE to the end of the block. */
bool epilogue(Witness *);
/* What both kinds of machine need: an operand that is a register, a constant or
   a word of the frame, what a condition of x86-64 asks of the flags, and the
   effect of an instruction on them. Each is 0 or false after a refusal. */
Term read_operand(Witness *, const Where *);
bool write_operand(Witness *, const Where *, Term);
Term holds_condition(Witness *, unsigned cc);
/* machine_arm64.c. The same as the three functions above for ARM64, which they
   call, and what a trap is made of: a constant in a register or a jump, whose
   distance is from its end, and the call of the routine. */
Event step_arm64(Witness *);
bool prologue_arm64(Witness *);
bool epilogue_arm64(Witness *);
typedef struct {
  enum { P_OTHER, P_CONSTANT, P_JUMP } kind;
  unsigned reg;
  uint64_t value;
  int64_t distance;
} Piece;
unsigned piece_arm64(const unsigned char *code, size_t n, Piece *);
bool stops_arm64(const unsigned char *code);
/* The n-th argument of a call as it stands, or 0. */
Term passed(const Witness *, unsigned n);
/* What a call leaves: nothing in the registers it may use, nor in the first
   words of the frame, which held arguments and may now hold a result. */
bool returned(Witness *, uint32_t words);
/* Word n of the result, where a call has left it, and where the function itself
   has put it. */
void delivered(Witness *, uint32_t n, Term);
Term handed(const Witness *, uint32_t n);
/* The cell that a claim names, or NULL. */
Term *place_of(Witness *, uint32_t place);
bool is_kept(unsigned reg);
/* A register that the body may use. */
bool usable(const Witness *, unsigned reg);
/* memory.c. Whether an operand is an element rather than a word that holds a
   value, and its address then, which is 0 after a refusal. */
bool element_at(Witness *, const Where *, Term *);
/* The places of the arrays in the frame, after its size is known. */
bool claim_areas(Witness *);
Term area_name(Witness *, unsigned reg);
/* The register of each argument that has one. */
extern const unsigned char argument_register[ARGUMENTS];
/* meaning.c. One instruction or terminator of EryIR against the code. */
bool follow(Witness *, unsigned at);
bool conclude(Witness *, const Block *);
/* The term of a register in this block, or 0. */
Term known(Witness *, unsigned reg);
/* The next thing the code does is leave for this trap if the condition holds,
   and only then. */
bool guard(Witness *, Term bad, unsigned code, Span at);
/* The next event but for branches that nothing can ever take. */
Event next_event(Witness *);
/* The term that a register is by its instruction alone, or 0. */
Term fixed(Witness *, unsigned reg);
/* What part k of a register is here, or 0, and the same with a refusal. */
Term part_of(Witness *, unsigned reg, uint32_t k);
Term known_part(Witness *, unsigned reg, uint32_t k);
static inline void set_value(Witness *w, uint32_t v, Term x) {
  w->value[v] = (Cell){x, w->stamp};
}
/* facts.c. Whether the claim says that this is left out. */
bool omits(const Witness *, const Inst *, unsigned what);
/* A check of EryIR: the code has it next, or leaves it out and `bad` is shown
   to be false. After either it is false. */
bool passes(Witness *, const Inst *, unsigned which, Term bad, unsigned code);
/* Takes a condition as true, and what an operation says of its result. */
void assume(Witness *, Term condition);
void learn(Witness *, unsigned op, Term result, Term a, Term b);
/* Elements whose value is known in this block. */
void remember_element(Witness *, Term where, unsigned type, Term value,
                      bool wrote);
Term known_element(const Witness *, Term where, unsigned type);
void forget_elements(Witness *);
/* The facts of a claim: whether they are well formed, what a block starts with,
   and whether they hold on the way to a block, with the condition that led
   there or 0. */
bool claimed_facts(Witness *);
bool begin_facts(Witness *, uint32_t block);
bool facts_hold(Witness *, uint32_t block, Term taken);
/* Whether a narrow unsigned sum or difference fits in its type. */
bool narrow_fits(Witness *, unsigned op, unsigned type, Term a, Term b);
/* storage.c. The operations on storage and structs, true if this is one of them
   and it was carried out. */
bool follow_storage(Witness *, unsigned at);
void all_runs(Witness *);
Term to_enum(Witness *, const Inst *, Term);
/* bulk.c. How long the copy of many bytes is if one starts at `code`, or 0,
   and the operation that it stands for. */
unsigned bulk_at(const unsigned char *code, size_t n);
unsigned bulk_read_at(const unsigned char *code, size_t n, EventKind *kind);
bool put_bytes(Witness *, const Inst *, unsigned at);
bool bulk_read_bytes(Witness *, const Inst *, unsigned at);
/* A parameter that is a slice of bytes, as it came. */
bool offered(Witness *, unsigned reg, unsigned at, bool written, Term part[2]);
/* lifetime.c. Which storage exists. One that a register gave up, that was
   released or that changed behind a window is forgotten, so that a later use
   finds nothing known. */
/* The windows into one buffer of a register, or into all of them. */
#define ALL_BUFFERS UINT32_MAX
void forget_windows(Witness *, unsigned reg, uint32_t buffer);
/* The same for the storage that a window or an owner reaches. */
void changed(Witness *, unsigned reg, uint32_t buffer);
void give_up(Witness *, unsigned reg);
void close_region(Witness *, unsigned region);
/* Whether a register owns something here. */
bool holds_owner(Witness *, unsigned reg);
bool owner_type(const Witness *, unsigned type);
/* That what is owned here is still held in the next block, if that can lead to
   a return, or that nothing is. */
bool keeps(Witness *, unsigned block);
bool keeps_nothing(Witness *);
/* Where each array has been made on every path. */
void find_lifetimes(Witness *);
/* together.c. That no argument of a call reaches what it takes or may write
   through another one, and that a view is not lent for writing. `first` is the
   first parameter. */
bool kept_apart(Witness *, const Inst *call, unsigned first);
/* Regions close in the opposite order, every buffer is of the innermost one,
   and none is open at a return. */
bool regions_nest(Witness *);
/* parts.c. How many values a type has. */
unsigned wide_count(const Witness *, unsigned type);
static inline unsigned count_of(const Witness *w, unsigned type) {
  return type <= BOOL ? 1 : wide_count(w, type);
}
unsigned member_at(const Witness *, unsigned type, unsigned member);
static inline uint32_t value_at(const Witness *w, unsigned reg) {
  return w->base[reg - w->f->first];
}
/* The address of one buffer of a register, as a value. */
bool buffer_at(const Witness *, unsigned reg, unsigned buffer, uint32_t *);
/* The member of an owning struct that begins with this leaf, and its first
   buffer. */
bool leaf_at(const Witness *, unsigned reg, unsigned leaf, unsigned member,
             uint32_t *, unsigned *buffer);
uint32_t number_all(Witness *);
/* witness.c. Where the code of a block starts, counted from the first one of
   the function. */
static inline uint32_t start_of(const Witness *w, unsigned block) {
  return w->c->block[w->position[block - w->f->block]];
}
/* The branch that leaves for a block, or for a trap. */
bool reaches(Witness *, unsigned block, Term taken);
/* What a trap at this place is reported as, without its code. */
void reported(const Witness *, Span, uint64_t half[2]);
/* Whether a claim has this value in its place when a block starts. */
bool expects(const Witness *, unsigned block, uint32_t v);
/* Why the code there is not this trap, or NULL if it is. */
const char *misreports(const Witness *, uint32_t to, unsigned code, Span);
#endif
