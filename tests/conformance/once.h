/* Native code for a program whose every function is right at the first attempt.
   The generator makes a function again, with all its checks, if the witness
   does not see why some may be missing. That keeps valid programs building, but
   it says that the two disagree, so a test that lets it pass would hide it. */
#ifndef ONCE_H
#define ONCE_H
#include "erydan/ery.h"
/* The program with short functions in the place of their calls, which the
   generator and the witness make each in its own way. False if they differ, or
   if it is not valid. Otherwise the caller frees it, and NULL means that no
   call goes. */
bool expand_once(const Program *, Program **);
/* As emit_native, but false with E505 if any function was made again or
   the two do not expand the program to the same. */
bool emit_once(const Program *, const Target *, Object *, Error *);
#endif
