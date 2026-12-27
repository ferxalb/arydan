#ifndef BACKEND_WASM_UNIT_H
#define BACKEND_WASM_UNIT_H
/* A module while it is made. emit.c owns it, and lower.c writes the table. */
#include "backend/wasm/wasm.h"
enum { HEAD = 8, STEP = 12, BLOCK = 6 };
typedef struct {
  const Program *program;
  const IR *p;
  const Source *root;
  Error *e;
  Layout layout;
  uint32_t position[PROGRAM_FUNCS]; /* in the module, plus 1. 0 is not needed */
  uint32_t order[PROGRAM_FUNCS];
  uint32_t exports[FUNCS + 1];
  unsigned needed, exported;
  uint32_t arrays;  /* bytes of all fixed arrays */
  uint32_t results; /* and of the place where structs are handed back */
  uint32_t marks;   /* where a region keeps what there was before it */
  bool allocates;
  /* The function at hand: the table, how much of it is used, the record of the
     first scalar of each instruction and the first local slot of each slot. */
  uint32_t *table;
  size_t size;
  uint32_t first[OPS], slot[SLOTS];
  uint32_t *work, *facts;
  size_t pooled, coded;
  unsigned char body[WASM_BYTES], code[WASM_BYTES], head[WASM_BYTES];
  unsigned char pool[ARRAY_CELLS * 8];
} Unit;
/* Whether the profile has this instruction with its types. */
bool wasm_takes(const Unit *, const Inst *);
/* What the storage of an ARRAY or COPY takes. */
uint32_t wasm_storage(const IR *, const Inst *);
/* The type of a scalar, or 0. */
uint32_t wasm_scalar(const IR *, unsigned type);
uint32_t wasm_value(const IR *, const Inst *);
/* The scalars of a type that owns nothing. */
unsigned wasm_leaves(const Unit *, unsigned type, uint32_t *types);
/* Writes the table of function k. Its arrays begin at `fixed`, which moves on.
   False without memory. */
bool wasm_table(Unit *, unsigned k, uint32_t *fixed);
#endif
