/* Shared entry for an emitted Erydan unit and its C counterpart. Inputs come
   from the command line through volatile objects, so no compiler can evaluate
   the kernel ahead of time. UNIT and KERNEL are given on the command line. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#define main unit_main /* the emitted unit's own entry is not used */
#include UNIT
#undef main
int main(int argc, char **argv) {
  if (argc != 3)
    return 2;
  volatile uint64_t n = strtoull(argv[1], NULL, 10);
  volatile uint64_t seed = strtoull(argv[2], NULL, 10);
  return printf("%" PRIu64 "\n", KERNEL(n, seed)) < 0 ? 2 : 0;
}
