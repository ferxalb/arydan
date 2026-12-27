#ifndef ERYDAN_DRIVER_PART_H
#define ERYDAN_DRIVER_PART_H
/* A part of the driver that is machine code is called as a library is: a trap
   is a value. Here it ends the process, as it does in the C of the same part,
   so that both builds behave alike. Include behind the header of a part. */
#include <stdio.h>
#include <stdlib.h>
static inline void ran(EryTrap trap) {
  if (!trap.code)
    return;
  fprintf(stderr, "E%03u %u %u\n", (unsigned)trap.code, (unsigned)trap.start,
          (unsigned)trap.end);
  _Exit(121);
}
#endif
