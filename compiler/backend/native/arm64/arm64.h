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
/* bulk.c. The copy of bytes, and the operations that only read them. */
enum {
  ARM64_BULK = 42,
  ARM64_FIND = 32,
  ARM64_COUNT = 29,
  ARM64_EQ = 28,
  ARM64_PREFIX = 28
};
extern const uint32_t arm64_bulk[ARM64_BULK];
extern const uint32_t arm64_find[ARM64_FIND];
extern const uint32_t arm64_count[ARM64_COUNT];
extern const uint32_t arm64_eq[ARM64_EQ];
extern const uint32_t arm64_prefix[ARM64_PREFIX];
/* A call of the system, by where it is in its part. */
typedef struct {
  uint16_t at;
  unsigned char external;
} ArmJoint;
/* A piece of a runtime: words that lead to one another, and to nothing else but
   what runtime.c makes them lead to. */
typedef struct {
  const uint32_t *word;
  uint32_t words;
  const ArmJoint *joint;
  uint32_t joints;
} ArmPart;
extern const ArmPart arm64_kept, arm64_kept_library, /* kept.c */
    arm64_arguments, arm64_files,                    /* access.c */
    arm64_sockets;                                   /* network.c */
#endif
