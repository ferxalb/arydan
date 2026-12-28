#ifndef ERYDAN_DRIVER_FORMAT_H
#define ERYDAN_DRIVER_FORMAT_H
/* One layout for the sources of both editions, by tooling/erydan/format.ery. */
#include "erydan/ery.h"
typedef enum { LAID_OUT, CHANGED, NOT_FORMATTED } Layout;
/* Formats a file. With `check` it is only read. Its lines and tokens stay as
   they are, or nothing is written. */
Layout format_file(const char *path, Edition, bool check);
#endif
