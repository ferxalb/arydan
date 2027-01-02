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
  /* The most words a frame may have: one for every value, those of the arrays
     and those that hand values over. */
  FRAME_WORDS =
      3 * OPS + SLOTS + 2 * AGG_CELLS + ARRAY_CELLS + ARGS * AGG_BYTES + 32
};
/* A place in the code that the linker fills in: the 4 bytes at `at` become the
   distance to the function `target`, or to the trap routine. */
typedef struct {
  uint32_t at, target;
} Link;
/* The routines of the runtime that a function may call, as targets of a link.
   Only a program that allocates has those for buffers, only one that uses the
   standard streams or is an application those for bytes, and only one that uses
   arguments, files or sockets those for them, with all the others. */
enum {
  ROUTINE_TRAP,
  ROUTINE_ENTER,       /* a region opens */
  ROUTINE_LEAVE,       /* and closes, with a release of each of its buffers */
  ROUTINE_ALLOC,       /* a zeroed buffer of the innermost region */
  ROUTINE_NEW,         /* a zeroed buffer with an owner */
  ROUTINE_DROP,        /* the release of one */
  ROUTINE_READ,        /* bytes of the standard input into a loan */
  ROUTINE_WRITE,       /* the bytes of a slice to the standard output */
  ROUTINE_ERROR,       /* and to the standard error */
  ROUTINE_COUNT,       /* how many arguments there are */
  ROUTINE_ARGUMENT,    /* the bytes of one into a loan */
  ROUTINE_READ_FILE,   /* the bytes of a file into a loan */
  ROUTINE_CREATE_FILE, /* a new file with the bytes of a slice */
  ROUTINE_CLOCK,       /* the time */
  ROUTINE_LISTEN,      /* a listener at an endpoint, for a cell */
  ROUTINE_CONNECT,     /* a connection to one, or how far it is */
  ROUTINE_WAIT,        /* for any of the sockets in a slice of cells */
  ROUTINE_READABLE,    /* waits for something to receive or accept */
  ROUTINE_WRITABLE,    /* and for room to send */
  ROUTINE_ACCEPT,      /* a connection of a listener, for another cell */
  ROUTINE_RECEIVE,     /* the bytes of a connection into a loan */
  ROUTINE_SEND,        /* and those of a slice to one */
  ROUTINE_CLOSE,       /* the end of a socket before that of its buffer */
  ROUTINE_RETURN,      /* of a library: the end of a call from outside */
  ROUTINES
};
/* What a link may reach outside of the text. First what the runtime calls of the
   system where that is a library, as macOS has it. Each is one function there,
   and only an adapter of the runtime has a link to it. Then the operations of
   std::netx, which the code of a program calls. */
enum {
  EXTERNAL_READ,
  EXTERNAL_WRITE,
  EXTERNAL_CLOSE,
  EXTERNAL_EXIT,
  EXTERNAL_ERRNO,
  EXTERNAL_SIGACTION,
  EXTERNAL_MMAP,
  EXTERNAL_MUNMAP,
  EXTERNAL_OPENAT,
  EXTERNAL_FSTAT,
  EXTERNAL_CLOCK,
  EXTERNAL_FCNTL,
  EXTERNAL_SOCKET,
  EXTERNAL_ACCEPT,
  EXTERNAL_SETSOCKOPT,
  EXTERNAL_BIND,
  EXTERNAL_LISTEN,
  EXTERNAL_GETSOCKNAME,
  EXTERNAL_CONNECT,
  EXTERNAL_POLL,
  EXTERNAL_GETSOCKOPT,
  EXTERNAL_KQUEUE,
  EXTERNAL_KEVENT,
  EXTERNAL_NETX_BIND,
  EXTERNAL_NETX_CONNECT,
  EXTERNAL_NETX_ACCEPT,
  EXTERNAL_NETX_RECV,
  EXTERNAL_NETX_SEND,
  EXTERNAL_NETX_WAIT,
  EXTERNAL_NETX_CTL,
  EXTERNAL_NETX_TLS_CONFIG,
  EXTERNAL_NETX_RESOLVE,
  EXTERNALS,
  /* Only for Linux, in a program that has the C library: what prepares it. */
  EXTERNAL_START = EXTERNALS,
  LINKED_EXTERNALS
};
static inline bool is_external_netx(uint32_t external) {
  return external >= EXTERNAL_NETX_BIND && external <= EXTERNAL_NETX_RESOLVE;
}
#define LINK_ROUTINE(k) (UINT32_MAX - (uint32_t)(k))
#define LINK_TRAP LINK_ROUTINE(ROUTINE_TRAP)
#define LINK_EXTERNAL(k) (UINT32_MAX - ROUTINES - (uint32_t)(k))
/* What is missing in the code of an instruction, since it is known. */
enum {
  OMIT_FIRST = 1,  /* its first check */
  OMIT_SECOND = 2, /* its second */
  OMIT_ACCESS = 4, /* the read of the element: another value has it */
  OMIT_CALL = 8    /* the call: its function does nothing but give a constant */
};
/* Something that holds whenever a block is entered. */
enum {
  FACT_ORDER = 1, /* value a and k more are at most value b, as whole numbers */
  FACT_ELEMENT,   /* value a is what the storage at address b holds at index c,
                     or at index k without a c */
  FACT_DONE       /* the place of register a, counted from the first of the
                     function, holds the quotient or rest that it will be, for
                     the operands b and c */
};
enum { FACTS = 32 };        /* the most of one block */
#define NO_VALUE UINT32_MAX /* in an order, the number 0 */
typedef struct {
  uint32_t block;
  unsigned char kind, type; /* the type of an element */
  uint32_t a, b, c;
  int64_t k;
} Fact;
/* A constant that a register holds whenever one of these blocks is entered. */
typedef struct {
  uint32_t first, last; /* blocks, both of them included */
  uint32_t before;      /* the one that sets it, which nobody has to believe */
  uint32_t reg;         /* its hardware number */
  uint64_t value;
} Steady;
/* What the maker says about the code of one function. Values are counted in the
   order of the registers of the function, then of its slots. One of them stands
   for a scalar and for a register that holds nothing. Storage is two, its
   address and then its length. A struct is one for each scalar in it and two
   for each buffer, in order of declaration with nested structs expanded.

   The address of an ARRAY or COPY is a part of the frame. Its place is the word
   of the frame where it starts, the one with the lowest address, and it takes
   as many words upwards as its elements need, and one more. */
typedef struct {
  const unsigned char *code;
  uint32_t size;
  const Link *links; /* by increasing `at`, which counts from `code` */
  uint32_t nlinks;
  /* How many values and blocks it speaks of, which have to be those of the
     function, since the arrays below are as long as these say. */
  uint32_t values, blocks;
  const uint32_t *block;  /* where the code of each block starts, one after the
                             other as they lie, and where the last ends */
  const uint32_t *turn;   /* which block lies at each of these places, the first
                             one at the first. NULL: each at its own number */
  const uint32_t *place;  /* by value */
  const uint32_t *global; /* the values that cross from block to block */
  uint32_t nglobal;
  const uint64_t *live; /* for each block, one bit for each global value that it
                           expects in its place on entry */
  uint32_t words;       /* of one block */
  /* The rest is what the code leaves out, and why it may. All of it can be
     absent. */
  const uint64_t *known;     /* like `live`, for values that are only spoken of
                                below and that no code of the block reads: they are
                                known on entry and have no place */
  const unsigned char *omit; /* by instruction of the function: OMIT_ */
  const Fact *facts;         /* by increasing block */
  uint32_t nfacts;
  const Steady *steady;
  uint32_t nsteady;
} Claim;
typedef struct Witness Witness;
/* A workspace for the functions of one program, or NULL without memory. Calls
   of short functions are read as what these do, so a claim counts the registers
   and instructions of `witness_reading`. */
Witness *witness_open(const IR *, const Layout *);
/* The code is for a library, where r15 is the runtime's in every program. */
void witness_library(Witness *);
/* The code is for ARM64. */
void witness_arm64(Witness *);
void witness_close(Witness *);
/* inline.c. That program, or NULL if it is the one that is given. The caller
   frees it. False without memory. */
bool witness_reading(const IR *, IR **);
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
  const uint32_t *start, *end; /* by function, then by entry of a library */
  uint32_t nf, main_id;
  System system;              /* whose object it goes into */
  Isa isa;                    /* and for which machine */
  Mode mode;                  /* how the process has to end */
  uint32_t entry;             /* where the runtime begins */
  uint32_t routine[ROUTINES]; /* and its routines, 0 for those it lacks */
  const IR *p; /* whose effects are what the runtime may have. NULL for none */
  /* Only of a library: the functions that it exports, and the source of the
     root module, which has their names. */
  const uint32_t *exported;
  uint32_t nexported;
  const unsigned char *source;
  size_t source_bytes;
} Text;
enum {
  EXPORT_PREFIX = 4
}; /* the length of ery_, which each name begins with */
/* Whether these bytes are an ELF64 relocatable file for x86-64 with exactly
   this text, these relocations and nothing that executes or writes besides. */
bool witness_object(const Text *, const unsigned char *, size_t);
/* runtimes.c. Whether functions and entries follow one another with only int3
   between them, and what ends the text is a runtime for its system that was
   reviewed, that ends the process as it should or is one of a library, that has
   what the operations of the program need and no more, and that calls main and,
   on macOS, the system where it was reviewed to. `routine` is where in the text
   each routine is, 0 for one that is not there. */
bool witness_runtime(const Text *, uint32_t routine[ROUTINES]);
/* Where a link into the text has to lead. False for any other. */
bool witness_target(const Text *, const uint32_t routine[ROUTINES],
                    uint32_t target, uint32_t *to);
/* macho.c. The same for macOS: whether these bytes are a Mach-O relocatable
   file with exactly this text and its calls of the system, and whether an
   executable that a linker made of it has that text, reaches those functions in
   libSystem and has no other code, writable memory that runs or library. */
bool witness_macho(const Text *, const unsigned char *, size_t);
bool witness_macho_dylib(const unsigned char *object, size_t,
                         const unsigned char *bytes, size_t, const char *install);
bool witness_macho_image(const unsigned char *object, size_t,
                         const unsigned char *, size_t);
/* library.c. Whether a library exports what it has to, and each entry has the
   bytes that lead from the convention of C to its function and back. */
bool witness_exports(const Text *);
/* library_arm64.c. The k-th of these on ARM64, whose links begin with `link`. */
bool witness_entry_arm64(const Text *, uint32_t k, uint32_t *link);
/* Whether these bytes are a static executable whose only executable
   bytes are the text of that object with every link resolved, which starts at
   its entry, and in which nothing is both writable and executable. */
bool witness_image(const unsigned char *object, size_t, const unsigned char *,
                   size_t);
/* linked.c. The same for one with the runtime of std::netx, which a linker made
   with that and with libraries that are loaded. Its executable bytes are the
   text of the object, what the archive has and the jumps into the libraries. */
bool witness_linked_image(const unsigned char *object, size_t,
                          const unsigned char *, size_t);
/* And for a library that is loaded itself: it has that text alone, offers
   exactly the global symbols of the object, needs no other library and runs
   nothing as it loads. `name` is the one it gives itself. */
bool witness_elf_shared(const unsigned char *object, size_t,
                        const unsigned char *, size_t, const char *name);
/* The same for one that was made without a linker, of which there is only one
   form, so that no byte of the file is left unsaid. */
bool witness_direct(const unsigned char *object, size_t, const unsigned char *,
                    size_t);
#endif
