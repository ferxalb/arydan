#ifndef ERYDAN_DRIVER_INSPECT_H
#define ERYDAN_DRIVER_INSPECT_H
/* The observations of a compiled program, as the versioned contracts in
   schemas. They describe exactly the sources that were compiled. */
#include "erydan/ery.h"
/* Prints a diagnostic and returns the exit status it calls for. */
int report(Error, const Source *);
/* The first inspection version that can name the effects of a program and its
   modules of the library, or 1. */
unsigned least_version(const Program *, const Source *);
/* Inspection versions 2 to 7. An earlier one than the program needs, 1
   included, is reported as E013. */
int inspect(const Program *, const Source *, unsigned version);
#endif
