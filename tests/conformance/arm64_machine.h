#ifndef ARM64_MACHINE_H
#define ARM64_MACHINE_H
/* A processor for whole programs of ARM64 as object files for macOS, written
   for tests alone, so that what the compiler makes for that system is followed
   on every host. It is not that system and shows nothing about its linker or
   its timing.

   It knows the instructions that generated code and its runtime are made of
   and their neighbours, from their own description and not from what the
   compiler reads or writes. It asks for every byte of memory whether that may
   be read or written, stands in for the few functions of the system that a
   program without files or sockets calls, and takes from each of them what a
   call may take: x0 to x17, the flags and the memory below the stack. */
#include "erydan/ery.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
  /* What the program meets. */
  const char *input;
  size_t input_bytes;
  unsigned fail_map; /* which mapping the system refuses, from 1, or none */
  uint64_t most;     /* instructions, or 0 for a number that is enough */
  /* What came of it. `wrong` says why it did not end by itself, or is NULL. */
  const char *wrong;
  int status;
  char output[2][4096]; /* to each stream */
  size_t written[2];
  unsigned maps, unmaps;
  uint64_t steps;
} ArmRun;
/* Whether the program ended by itself. */
bool arm64_run(const Object *, ArmRun *);
/* Makes the program for ARM64, each function right at the first attempt, and
   follows it: once as it is, and with each of its mappings refused, of which
   there have to be `maps`. NULL if it prints `want` and otherwise what is
   wrong. */
const char *arm64_differs(const Program *, const char *want, unsigned maps);
#endif
