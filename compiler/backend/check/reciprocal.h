#ifndef RECIPROCAL_H
#define RECIPROCAL_H
/* Division by a constant as a multiplication, for the witness alone. */
#include <stdbool.h>
#include <stdint.h>
/* The upper 64 bits of an unsigned product. */
uint64_t upper_product(uint64_t, uint64_t);
/* The d for which (x * M >> bits) >> shift is x / d for every x below 2^bits,
   where M is `m`, and with `extra` 2^bits more. 0 if no d is shown to be one.
   Generated code has words of 64 bits. Tests try all of narrower ones. */
uint64_t reciprocal_divisor(unsigned bits, uint64_t m, bool extra,
                            unsigned shift);
#endif
