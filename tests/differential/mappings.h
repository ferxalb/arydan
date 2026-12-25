#ifndef MAPPINGS_H
#define MAPPINGS_H
#include <stdint.h>
/* Where each mapping of the runtime is asked for. The first allocation brings
   the arena, and one of more than BLOCK bytes has a mapping of its own. The
   buffers of the generators have either at most 9 elements or more than 1024.
 */
enum { MAPS = 64, BLOCK = 1024 };
typedef struct {
  unsigned n, at[MAPS], end[MAPS];
} Mappings;
static inline void map_expected(Mappings *m, uint64_t elements, unsigned at,
                                unsigned end) {
  for (unsigned k = (m->n ? 0u : 1u) + (elements > BLOCK ? 1u : 0u); k > 0;
       k--, m->n++)
    if (m->n < MAPS) {
      m->at[m->n] = at;
      m->end[m->n] = end;
    }
}
#endif
