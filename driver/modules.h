#ifndef ERYDAN_DRIVER_MODULES_H
#define ERYDAN_DRIVER_MODULES_H
/* The sources of one program. The loader owns every name and text. */
#include "erydan/ery.h"
typedef struct {
  Source source[MODULES]; /* 0 is the root, which has no name */
  unsigned count;
} Loaded;
/* Reads every module that source[0] reaches, each as <name>.ery in the
   directory of `root`. False with E014, or with the failure of the source that
   source.. names. Release with unload in both cases. */
bool load_modules(Loaded *, const char *root, Error *);
void unload(Loaded *);
#endif
