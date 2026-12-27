#ifndef ERYDAN_DRIVER_ARCHIVE_H
#define ERYDAN_DRIVER_ARCHIVE_H
/* A static library with one object, as the linker of the system of the object
   reads it. */
#include "erydan/ery.h"
/* The bytes of an archive with an index of the global symbols of `object`,
   which has to be one that Erydan made, or NULL without memory. Equal objects
   give equal archives: no date, owner or path is in one. */
unsigned char *archive(const Object *object, size_t *size);
/* The k-th global symbol of such an object, as C has it, or NULL behind the
 * last. */
const char *global_symbol(const Object *, size_t k);
#endif
