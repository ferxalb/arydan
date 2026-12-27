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
/* bulk.c. The copy of bytes that every PUT_BYTES has in its place. */
enum { ARM64_BULK = 42 };
extern const uint32_t arm64_bulk[ARM64_BULK];
#endif
