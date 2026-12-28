#ifndef ERYDAN_DRIVER_HUMAN_H
#define ERYDAN_DRIVER_HUMAN_H
#include "erydan/ery.h"
/* A diagnostic for people on the standard error: the place in its file, the
   line with the part that is wrong underlined, why it is wrong and what to try.
   With `json` the same as diagnostic version 4 on the standard output. `text`
   is the source or NULL, `path` what the user calls it. */
void explain(Error, const char *path, const unsigned char *text, size_t bytes,
             bool json);
/* The exit status that a diagnostic calls for. */
int exit_status(unsigned code);
#endif
