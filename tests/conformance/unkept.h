#ifndef UNKEPT_H
#define UNKEPT_H
/* For the tests of a native runtime of Linux. Its requests for a mapping and
   its returns of one are calls of two routines behind it, which the suite
   `kept` follows. Everything before those is the runtime that enters the kernel
   itself, and the other suites follow that. */
#include <stdbool.h>
#include <stddef.h>
typedef struct {
  size_t map, unmap; /* where the two routines begin */
} Kept;
/* Puts the calls of the system back. `size` becomes that without the routines.
   False if there are no such calls, or one that goes elsewhere. */
bool unkept(unsigned char *code, size_t *size, Kept *at);
#endif
