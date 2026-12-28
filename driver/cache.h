#ifndef ERYDAN_DRIVER_CACHE_H
#define ERYDAN_DRIVER_CACHE_H
/* What a project was built to, kept in its directory build. Only that directory
   is written, and only what is made here is removed from it. */
#include "erydan/ery.h"
#include "modules.h"
typedef struct {
  bool wasm;
  bool release;    /* optimized, through the C compiler */
  bool files, net; /* what the program may use */
  unsigned test;   /* of the entry, or 0 */
} Plan;
/* Builds a program as a new file. The error is one that report can state. */
bool make_program(const Program *, const Plan *, const Source *,
                  const char *out, Error *);
/* The same, unless an earlier build had the same sources, compiler, runtime,
   target, options and permissions. `out` gets its path in the cache. */
bool cached_program(const Program *, const Plan *, const Loaded *,
                    char out[4096], bool *reused, Error *);
/* Takes the directory build for this project. False if it is someone else's. */
bool own_build(void);
/* A copy of a cached file at build/KIND/NAME, which replaces an earlier one. */
bool deliver(const char *cached, const char *kind, const char *name,
             char out[4096]);
/* Removes everything that was made in build and nothing else. False if build is
   not of this project. */
bool clean_build(void);
#endif
