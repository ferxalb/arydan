#ifndef ERYDAN_DRIVER_CACHE_H
#define ERYDAN_DRIVER_CACHE_H
/* What a project was built to, kept in its directory build. Only that directory
   is written, and only what is made here is removed from it. */
#include "erydan/ery.h"
#include "modules.h"
typedef enum {
  BACKEND_AUTO,
  BACKEND_NATIVE,
  BACKEND_C,
  BACKEND_WASM
} Backend;
typedef enum { PROFILE_DEBUG, PROFILE_RELEASE } Profile;
typedef struct {
  Backend backend; /* explicit selection, or BACKEND_AUTO */
  Profile profile; /* optimization profile, independent of backend */
  bool files, net; /* what the program may use */
  unsigned test;   /* of the entry, or 0 */
} Plan;
typedef struct {
  char backend[16];      /* "native", "c" or "wasm" */
  char target[32];       /* resolved target name */
  char profile[16];      /* "debug" or "release" */
  char flags[16];        /* "-O0", "-O2" or "-" */
  char runtime[32];      /* "libery_netx.a", "libSystem", "c-host", "none" */
  char verification[32]; /* "witness+image", "wasm-check" or "c-compiler" */
  char sha256[65];       /* SHA-256 of the verified output artifact */
  size_t bytes;          /* byte size of the verified output artifact */
  bool fallback;         /* true only if BACKEND_AUTO could not use native */
  bool reused;           /* true if satisfied from build/cache */
} BuildInfo;
/* Builds a program as a new file. Populates `info` when non-NULL. */
bool make_program(const Program *, const Plan *, const Source *,
                  const char *out, BuildInfo *info, Error *);
/* The same, unless an earlier build had the same sources, compiler, runtime,
   target, backend, profile, flags and permissions. `out` gets its path in the
   cache. Populates `info` when non-NULL. */
bool cached_program(const Program *, const Plan *, const Loaded *,
                    char out[4096], bool *reused, BuildInfo *info, Error *);
/* Takes the directory build for this project. False if it is someone else's. */
bool own_build(void);
/* A copy of a cached file at build/KIND/NAME, which replaces an earlier one.
   Verifies the delivered artifact digest and mode. */
bool deliver(const char *cached, const char *kind, const char *name,
             const BuildInfo *info, char out[4096]);
/* Removes everything that was made in build and nothing else. False if build is
   not of this project. */
bool clean_build(void);
#endif
