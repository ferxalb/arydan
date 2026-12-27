#ifndef EXCUSED_NETWORK_H
#define EXCUSED_NETWORK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Whether the change `name` of the instruction at `at` is known to make no
   difference. */
bool is_excused(size_t at, const char *name);
/* How many excuses for the instructions from one offset to another no change has
   used. Says which. */
unsigned excuses_left(size_t from, size_t to);
#endif
