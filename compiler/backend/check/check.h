#ifndef CHECK_H
#define CHECK_H
/* The witness of native code. It depends on EryIR and on nothing that made the
   code: not on selection, allocation, frames or encoding. Whoever makes code
   hands over the bytes and a Claim, and the witness believes neither.

   It decodes the bytes of each block and follows them and the EryIR of the same
   block at once, giving every value a term. Code is accepted only if both reach
   the same traps, calls, branches and results with the same terms, in the same
   order. See docs/internals/native.md for what that does and does not show. */
#include "ir/internal.h"
/* Where a claim says that a value lies at the entry of a block. */
enum {
  PLACE_NONE = 0,
  PLACE_REG = 1,    /* + the hardware number of a general register */
  PLACE_FRAME = 32, /* + w: the 8 bytes at the entry stack pointer - 8(w+1) */
  FRAME_WORDS = OPS + SLOTS + 32 /* the most words a frame may have */
};
/* A place in the code that the linker fills in: the 4 bytes at `at` become the
   distance to the function `target`, or to the trap routine. */
typedef struct {
  uint32_t at, target;
} Link;
#define LINK_TRAP UINT32_MAX
/* What the maker says about the code of one function. Values are counted from
   the first register of the function, then its slots. */
typedef struct {
  const unsigned char *code;
  uint32_t size;
  const Link *links; /* by increasing `at`, which counts from `code` */
  uint32_t nlinks;
  const uint32_t *block;  /* where each block starts, and where the last ends */
  const uint32_t *place;  /* by value */
  const uint32_t *global; /* the values that cross from block to block */
  uint32_t nglobal;
  const uint64_t *live; /* for each block, one bit for each global value that it
                           expects in its place on entry */
  uint32_t words;       /* of one block */
} Claim;
typedef struct Witness Witness;
/* A workspace for the functions of one program, or NULL without memory. */
Witness *witness_open(const IR *, const Layout *);
void witness_close(Witness *);
/* Whether the code does what function k says. */
bool witness_function(Witness *, unsigned k, const Claim *);
/* Why the last refusal happened, as a fixed string. */
const char *witness_reason(const Witness *);

/* object.c. The text and links of a whole program, as the witness saw them
   function by function. */
typedef struct {
  const unsigned char *text; /* functions, then the fixed runtime */
  uint32_t size;
  const Link *links; /* by increasing `at` */
  uint32_t nlinks;
  const uint32_t *start, *end; /* by function */
  uint32_t nf, main_id;
  uint32_t entry, trap; /* where the runtime begins and reports a trap */
} Text;
/* Whether these bytes are an ELF64 relocatable file for x86-64 with exactly
   this text, these relocations and nothing that executes or writes besides. */
bool witness_object(const Text *, const unsigned char *, size_t);
/* Whether these bytes are a static executable whose only executable
   bytes are the text of that object with every link resolved, which starts at
   its entry, and in which nothing is both writable and executable. */
bool witness_image(const unsigned char *object, size_t, const unsigned char *,
                   size_t);
#endif
