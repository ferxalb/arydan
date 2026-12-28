#ifndef ERYDAN_DRIVER_MODULES_H
#define ERYDAN_DRIVER_MODULES_H
/* The sources of one program. The loader owns every name and text. */
#include "erydan/ery.h"
typedef struct {
  /* 0 is the root, which has no name. The library has room after the rest. */
  Source source[MODULES + STANDARD_MODULES];
  unsigned char edition[MODULES + STANDARD_MODULES];
  unsigned count;
  /* How the edition of a source is found. Nothing here means Classic. */
  enum { ALL_CLASSIC, ALL_2026, BY_CONTENT } choose;
  const char (*classic)[64]; /* modules that are Classic whatever `choose` is */
  unsigned nclassic;
  /* A second directory for modules, or NULL. A name in both is ambiguous. */
  const char *beside;
  bool aside[MODULES]; /* the source is from there */
} Loaded;
/* Reads the file as source[0], and then what load_modules does. */
bool load_program(Loaded *, const char *root, Error *);
/* Reads every module that source[0] reaches, each as <name>.ery in the
   directory of `root`. False with E014, or with the failure of the source that
   source.. names. Release with unload in both cases. */
bool load_modules(Loaded *, const char *root, Error *);
void unload(Loaded *);
#endif
