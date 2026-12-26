#ifndef EXCUSED_H
#define EXCUSED_H
/* Changes of the runtimes that make no difference, and why: that is the model
   under which the two instructions are the same. The list is written by hand
   and has to be exact, so it shows what the suite `runtime` sees. */
#include <stdbool.h>
#include <stddef.h>
typedef enum {
  HALF,    /* only the lower part is looked at, or the upper one is 0 */
  ROOM,    /* more room on the stack, or 63 bytes of it for 22 of text */
  NUMBERS, /* the condition is the same for every number there can be */
  ZERO,    /* what it is combined with is 0, or the bits of both are apart */
  SYSTEM,  /* the system looks at whole pages, at an int or at 8 bits */
  PLACE,   /* no mapping has an address between the two */
  UNREAD,  /* nothing reads what is different */
  COUNTS,  /* two numbers of the state are the same here */
  NEVER,   /* it cannot be reached: the process has ended, or the system would
              refuse to take back a mapping that it gave */
  ALIKE, /* another way through the code does the same: it makes an address or a
            0 again, ends in another routine that has nothing to do, or gives
            120 as a result or as what stands for one */
  REASONS
} Reason;
extern const char *const reason_names[REASONS];
/* The reason why a change of the instruction at an offset makes no difference,
   or REASONS if none is known. The names of changes are those of runtime.c. */
Reason excuse(bool stateful, bool host, size_t at, const char *name);
/* The same for what only the runtime for arguments and files has. */
Reason excuse_access(size_t at, const char *name);
#endif
