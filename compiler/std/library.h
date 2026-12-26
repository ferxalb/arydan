#ifndef LIBRARY_H
#define LIBRARY_H
/* The modules that "import std::name" finds. They are written in Erydan and are
   part of the compiler, so no file of a host is involved. */
#include "erydan/ery.h"
enum { LIBRARY = STANDARD_MODULES };
/* By name, "std::" included, which no module of a caller can have. */
extern const Source library[LIBRARY];
#endif
