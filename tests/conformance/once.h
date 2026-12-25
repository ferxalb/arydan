/* Native code for a program whose every function is right at the first attempt.
   The generator makes a function again, with all its checks, if the witness
   does not see why some may be missing. That keeps valid programs building, but
   it says that the two disagree, so a test that lets it pass would hide it. */
#ifndef ONCE_H
#define ONCE_H
#include "erydan/ery.h"
/* As emit_native, but false with E505 if any function was made again. */
bool emit_once(const Program *, const Target *, Object *, Error *);
#endif
