#ifndef ERYDAN_DRIVER_INSPECT_H
#define ERYDAN_DRIVER_INSPECT_H
/* The observations of a compiled program, as the versioned contracts in
   schemas. They describe exactly the sources that were compiled. */
#include "erydan/ery.h"
/* Prints a diagnostic and returns the exit status it calls for. */
int report(Error, const Source *);
/* Inspection versions 2 to 5. */
int inspect(const Program *, const Source *, unsigned version);
#endif
