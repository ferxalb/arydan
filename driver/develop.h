#ifndef ERYDAN_DRIVER_DEVELOP_H
#define ERYDAN_DRIVER_DEVELOP_H
#include <stdbool.h>
/* The commands for people: projects and single files, with diagnostics to read.
   False if the command line is one of the versioned protocol, or none. */
bool develop(int argc, char **argv, int *status);
#endif
