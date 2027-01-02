#ifndef NATIVE_H
#define NATIVE_H
/* Shared by the parts of the native backend. native.c drives the others, one
   function at a time: profile.c says what the backend takes, parts.c names the
   values that each instruction reads, writes and copies, live.c finds how long
   they live, allocate.c gives each a place and lays out the frame, the files in
   x64 write the instructions and elf.c the object. Nothing here is trusted: the
   witness in backend/check reads the result. */
#include "backend/check/check.h"
/* What a value of a function needs. */
typedef enum {
  ROLE_NONE,     /* never read: it gets no place */
  ROLE_PLACE,    /* a place of its own */
  ROLE_SHARED,   /* the place of the slot in `same` */
  ROLE_CONSTANT, /* written out where it is used */
  ROLE_FLAGS,    /* a comparison that the next branch tests */
  ROLE_AREA,     /* the address of an array in the frame */
  ROLE_ALIAS,    /* always equal to the value in `same`, and read there */
  ROLE_OFFSET    /* a constant more than the value in `same`: only elements are
                    reached with it, and the constant is a part of the address */
} Role;
enum { STEADY = 64 }; /* the most constants of one function in registers */
/* The state of one function. The arrays are sized to the largest of the program
   and allocated once. Values are those of the registers of the function, then
   those of its slots, as parts.c counts them. Positions grow along the code:
   instruction k reads at 2k + 2 and writes at 2k + 3, which is also where a
   block ending with it is left and the next one entered. */
typedef struct Inference Inference;
typedef struct {
  const IR *p;
  const Layout *layout;
  const Function *f;
  bool stateful; /* one register is the runtime's: see allocates */
  unsigned instructions, registers, values, blocks; /* `registers` in values */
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
  uint32_t *alias;        /* a value that it repeats, or NOWHERE */
  unsigned char *crosses; /* whether another block than its own reads it */
  unsigned char *spoken;  /* whether a claim names it between blocks */
  /* By slot. */
  uint32_t *seen; /* where it was last read or written, + 1 */
  uint32_t *slot_base;
  /* By instruction, `calls` for one more than there are. */
  uint32_t *base;      /* the first value of its register */
  uint32_t *extent;    /* of an array in the frame, in elements */
  uint32_t *calls;     /* instructions before it that a call's registers do not
                          survive */
  uint32_t *head;      /* by position: the values that start there */
  uint32_t *partner;   /* of a division: the later one whose result it has as
                          well. That one is its own. Otherwise NOWHERE */
  unsigned char *omit; /* as a Claim has it */
  /* By block. */
  uint32_t *nest;         /* loops around it */
  uint32_t *turn;         /* by place in the code: which one lies there */
  uint32_t *offset;       /* by place too: where its code starts */
  uint64_t *live, *kill;  /* rows of `words` */
  uint64_t *known, *made; /* the same for what only the claim speaks of */
  uint32_t words;
  Inference *inference;
  Fact *fact; /* what the claim says of blocks, in their order */
  uint32_t nfacts;
  Steady steady[STEADY]; /* constants that loops keep in registers */
  uint32_t nsteady;
  bool leaves_out;  /* whether anything is omitted */
  bool speaks;      /* whether `known` has any value */
  bool every_check; /* whether nothing may be */
  /* The frame, once every value has its place. From the top: registers of the
     caller, arrays, values, and what is handed over on the stack. */
  unsigned char pushed[12];
  unsigned saved, spills, areas, outgoing, frame; /* in words, `frame` is them
                                                     all */
} Work;
#define NOWHERE UINT32_MAX
/* A read or a write counts 8 times as much in each loop around it. */
enum { LOOP_SHIFT = 3, LOOP_MOST = 5 };
static inline uint32_t reads_at(const Work *w, unsigned k) {
  return 2 * (k - w->f->first) + 2;
}
/* The place that holds a value, or PLACE_NONE. */
static inline uint32_t located(const Work *w, uint32_t v) {
  if (w->role[v] == ROLE_SHARED || w->role[v] == ROLE_ALIAS)
    v = w->same[v];
  return w->role[v] == ROLE_PLACE || w->role[v] == ROLE_AREA ? w->place[v]
                                                             : PLACE_NONE;
}

/* parts.c. The first value of a register, and how many a type has. */
static inline uint32_t value_of(const Work *w, unsigned reg) {
  return w->base[reg - w->f->first];
}
unsigned wide_parts(const Work *, unsigned type);
static inline unsigned parts_of(const Work *w, unsigned type) {
  return type <= BOOL ? 1 : wide_parts(w, type);
}
/* Numbers the values of the function and returns how many there are. */
unsigned number_values(Work *);
typedef struct {
  uint32_t first, n;
} Range;
/* Values that an instruction copies as they are, from a register `reg` as a
   whole or, with NOWHERE, from others. */
typedef struct {
  uint32_t to, from, n, reg;
} Copy;
enum { COPIES = MEMBERS, READS = MEMBERS + HANDLES };
unsigned copies(const Work *, unsigned at, Copy out[COPIES]);
unsigned reads_of(const Work *, unsigned at, Range out[READS]);
Range writes_of(const Work *, unsigned at);
bool disturbs(const Work *, unsigned at);
bool reads_late(const Work *, unsigned at);
/* Which part of a register is the address of one of its buffers. The length
   follows it. */
unsigned buffer_part(const Work *, unsigned reg, unsigned buffer);
/* How many buffers a DROP or a REPLACE releases. */
unsigned dropped_buffers(const Work *, const Inst *);
unsigned replaced_buffers(const Work *, const Inst *, unsigned *first);
/* Whether it makes an array in the frame, and of how many words. One of at most
   INLINE_WORDS is filled word by word. */
enum { INLINE_WORDS = 8 };
static inline bool frame_array(const Inst *i) {
  return i->op == ARRAY || i->op == COPY;
}
unsigned array_words(const Work *, unsigned at);
typedef struct {
  unsigned arguments, results;
} Words;
Words words_of(const Work *, const Function *callee);
/* Works on scalars, one value each, and copies none. */
static inline bool plain(unsigned op) {
  return op <= NOT || (op >= BAND && op <= ALIGN_OF);
}
/* The instruction whose constant is all that a call can give, or NULL: its
   function takes nothing, has no slot and no more than that instruction and the
   return of it. A call like that needs no code, as long as anything may be left
   out. */
static inline const Inst *constant_call(const Work *w, const Inst *i) {
  if (i->op != CALL || i->n || w->every_check)
    return NULL;
  const Function *g = &w->p->f[i->target];
  const Block *b = &w->p->blocks[g->block];
  const Inst *only = &w->p->ins[g->first];
  bool gives = !g->arity && g->slot == g->slot_end &&
               g->block_end - g->block == 1 && g->end - g->first == 1 &&
               b->term == RETURN && b->value == g->first && g->returns != UNIT;
  return gives && (only->op == CONSTANT || only->op == SIZE_OF ||
                   only->op == ALIGN_OF)
             ? only
             : NULL;
}
/* The constant that a scalar register is, wherever it is defined. */
static inline bool constant_value(const Work *w, unsigned reg, uint64_t *v) {
  const Inst *i = &w->p->ins[reg];
  if (i->op == CALL && !(i = constant_call(w, i)))
    return false;
  if (i->op == CONSTANT)
    *v = i->value;
  else if (i->op == SIZE_OF)
    *v = shape_of(w->p, w->layout, i->target).size;
  else if (i->op == ALIGN_OF)
    *v = shape_of(w->p, w->layout, i->target).align;
  else if (i->op == LEN && frame_array(&w->p->ins[i->arg[0]]))
    *v = w->extent[i->arg[0] - w->f->first];
  else
    return false;
  return true;
}

/* Whether an earlier division has left the result of this one in its place. */
static inline bool divided_before(const Work *w, unsigned at) {
  return w->partner[at - w->f->first] == at;
}
static inline bool leaves(const Work *w, unsigned at, unsigned what) {
  return w->omit[at - w->f->first] & what;
}

/* carry.c. Decides what is left out, repeated and claimed. */
size_t inference_size(size_t values, size_t blocks);
Inference *inference_at(void *, size_t values, size_t blocks);
void infer_facts(Work *);
/* profile.c. The first thing in the program that the backend does not take, as
   a diagnostic, or true. */
bool in_profile(const Program *, bool with_netx, Error *);
/* Whether the program needs the state of the runtime. */
bool allocates(const IR *);
/* live.c */
void analyze(Work *, unsigned function);
/* allocate.c. The registers a target lends out. */
typedef struct {
  const unsigned char *scratch, *kept; /* a call may change the first */
  const unsigned char *argument;       /* where a call takes its first */
  unsigned nscratch, nkept, narguments;
  unsigned nresults; /* words of a result that registers hand over */
} Registers;
void allocate(Work *, const Registers *);
/* Lays out the frame once every register that is used is known. */
void lay_out(Work *, const Registers *);

/* turn.c. In which order the code of the blocks lies. */
void arrange(Work *);

/* The text of the program as it grows. */
typedef struct {
  unsigned char *text;
  uint32_t size, room;
  Link *links;
  uint32_t nlinks, link_room;
  uint32_t *start, *end; /* by function, then by entry of a library */
  bool full;             /* over a limit rather than out of memory */
} Code;
enum { TEXT_MOST = 1 << 28 };   /* bytes of native code in one program */
enum { ARM64_REACH = 1 << 27 }; /* and what a call of ARM64 reaches of it */
bool code_reserve(Code *, uint32_t bytes, uint32_t links);

/* x64/select.c. One function as machine instructions, and x64/encode.c their
   bytes, with the offset of each block left in Work. */
typedef struct Selection Selection;
Selection *selection_open(Work *, bool arm64);
void selection_close(Selection *);
/* The second when the runtime keeps one for itself. */
extern const Registers x64_registers, x64_fewer_registers;
bool x64_select(Selection *, Work *);
/* x64/steady.c. Constants that loops keep in registers that are left over. */
void x64_steady(Work *, const Registers *);
bool x64_encode(const Selection *, Work *, Code *);
/* x64/runtime.c. The entry of the process and the routines that functions call,
   from the one of the fixed runtimes that has what the program needs. */
typedef struct {
  bool memory;  /* regions or owned buffers */
  bool streams; /* host operations */
  Mode mode;
  /* Any of these comes with the first two, and the others with the first. */
  bool arguments, files, network;
  bool linked; /* on Linux, the archive of std::netx and the C library */
} Needs;
bool x64_runtime(Code *, Needs, System, uint32_t main_id, uint32_t *entry,
                 uint32_t routine[ROUTINES]);
/* arm64. The same for ARM64 on macOS, from the operations that x64 selects. */
extern const Registers arm64_registers, arm64_fewer_registers;
bool arm64_encode(const Selection *, Work *, Code *);
bool arm64_runtime(Code *, Needs, uint32_t main_id, uint32_t *entry,
                   uint32_t routine[ROUTINES]);
bool arm64_export(Code *, const IR *, uint32_t function);
bool arm64_library_runtime(Code *, uint32_t *entry, uint32_t routine[ROUTINES]);
/* inline.c. The program with short functions in the place of their calls, or
   NULL if it has no such call. The caller frees it. False without memory. */
bool inline_calls(const IR *, IR **);
/* library.c. The functions of the root module that a library exports, in order
   or a diagnostic. */
bool exports_of(const Program *, const Source *root, uint32_t list[FUNCS],
                uint32_t *count, Error *);
/* x64/library.c. The entry of a function for C, and the runtime of a library
   behind all of them. */
bool x64_export(Code *, const IR *, uint32_t function);
bool x64_library_runtime(Code *, System, uint32_t *entry,
                         uint32_t routine[ROUTINES]);
/* elf.c and macho.c. The object of each system. */
/* elf.c. What the local names of an object are made of. */
extern const char *const routine_name[];
unsigned digits(uint32_t);
unsigned write_number(char *to, uint32_t v); /* how many bytes it took */
bool write_elf(const Text *, unsigned char **out, size_t *size);
bool write_macho(const Text *, unsigned char **out, size_t *size);
/* image.c. Only for a process of Linux. */
bool write_image(const Text *, unsigned char **out, size_t *size);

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
  uint32_t repeated;        /* functions that got every check after a refusal */
} Observer;
bool emit_observed(const Program *, const Target *, Object *, Error *,
                   Observer *);
bool emit_observed_mode(const Program *, const Target *, Mode, Object *,
                        Error *, Observer *);
#endif
