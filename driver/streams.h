#ifndef ERYDAN_DRIVER_STREAMS_H
#define ERYDAN_DRIVER_STREAMS_H
/* Running an application here: the interpreter with the standard streams of
   this process, and the ends that a built application has. */
#include "erydan/ery.h"
/* Gives the exit status. A trap goes to the standard error as text. */
int run_application(const Program *);
#endif
