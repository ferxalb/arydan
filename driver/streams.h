#ifndef ERYDAN_DRIVER_STREAMS_H
#define ERYDAN_DRIVER_STREAMS_H
/* Running an application here: the interpreter with the standard streams of
   this process, arguments and perhaps files and the network, and the ends that
   a built application has. */
#include "erydan/ery.h"
/* Gives the exit status. A trap goes to the standard error as text. Without
   files or a network a program that uses them is reported like any that cannot
   start. */
int run_application(const Program *, const Files *, const Net *, const Netx *,
                    char **arguments, unsigned count, const Source *);
#endif
