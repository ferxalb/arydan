#include "ir/internal.h"
int resolve(const IR *p, unsigned symbol) {
  for (unsigned i = 0; i < p->nf; i++)
    if (p->f[i].symbol == symbol)
      return (int)i;
  return -1;
}
