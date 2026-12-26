#ifndef WORLD_H
#define WORLD_H
/* What a native runtime runs in, for tests alone: its memory, the system it
   calls, and a model of the regions and buffers there should be. Each step
   compares the two. Only world.c changes a World, but for how the system is to
   answer, which a scenario sets, and the code. It belongs to the test. */
#include "backend/native/x64/x64.h"
#include "emulate.h"
#include <setjmp.h>
#define TOP UINT64_C(0x7ffd12340000) /* past the stack */
#define BACK (UINT64_C(1) << 40)     /* where a routine returns to */
enum {
  STACK_BYTES = 4096,
  USED = 160, /* the most that a routine takes of the stack */
  USED_FOR_FILES = 264,
  STATE = 304,
  TABLE = 65536,
  BLOCK = 1024,
  ARENA = TABLE + ALLOCS * BLOCK,
  LIVE = 1048576,
  PAGE = 4096,
  ROOM_PAGES = ARENA / PAGE,
  HEADER = 16,
  MAPS = 64,
  TEXT = 64,
  CODE = 1664,
  ANSWERS = 5 /* of the system in one transfer */
};
typedef struct {
  uint64_t at, bytes; /* in whole pages */
  unsigned char head[HEADER];
} Map;
typedef struct {
  uint64_t at, n;
  unsigned width, region; /* the number of open regions, 0 for an owner */
} Buffer;
/* A transfer that a routine is to make, and what the system says to each of its
   calls, in order. */
typedef struct {
  unsigned call, stream; /* the numbers of both */
  uint64_t at, n;
  uint64_t answer[ANSWERS];
  unsigned answers, asked;
} Transfer;
typedef struct Access Access; /* the same for an argument or a file: granted.h */
/* How the system answers a write. */
typedef enum {
  WHOLE,
  SINGLE,
  INTERRUPTED,
  LATER, /* it fails after two bytes */
  NONE_TAKEN,
  FAILING /* and those after it, by `failure` */
} Writes;
enum { WRITES = FAILING + 5 };
typedef struct {
  Emulated m;
  jmp_buf out;
  const char *bad; /* what was wrong */
  bool stateful;
  bool host;          /* it has the routines of the streams */
  bool given;         /* and those of the arguments */
  bool files;         /* and those of files */
  bool application;   /* and is that of an application */
  unsigned ignores; /* 1: a pipe without a reader is an answer, not a signal,
                       2: and so is a file at its limit */
  Transfer *transfer; /* the one that is under way */
  Access *access;     /* or this one */
  uint64_t first;     /* the stack pointer at the start */
  unsigned long patience; /* steps beyond those that all else needs */
  unsigned char code[CODE], stack[STACK_BYTES];
  bool defined[STACK_BYTES];
  uint64_t limit; /* of the stack that the routine may use */
  uint64_t state; /* 0 before the entry has made it */
  uint64_t random;
  unsigned empty; /* whether rax is 0 when a routine is called, 2 for either */
  bool edge;      /* the text of a trap goes on below a multiple of 256 */
  /* The system. */
  Map map[MAPS];
  unsigned maps, asked, refuse; /* the mapping to refuse, from 1, or 0 */
  uint64_t error;               /* and what it says then */
  unsigned layout;              /* where mappings come */
  uint64_t next;
  bool keeps; /* a release of memory fails */
  Writes writes;
  unsigned written, answers;
  char text[TEXT];
  unsigned status;
  /* The model. */
  unsigned char *arena; /* its contents, or NULL */
  unsigned char *room;  /* where the contents are, kept from one to the next */
  bool touched[ROOM_PAGES]; /* the pages of it that may hold anything but 0 */
  uint64_t arena_at;
  bool taken[ALLOCS]; /* the blocks of live buffers */
  Buffer buffer[ALLOCS + 1];
  unsigned buffers, large, regions, records;
  unsigned peak; /* the most buffers there were, for which records are used */
  uint64_t live;
  uint64_t foreign; /* two words that no runtime made */
  unsigned char words[2 * HEADER];
  unsigned long steps;
  bool seen[CODE]; /* which instructions have run */
} World;
extern uint32_t routine[ROUTINES]; /* where the routines start */
/* Leaves by `out`, with what was wrong. */
void demand(World *w, bool holds, const char *why);
/* Any number, the same in every run. */
uint64_t any(World *w);
unsigned pick(World *w, unsigned n);
/* The memory that the code may use now. */
unsigned char *reach(void *context, uint64_t at, bool write);
void set_word(World *w, uint64_t at, unsigned bytes, uint64_t v);
/* From the start of the process to `main`. */
void start(World *w, unsigned layout);
/* The steps of a program. */
void traps(World *w, uint32_t at, unsigned code, uint32_t first, uint32_t last);
void returns(World *w, uint64_t value);
void opens(World *w);
void closes(World *w);
void drops(World *w, unsigned k);
/* False if the process ended in the trap that it should. `refuse`: which of the
   mappings that this asks for, from 1. */
bool makes(World *w, bool owned, uint64_t n, unsigned width, unsigned refuse);
/* One transfer through a routine, and what that has to say in the end. */
void moves(World *w, unsigned at, Transfer t, uint64_t expected);
/* Calls a routine that has to come back and to leave the memory as it is, with
   these in the first registers for arguments, and gives rax. */
uint64_t asks(World *w, unsigned at, const uint64_t with[4]);
/* The number that the last buffer made has. */
uint32_t record_of(const World *w);
/* A misuse, which has to stop the process. */
void stops(World *w, uint32_t at, uint64_t di);
#endif
