#ifndef ARM64_H
#define ARM64_H
/* The machine code of ARM64 for macOS. Private to this directory. The files in
   x64 choose the operations, with every place final, and encode.c here writes
   each of them as one instruction or a few. */
#include "backend/native/x64/x64.h"
/* The registers that x64.h has no name for, as places count them. The last two
   are never lent: an operand or an address that no instruction can carry goes
   through them. */
enum { MORE_SCRATCH = 16, MORE_KEPT = 23, VALUE_TEMP = 27, ADDRESS_TEMP };
#define ARM64_CALL UINT32_C(0x94000000) /* with a distance of 0 */
/* bulk.c. The copy of bytes and portable scalar byte operations on ARM64. */
enum {
  ARM64_BULK = 42,
  ARM64_FIND = 13,
  ARM64_COUNT = 11,
  ARM64_EQ = 13,
  ARM64_PREFIX = 13
};
extern const uint32_t arm64_bulk[ARM64_BULK];
extern const uint32_t arm64_find[ARM64_FIND];
extern const uint32_t arm64_count[ARM64_COUNT];
extern const uint32_t arm64_eq[ARM64_EQ];
extern const uint32_t arm64_prefix[ARM64_PREFIX];
#endif
