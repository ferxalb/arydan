#ifndef GRANTED_H
#define GRANTED_H
/* The arguments and files of the process that a runtime runs in, for tests
   alone: what the system says to each call, what it demands of the call, and by
   a model of its own what the routine has to answer. World.c asks here for the
   bytes and the calls that the rest of a World knows nothing of. */
#include "world.h"
enum { GIVEN = 5 }; /* the most words that a process starts with */
/* What one routine is asked, and the answers of the system in order. */
struct Access {
  bool creates;
  const unsigned char *path; /* a readable byte for each of its first 256 */
  uint64_t path_at, path_n;
  uint64_t at, n;       /* the slice */
  unsigned interrupted; /* how often openat is, before its answer */
  int64_t opened, examined, closed;
  uint32_t mode;
  int64_t answer[ANSWERS]; /* to each read or write */
  unsigned answers;
  /* What has happened. */
  unsigned opens, looks, asked, closes;
  uint64_t done;
  unsigned char *bytes; /* where an argument goes, or NULL */
};
/* The words that the process starts with, the first its name. */
typedef struct {
  unsigned count;
  uint32_t more; /* the process says that there are so many besides */
  uint64_t at[GIVEN];
  const unsigned char *bytes[GIVEN];
  size_t n[GIVEN];
} StartWords;
extern StartWords start_words;
/* Puts them where the stack of a process begins, which is at `sp`. */
void give(World *w, uint64_t sp);
/* A byte of a name, of a slice for an argument, of a word or of where the
   addresses of the words are. NULL if the code may not use it now. */
unsigned char *granted(World *w, uint64_t at, bool write);
/* A system call of one of these routines. */
uint64_t grant(World *w);
/* All that is asked of the routines. The long words come last. */
void accesses(World *w);
#endif
