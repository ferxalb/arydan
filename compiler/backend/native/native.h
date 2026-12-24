#ifndef NATIVE_H
#define NATIVE_H
/* Shared by the parts of the native backend. native.c drives the others, one
   function at a time: profile.c says what the backend takes, live.c finds the
   values and how long they live, allocate.c gives each a place, the files in
   x64 write the instructions and elf.c the object. Nothing here is trusted: the
   witness in backend/check reads the result. */
#include "backend/check/check.h"
/* What a value of a function needs. */
typedef enum {
  ROLE_NONE,     /* never read: it gets no place */
  ROLE_PLACE,    /* a place of its own */
  ROLE_SHARED,   /* the place of the slot in `same` */
  ROLE_CONSTANT, /* written out where it is used */
  ROLE_FLAGS     /* a comparison that the next branch tests */
} Role;
/* The state of one function. The arrays are sized to the largest of the program
   and allocated once. Values are the registers of the function, then its slots,
   each counted from 0. Positions grow along the code: instruction k reads at
   2k + 2 and writes at 2k + 3, which is also where a block ending with it is
   left and the next one entered. */
typedef struct {
  const IR *p;
  const Layout *layout;
  const Function *f;
  unsigned registers, values, blocks;
  /* By value. */
  unsigned char *role;
  uint32_t *uses, *last, *home; /* reads, the last of them and its block */
  uint32_t *same;
  uint32_t *dense;     /* its number in `global`, or NOWHERE */
  uint32_t *from, *to; /* the positions it lives between */
  uint32_t *weight;    /* how often it is touched, loops counting more */
  uint32_t *place;     /* as a Claim has it */
  uint32_t *hint;      /* a register to prefer, + 1 */
  uint32_t *near;      /* a value whose register to prefer, + 1 */
  uint32_t *next;      /* in a list of values that start together */
  uint32_t *global, nglobal;
  uint32_t *seen; /* by slot: where it was last read or written, + 1 */
  /* By instruction, one more than there are. */
  uint32_t *calls; /* calls before it */
  uint32_t *head;  /* by position: the values that start there */
  /* By block. */
  uint32_t *nest;        /* loops around it */
  uint32_t *offset;      /* where its code starts */
  uint64_t *live, *kill; /* rows of `words` */
  uint32_t words;
  /* The frame, once every value has its place. */
  unsigned char pushed[8];
  unsigned saved, spills, outgoing, frame; /* in words, `frame` is them all */
} Work;
#define NOWHERE UINT32_MAX
/* A read or a write counts 8 times as much in each loop around it. */
enum { LOOP_SHIFT = 3, LOOP_MOST = 5 };
static inline uint32_t reads_at(const Work *w, unsigned k) {
  return 2 * (k - w->f->first) + 2;
}
/* The place that holds a value, or PLACE_NONE. */
static inline uint32_t located(const Work *w, uint32_t v) {
  if (w->role[v] == ROLE_SHARED)
    v = w->same[v];
  return w->role[v] == ROLE_PLACE ? w->place[v] : PLACE_NONE;
}
/* The constant that a register is, wherever it is defined. */
bool constant_value(const IR *, const Layout *, const Inst *, uint64_t *);

/* profile.c. The first thing in the program that the backend does not take, as
   a diagnostic, or true. */
bool in_profile(const Program *, Error *);
/* live.c */
void analyze(Work *, unsigned function);
/* allocate.c. The registers a target lends out. */
typedef struct {
  const unsigned char *scratch, *kept; /* a call may change the first */
  const unsigned char *argument;       /* where a call takes its first */
  unsigned nscratch, nkept, narguments;
} Registers;
void allocate(Work *, const Registers *);

/* The text of the program as it grows. */
typedef struct {
  unsigned char *text;
  uint32_t size, room;
  Link *links;
  uint32_t nlinks, link_room;
  uint32_t *start, *end; /* by function */
  bool full;             /* over a limit rather than out of memory */
} Code;
enum { TEXT_MOST = 1 << 28 }; /* bytes of native code in one program */
bool code_reserve(Code *, uint32_t bytes, uint32_t links);

/* x64/select.c. One function as machine instructions, and x64/encode.c their
   bytes, with the offset of each block left in Work. */
typedef struct Selection Selection;
Selection *selection_open(const IR *);
void selection_close(Selection *);
extern const Registers x64_registers;
bool x64_select(Selection *, Work *);
bool x64_encode(const Selection *, Work *, Code *);
/* x64/runtime.c. The entry of the process and the trap routine. */
bool x64_runtime(Code *, uint32_t main_id, uint32_t *entry, uint32_t *trap);
/* elf.c */
bool write_elf(const Text *, unsigned char **out, size_t *size);

/* The stages of emit_native, for measurements. `begin` is called as each one
   starts, and with STAGES at the end. */
typedef enum {
  STAGE_ANALYZE,
  STAGE_ALLOCATE,
  STAGE_SELECT,
  STAGE_ENCODE,
  STAGE_CHECK,
  STAGE_OBJECT,
  STAGES
} Stage;
typedef struct {
  void (*begin)(void *, Stage);
  void *context;
  /* Test seam: sees each claim before the witness does. */
  void (*claimed)(void *, unsigned function, Claim *);
  const char *reason;       /* why the witness refused, if it did */
  uint32_t values, spilled; /* totals of places and of those in frames */
} Observer;
bool emit_observed(const Program *, const Target *, Object *, Error *,
                   Observer *);
#endif
