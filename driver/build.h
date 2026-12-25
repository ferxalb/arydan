#ifndef ERYDAN_DRIVER_BUILD_H
#define ERYDAN_DRIVER_BUILD_H
/* Complete builds on a POSIX host. Both work in a private directory beside the
   output, start one tool with a fixed environment and a deadline, and never
   replace a file. */
#include "erydan/ery.h"
/* Through the host C compiler, at an optimization level such as "-O2". */
bool native(const Program *, Mode, const char *out, char *level);
typedef enum {
  LINK_DONE,
  LINK_FAILED, /* the linker, the file system, or a file that is there */
  LINK_REFUSED /* the linked program is not the object */
} Linked;
/* Through the host linker. Only where one was configured. */
Linked link_native(const Object *, const char *out);
#endif
