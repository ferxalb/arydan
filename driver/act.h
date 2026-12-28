#ifndef ERYDAN_DRIVER_ACT_H
#define ERYDAN_DRIVER_ACT_H
#include "command.h"
/* Does what `command` asks for with a program and prints the record of it.
   Gives the exit status. */
int execute(const Program *, const char *command, const Request *,
            const Source *);
#endif
