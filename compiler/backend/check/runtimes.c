/* What the text of a program ends with: one of the runtimes that were reviewed,
   behind functions that follow one another. It is the same question for every
   form of object, so both readers ask it here. */
#include "backend/check/check.h"
#include "backend/check/digest.h"
#include <string.h>
/* The runtimes that were reviewed, by all their bytes, with the distance of the
   call of main still 0. What each routine does is trusted: the contracts are in
   docs/internals/native.md. An address of a routine is known here only as a
   part of a runtime that is known, so no link can lead into the middle of one.
 */
typedef struct {
  uint32_t size, main;
  Mode mode;
  uint32_t routine[ROUTINES], digest[8];
} Known;
#define STREAMS_ALONE                                                          \
  [ROUTINE_TRAP] = 0x62, [ROUTINE_READ] = 0x11e, [ROUTINE_WRITE] = 0x144,      \
  [ROUTINE_ERROR] = 0x14c
#define STREAMS_AND_MEMORY                                                     \
  [ROUTINE_TRAP] = 0x92, [ROUTINE_ENTER] = 0x17e, [ROUTINE_LEAVE] = 0x197,     \
  [ROUTINE_ALLOC] = 0x1c8, [ROUTINE_NEW] = 0x1e7, [ROUTINE_DROP] = 0x2f3,      \
  [ROUTINE_READ] = 0x3d3, [ROUTINE_WRITE] = 0x3f9, [ROUTINE_ERROR] = 0x401
#define ARGUMENTS                                                              \
  [ROUTINE_TRAP] = 0xa6, [ROUTINE_ENTER] = 0x192, [ROUTINE_LEAVE] = 0x1ab,     \
  [ROUTINE_ALLOC] = 0x1dc, [ROUTINE_NEW] = 0x1fb, [ROUTINE_DROP] = 0x307,      \
  [ROUTINE_READ] = 0x3e7, [ROUTINE_WRITE] = 0x40d, [ROUTINE_ERROR] = 0x415,    \
  [ROUTINE_COUNT] = 0x44e, [ROUTINE_ARGUMENT] = 0x45e
#define SOCKETS_TOO                                                            \
  [ROUTINE_TRAP] = 0xa6, [ROUTINE_ENTER] = 0x192, [ROUTINE_LEAVE] = 0x44e,     \
  [ROUTINE_ALLOC] = 0x1dc, [ROUTINE_NEW] = 0x1fb, [ROUTINE_DROP] = 0x481,      \
  [ROUTINE_READ] = 0x3e7, [ROUTINE_WRITE] = 0x40d, [ROUTINE_ERROR] = 0x415,    \
  [ROUTINE_CLOCK] = 0x4c3, [ROUTINE_LISTEN] = 0x63b,                           \
  [ROUTINE_CONNECT] = 0x6fb, [ROUTINE_WAIT] = 0x8c4,                           \
  [ROUTINE_READABLE] = 0x82d, [ROUTINE_WRITABLE] = 0x831,                      \
  [ROUTINE_ACCEPT] = 0x7a0, [ROUTINE_RECEIVE] = 0x7ec, [ROUTINE_SEND] = 0x7f1, \
  [ROUTINE_CLOSE] = 0x5e2
static const Known known_runtime[] = {
    /* Version 1, for programs that do not allocate. */
    {223,
     7,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x23},
     {0x50306bb3, 0x01b4fa04, 0x4989b1fc, 0x08944bc2, 0x0e127e73, 0xa60e9a34,
      0xb09dea78, 0x83afc1de}},
    /* Version 2, with the memory of regions and owners. */
    {1207,
     30,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x53,
      [ROUTINE_ENTER] = 0x13f,
      [ROUTINE_LEAVE] = 0x158,
      [ROUTINE_ALLOC] = 0x189,
      [ROUTINE_NEW] = 0x1a8,
      [ROUTINE_DROP] = 0x2b4},
     {0xa09c2287, 0x1c474d24, 0x105d1479, 0x1b705328, 0x864a6d8b, 0xec4fcb61,
      0x991f4c50, 0x34e75654}},
    /* Version 3, version 1 with the standard streams, as each mode has it. */
    {389,
     42,
     MODE_RESULT,
     {STREAMS_ALONE},
     {0x8008e038, 0xc9910cd3, 0xad927498, 0x79011d04, 0x5a9e480f, 0x079f8471,
      0x5f0b7db1, 0x62de8674}},
    {389,
     42,
     MODE_APPLICATION,
     {STREAMS_ALONE},
     {0xaaea5100, 0x9d04d62e, 0x54f65b81, 0xa499cc88, 0x5370f27b, 0x6fd24c66,
      0x287b3c5d, 0x143461d4}},
    /* Version 4, version 2 with them. */
    {1373,
     65,
     MODE_RESULT,
     {STREAMS_AND_MEMORY},
     {0xa7238a63, 0x18299a07, 0x59ddce6f, 0x45ac27ff, 0x5cef75b3, 0x05667d59,
      0xe0988b63, 0xb654ca9b}},
    {1373,
     65,
     MODE_APPLICATION,
     {STREAMS_AND_MEMORY},
     {0xcb11ff21, 0x1efa4ea6, 0x853d6df9, 0x1ede9685, 0x744790f8, 0x1f0b9e2c,
      0xa69a413c, 0x5052b79e}},
    /* Version 5, version 4 behind another entry and with the arguments. */
    {1506,
     85,
     MODE_RESULT,
     {ARGUMENTS},
     {0x15d39dcf, 0x5d57c725, 0x0cf705ef, 0x4fc9a3d2, 0x0b7b3ee6, 0x24d45bc3,
      0xf75ac59b, 0x47ea2def}},
    {1506,
     85,
     MODE_APPLICATION,
     {ARGUMENTS},
     {0x1455ab88, 0x076680a0, 0x7847f978, 0x0adea676, 0x85ca5387, 0xd7619272,
      0xdbcb13b7, 0x221ba833}},
    /* Version 6, version 5 with files. */
    {1894,
     85,
     MODE_RESULT,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0xb5062151, 0x874ae2ac, 0xfcc32cc6, 0x5615cf4f, 0x635f640f, 0x08d9991a,
      0x8c294226, 0x566a5903}},
    {1894,
     85,
     MODE_APPLICATION,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0xe18d6255, 0x13d21fee, 0x412923f2, 0xf0ea7afe, 0x6e3d0b1e, 0x7ac8a115,
      0xea8b2da8, 0xe3fc7d36}},
    /* Version 7, version 5 with sockets and the clock, and a longer state. */
    {2879,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x8b49b46d, 0xddfad11c, 0x2e8831d1, 0x62af99de, 0xcd34c8aa, 0xf4f6242f,
      0x76efdb37, 0x3416c823}},
    {2879,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x9a0c5d86, 0x2f41c50e, 0xfb8a0ae6, 0xf63bec59, 0x90fce313, 0xf60cacf4,
      0xcb3c6981, 0x69e0706f}},
    /* Version 8, version 6 with them. */
    {3267,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x62aa797f, 0x9271e09b, 0xf910d767, 0xd9ff49d0, 0x4e1a2a91, 0x98066360,
      0x52bbf11d, 0x0e299981}},
    {3267,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x0eb1b08e, 0x43898b70, 0x373f8aa1, 0xb0ecbfc3, 0xc7f3bcc1, 0xfa6f838c,
      0xa7411cce, 0x7b44578d}},
    /* Version 9, the memory of version 2 for the calls of a library. */
    {1168,
     0,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x10,
      [ROUTINE_ENTER] = 0xfc,
      [ROUTINE_LEAVE] = 0x115,
      [ROUTINE_ALLOC] = 0x146,
      [ROUTINE_NEW] = 0x165,
      [ROUTINE_DROP] = 0x271,
      [ROUTINE_RETURN] = 0x351},
     {0xae4b880c, 0x15baf6ca, 0xf43f55dd, 0x6747ab24, 0x786ef684, 0xcb8b1cda,
      0x5f6494b1, 0x7bfc0204}}};
#undef SOCKETS_TOO
#undef STREAMS_ALONE
#undef STREAMS_AND_MEMORY
#undef ARGUMENTS
/* What the operations of a program reach. A runtime that has more would make
   the object say more than the program does. */
static bool permitted(const IR *p, const Known *runtime) {
  bool arguments = false, files = false, network = false;
  for (unsigned j = 0; p && j < p->count; j++) {
    arguments |= is_access(p->ins[j].op) || is_net(p->ins[j].op);
    network |= is_net(p->ins[j].op);
    files |= p->ins[j].op == READ_FILE || p->ins[j].op == CREATE_FILE;
  }
  return !runtime->routine[ROUTINE_COUNT] == !arguments &&
         !runtime->routine[ROUTINE_READ_FILE] == !files &&
         !runtime->routine[ROUTINE_LISTEN] == !network;
}
static const Known *recognized(const Text *t) {
  uint32_t is[8];
  digest(t->text + t->entry, t->size - t->entry, is);
  for (unsigned k = 0; k < sizeof known_runtime / sizeof *known_runtime; k++)
    if (t->size - t->entry == known_runtime[k].size &&
        !memcmp(is, known_runtime[k].digest, sizeof is))
      return &known_runtime[k];
  return NULL;
}
/* The same runtimes for macOS: the bytes that enter the kernel are calls of
   adapters behind them, and one that starts a process has 2 more bytes at its
   start, or 9 with sockets, as the state of their queue is made there. Each
   call of the system is a part of the digest, as 4 bytes for where it is and 1
   for the function, behind all bytes of the runtime. So none can go to another
   function than the one that was reviewed. */
enum {
  SHIFTED = 2,
  WITH_QUEUE = 9,
  CALL_BYTES = 5,
  CALLS = 64,
  LONGEST = 8192
};
static const struct {
  unsigned char like; /* its place in the table above */
  uint32_t size, digest[8];
} known_darwin[] = {{0,
                     384,
                     {0xbcfbed80, 0xdfea058c, 0x33a64eab, 0x2a26c742,
                      0xac6fccb9, 0x8e1fa293, 0x4dde59a5, 0xfac6447a}},
                    {1,
                     1493,
                     {0x758ce356, 0x776ddb00, 0x0c0af2cf, 0x2dad0d85,
                      0x34d86941, 0xe72eefff, 0x389497ee, 0xad5e48c5}},
                    {2,
                     647,
                     {0x0d0d6502, 0x0f360b05, 0xbc07d92d, 0xb7a90764,
                      0x9c6b06b3, 0x69a7ea47, 0x5156e49e, 0x3598458a}},
                    {3,
                     647,
                     {0xa54ce696, 0xa2842596, 0x7c56d23e, 0x81f1ccef,
                      0xd8a44060, 0x860a1294, 0x6f0b16fb, 0xe3d3e697}},
                    {4,
                     1756,
                     {0xa7c24935, 0xe5069302, 0x04ac1903, 0xbd420273,
                      0xa446be6b, 0x42f775b5, 0x2966e960, 0x8f64fcc9}},
                    {5,
                     1756,
                     {0xf82e0a95, 0xf4da09ba, 0xc1f62645, 0xff20e864,
                      0x0e73bd6e, 0x9393b795, 0x1f1f23ee, 0xa2fe6c22}},
                    {6,
                     1899,
                     {0x5dada5ae, 0x0b37b308, 0xd8fd11ed, 0xcbc1b49d,
                      0x95e844ff, 0x17dd76c2, 0xa5a2c7de, 0x56884940}},
                    {7,
                     1899,
                     {0x56394a97, 0xa6b5427d, 0x8b048346, 0x2239b281,
                      0xff7aef5a, 0xa0b0a714, 0x2bb1ef8e, 0xe01709b1}},
                    {8,
                     2434,
                     {0x6f0fd251, 0x4f6bd9a0, 0xf587e28a, 0xfbef13a1,
                      0xc40c9c88, 0x7b821b02, 0x24e62d6f, 0x784e8aec}},
                    {9,
                     2434,
                     {0xe0ec7857, 0xfef2a5e0, 0xb84ff531, 0xcd06fba7,
                      0x79cfd9bd, 0x0fb04897, 0x40900202, 0xbb3fa941}},
                    {10,
                     4612,
                     {0x653e5b8a, 0x1fb6cd0d, 0xe0506ee2, 0x1e442df7,
                      0xbb2b66cc, 0x320bdd51, 0xfcdb74c3, 0x92c6756f}},
                    {11,
                     4612,
                     {0xf33e94c2, 0x121d086f, 0x6bba140a, 0xbcca7585,
                      0x6b061b81, 0x928b98ec, 0xd1c10cbd, 0x70f7ef0d}},
                    {12,
                     5115,
                     {0xa4c6f2eb, 0x277cd95e, 0xa07f08cd, 0x1ad6efa0,
                      0x7f978cf1, 0xd289da57, 0x9db17c2f, 0xcbc3f7e2}},
                    {13,
                     5115,
                     {0xfeeadbc9, 0xded7f167, 0x50c65f9d, 0xd8457091,
                      0x85c56ab8, 0xce00e22f, 0x4c2be374, 0xb142cc24}},
                    {14,
                     1308,
                     {0x2fb2e4cf, 0xbdcd7712, 0x4c92c7bb, 0xbf3fd299,
                      0x075accbc, 0x4720321d, 0x9314d786, 0x5596980b}}};
/* The same runtimes for Linux in a program with std::netx, which has the C
   library. Before them is the code that lets that prepare itself, whose call is
   a part of the digest as above, and behind those with arguments is the routine
   that reads where these are. Such a program always allocates. */
enum { PREPARES = 36 };
static const struct {
  unsigned char like;
  uint32_t size, digest[8];
} known_linked[] = {
    {1,
     1243,
     {0xb32537c6, 0x771c1938, 0xdcfaf060, 0xa52bbad7, 0x412a2d8f, 0xef33c3f3,
      0x16d03b97, 0xfdf99816}},
    {4,
     1409,
     {0x52600e2e, 0x8cf48ccf, 0xb037d0a6, 0xa25435ef, 0x50639ad0, 0xb9c9ad15,
      0xc24c921d, 0xb385beb1}},
    {5,
     1409,
     {0x92bdf5eb, 0xbad30505, 0xd4a37e99, 0xae75c3ce, 0xb568bd10, 0x1650134e,
      0xbc4bc49d, 0x591acb6e}},
    {6,
     1552,
     {0x41b042da, 0xf9fd30aa, 0x2822b70f, 0xba95c2ae, 0x14b05f5a, 0xe70926c7,
      0x82f2c34b, 0x9a57c329}},
    {7,
     1552,
     {0x70f83bfc, 0x0db4ecff, 0x8dc55a99, 0x32952312, 0x4143e234, 0x0e7bcbbf,
      0x8957e25d, 0x5ce0d78a}},
    {8,
     1940,
     {0x2de0a396, 0x73a6f585, 0x4776d928, 0x6f294857, 0x4e2602ff, 0xb0143a55,
      0xadfb1c55, 0xadf9b695}},
    {9,
     1940,
     {0x1a5d58ea, 0x498c5c47, 0x0487e751, 0x941aa9bc, 0x229d59c8, 0x3fbe0b23,
      0xce59b9d3, 0x3215eb21}},
    {10,
     2925,
     {0x8465f326, 0x4ea43c1d, 0x9df2be99, 0x93493239, 0xc05f6a84, 0x17437690,
      0x1fee46f4, 0xc7f1e184}},
    {11,
     2925,
     {0x34d91c44, 0x473c0b84, 0x586b0eae, 0xd2937662, 0x560656fb, 0xd2a48131,
      0x3d27d9a6, 0xe8010e3c}},
    {12,
     3313,
     {0x0bc81149, 0x57bd0eb2, 0xb381c7e2, 0xbf59d012, 0x4fc1bed5, 0x9d753121,
      0x3425ae8a, 0x5d70036e}},
    {13,
     3313,
     {0x333f70cc, 0x50e52377, 0x33f1e310, 0x16f8ae87, 0x8acddf2a, 0xbe03d297,
      0x6b7a7ed9, 0xe841259d}},
};
/* The digest of a runtime with its calls of what is outside of the text. */
static bool with_calls(const Text *t, uint32_t is[8]) {
  unsigned char all[LONGEST + CALLS * CALL_BYTES];
  const uint32_t size = t->size - t->entry;
  uint32_t n = size, calls = 0;
  if (size > LONGEST)
    return false;
  memcpy(all, t->text + t->entry, size);
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const uint32_t at = t->links[k].at,
                   external = LINK_EXTERNAL(0) - t->links[k].target;
    if (external >= LINKED_EXTERNALS || is_external_netx(external))
      continue;
    if (at < t->entry || size < 4 || at - t->entry > size - 4 ||
        calls++ == CALLS)
      return false;
    for (unsigned b = 0; b < 4; b++)
      all[n++] = (unsigned char)((at - t->entry) >> (8 * b));
    all[n++] = (unsigned char)external;
  }
  digest(all, n, is);
  return true;
}
/* Those for ARM64, with the distance of every call still 0 and their calls of
   the system in the digest, as above. */
#define ARM64_MEMORY(at)                                                       \
  [ROUTINE_TRAP] = (at) + 0x80, [ROUTINE_ENTER] = (at) + 0x190,                \
  [ROUTINE_LEAVE] = (at) + 0x1b4, [ROUTINE_ALLOC] = (at) + 0x20c,              \
  [ROUTINE_NEW] = (at) + 0x234
#define ARM64_STREAMS(at)                                                      \
  [ROUTINE_READ] = (at) + 0x24, [ROUTINE_WRITE] = (at) + 0x2c,                 \
  [ROUTINE_ERROR] = (at) + 0x34
#define ARM64_ARGUMENTS(at)                                                    \
  ARM64_MEMORY(at), ARM64_STREAMS((at) + 0x644),                               \
      [ROUTINE_COUNT] = (at) + 0x704, [ROUTINE_ARGUMENT] = (at) + 0x72c
#define ARM64_FILES(at)                                                        \
  [ROUTINE_READ_FILE] = (at) + 0x44, [ROUTINE_CREATE_FILE] = (at) + 0x23c
#define ARM64_SOCKETS(at)                                                      \
  [ROUTINE_CLOCK] = (at), [ROUTINE_LISTEN] = (at) + 0x50,                      \
  [ROUTINE_CONNECT] = (at) + 0x3b4, [ROUTINE_WAIT] = (at) + 0x5d4,             \
  [ROUTINE_READABLE] = (at) + 0x7f4, [ROUTINE_WRITABLE] = (at) + 0x8e8,        \
  [ROUTINE_ACCEPT] = (at) + 0x918, [ROUTINE_RECEIVE] = (at) + 0xb50,           \
  [ROUTINE_SEND] = (at) + 0xc48, [ROUTINE_CLOSE] = (at) + 0xc78,               \
  [ROUTINE_DROP] = (at) + 0xd54
/* One with arguments has 4 bytes before the others, or 20 with sockets. */
static const Known known_arm64[] = {
    /* Without memory, and with it. */
    {284,
     0xc,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x48},
     {0x2e0b586e, 0x61ffeb11, 0xbcee7509, 0xd7cde7ed, 0x77a358ab, 0xcd332949,
      0xebf2e392, 0x6bd33cb9}},
    {0x644,
     0x28,
     MODE_RESULT,
     {ARM64_MEMORY(0), [ROUTINE_DROP] = 0x370},
     {0x16ccf085, 0xd590b679, 0x0f0063b9, 0x6236b858, 0x9837b31a, 0xd6477792,
      0x8eb4555a, 0x71ce008e}},
    /* With the streams, in the same order. */
    {476,
     0xc,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x48, ARM64_STREAMS(0x11c)},
     {0x43ab697c, 0x0761969e, 0xd7b5d6a8, 0xf2c3031f, 0x633be5f3, 0x10834467,
      0x64319af2, 0x6a8642c0}},
    {476,
     0xc,
     MODE_APPLICATION,
     {[ROUTINE_TRAP] = 0x48, ARM64_STREAMS(0x11c)},
     {0x9eef3607, 0x784b27c1, 0x60bc4e91, 0x766faad7, 0xa9f5f09d, 0x01ec02b5,
      0xb1c78b2f, 0x7d4e9348}},
    {0x704,
     0x28,
     MODE_RESULT,
     {ARM64_MEMORY(0), [ROUTINE_DROP] = 0x370, ARM64_STREAMS(0x644)},
     {0x75cbaaf2, 0x1a1132eb, 0xd7fd3225, 0x9d36ad8b, 0xa38fc4d7, 0x94255405,
      0x74255c2c, 0x40600bb5}},
    {0x704,
     0x28,
     MODE_APPLICATION,
     {ARM64_MEMORY(0), [ROUTINE_DROP] = 0x370, ARM64_STREAMS(0x644)},
     {0xc0bbaab5, 0x721d068b, 0x57541953, 0xeb288431, 0x38278f15, 0x1fa153b9,
      0xf93ffad5, 0x356ba142}},
    /* With arguments, and then with files too. */
    {0x7d0,
     0x2c,
     MODE_RESULT,
     {ARM64_ARGUMENTS(4), [ROUTINE_DROP] = 0x374},
     {0x1511add5, 0x1907ab1c, 0xde45da90, 0xcf4a53b8, 0x822d0c81, 0xdb6b44e4,
      0x7d587d87, 0x19f578cc}},
    {0x7d0,
     0x2c,
     MODE_APPLICATION,
     {ARM64_ARGUMENTS(4), [ROUTINE_DROP] = 0x374},
     {0x39112cc0, 0x173069cf, 0x0d68915c, 0xae5ef663, 0xbf15a63b, 0xc78ad84a,
      0x19214617, 0x1fc9763e}},
    {0xbb8,
     0x2c,
     MODE_RESULT,
     {ARM64_ARGUMENTS(4), [ROUTINE_DROP] = 0x374, ARM64_FILES(0x7d0)},
     {0xcf97c40e, 0x26a1dfd8, 0x5b50b334, 0xc4688175, 0x0c719852, 0xe5c3f1fa,
      0xb2d931f3, 0x9fac5ab7}},
    {0xbb8,
     0x2c,
     MODE_APPLICATION,
     {ARM64_ARGUMENTS(4), [ROUTINE_DROP] = 0x374, ARM64_FILES(0x7d0)},
     {0x63b1b490, 0x8e4f429e, 0x53ae8675, 0x7d06f8a2, 0xba4e1653, 0xecae7acf,
      0x456f60de, 0x05478632}},
    /* With arguments and sockets, and then with files too. */
    {0x15b8,
     0x3c,
     MODE_RESULT,
     {ARM64_ARGUMENTS(0x14), ARM64_SOCKETS(0x7e0)},
     {0x6337acf4, 0xca2ae02d, 0x22413b3f, 0xb044d85f, 0x492a27c9, 0xd57b46ab,
      0x0e8fd8d3, 0xc8654f7a}},
    {0x15b8,
     0x3c,
     MODE_APPLICATION,
     {ARM64_ARGUMENTS(0x14), ARM64_SOCKETS(0x7e0)},
     {0x72c9d9e0, 0x43a322b7, 0x7a4b6d2c, 0xb9354e43, 0x74686071, 0x75a3729e,
      0x8bc45997, 0x0c84d15e}},
    {0x19a0,
     0x3c,
     MODE_RESULT,
     {ARM64_ARGUMENTS(0x14), ARM64_FILES(0x7e0), ARM64_SOCKETS(0xbc8)},
     {0x5bf9470a, 0x72fe2c2d, 0xe32e1cc3, 0xa7280b76, 0x5d27a193, 0x36919bfa,
      0x95c73f11, 0xf75ebd33}},
    {0x19a0,
     0x3c,
     MODE_APPLICATION,
     {ARM64_ARGUMENTS(0x14), ARM64_FILES(0x7e0), ARM64_SOCKETS(0xbc8)},
     {0x3558e5ef, 0x86ba1ad0, 0x81fcbc00, 0x8775579b, 0x4e19fa19, 0x4afe2833,
      0xd4fad3c9, 0x9486ad13}},
    /* For the calls of a library. */
    {0x674,
     0,
     MODE_RESULT,
     {ARM64_MEMORY(0), [ROUTINE_DROP] = 0x370, [ROUTINE_RETURN] = 4},
     {0xd18264f1, 0xc5de132b, 0x8d6f7420, 0xef244f9f, 0x9d9c3bf9, 0xa54596af,
      0x79f894a8, 0x924286b6}},
};
#undef ARM64_MEMORY
#undef ARM64_STREAMS
#undef ARM64_ARGUMENTS
#undef ARM64_FILES
#undef ARM64_SOCKETS
static bool recognized_arm64(const Text *t, Known *found) {
  uint32_t is[8];
  if (!with_calls(t, is))
    return false;
  for (unsigned k = 0; k < sizeof known_arm64 / sizeof *known_arm64; k++)
    if (t->size - t->entry == known_arm64[k].size &&
        !memcmp(is, known_arm64[k].digest, sizeof is)) {
      *found = known_arm64[k];
      return true;
    }
  return false;
}
static bool recognized_darwin(const Text *t, Known *found) {
  const uint32_t size = t->size - t->entry;
  uint32_t is[8];
  if (!with_calls(t, is))
    return false;
  for (unsigned k = 0; k < sizeof known_darwin / sizeof *known_darwin; k++)
    if (size == known_darwin[k].size &&
        !memcmp(is, known_darwin[k].digest, sizeof is)) {
      *found = known_runtime[known_darwin[k].like];
      if (found->routine[ROUTINE_RETURN])
        return true;
      const uint32_t shift =
          found->routine[ROUTINE_LISTEN] ? WITH_QUEUE : SHIFTED;
      found->main += shift;
      for (unsigned j = 0; j < ROUTINES; j++)
        found->routine[j] += found->routine[j] ? shift : 0;
      return true;
    }
  return false;
}
static bool recognized_linked(const Text *t, Known *found) {
  const uint32_t size = t->size - t->entry;
  uint32_t is[8];
  if (!with_calls(t, is))
    return false;
  for (unsigned k = 0; k < sizeof known_linked / sizeof *known_linked; k++)
    if (size == known_linked[k].size &&
        !memcmp(is, known_linked[k].digest, sizeof is)) {
      *found = known_runtime[known_linked[k].like];
      found->main += PREPARES;
      for (unsigned j = 0; j < ROUTINES; j++)
        found->routine[j] += found->routine[j] ? PREPARES : 0;
      return true;
    }
  return false;
}
/* Whether the program has operations whose runtime is an archive. */
static bool loads_library(const IR *p) {
  for (unsigned j = 0; p && j < p->count; j++)
    if (is_netx(p->ins[j].op))
      return true;
  return false;
}
bool witness_runtime(const Text *t, uint32_t routine[ROUTINES]) {
  const bool library = t->nexported, arm64 = t->isa == ISA_AARCH64;
  if (t->entry > t->size)
    return false;
  /* Functions follow one another with only int3 between them, or what is
     undefined on ARM64, then the entries
     of a library do, and the runtime follows them. */
  const uint32_t pieces = t->nf + t->nexported;
  uint32_t past = 0;
  for (uint32_t k = 0; k <= pieces; k++) {
    uint32_t next = k < pieces ? t->start[k] : t->entry;
    if (next < past || next - past >= 16 || next % 16 || next > t->size)
      return false;
    for (; past < next; past++)
      if (t->text[past] != (arm64 ? 0 : 0xcc))
        return false;
    if (k < pieces)
      past = t->end[k];
  }
  Known here;
  const Known *runtime = &here;
  const bool linked = t->system == OS_LINUX && loads_library(t->p);
  if (t->system == OS_LINUX && !arm64 && !linked)
    runtime = recognized(t);
  else if (t->system == OS_LINUX && !arm64) {
    if (!recognized_linked(t, &here))
      return false;
  } else if (t->system != OS_MACOS ||
             !(arm64 ? recognized_arm64 : recognized_darwin)(t, &here))
    return false;
  /* One that ends the process in the other way is not what was asked for. */
  if (!runtime || runtime->mode != t->mode ||
      !runtime->routine[ROUTINE_RETURN] == library || !permitted(t->p, runtime))
    return false;
  /* The runtime calls main and nothing else of the program, and that of a
     library nothing. Only a runtime calls the system, and the C library to
     prepare it, and only the program calls std::netx. */
  uint32_t mains = 0;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    if (LINK_EXTERNAL(0) - l->target < LINKED_EXTERNALS) {
      const uint32_t ext = LINK_EXTERNAL(0) - l->target;
      if (linked ? ext != EXTERNAL_START && !is_external_netx(ext)
                 : t->system != OS_MACOS || ext == EXTERNAL_START)
        return false;
      if (is_external_netx(ext)) {
        if (l->at >= t->entry)
          return false;
      } else if (l->at < t->entry)
        return false;
    } else if (l->at >= t->entry) {
      if (library || l->target != t->main_id ||
          l->at != t->entry + runtime->main)
        return false;
      mains++;
    }
  }
  for (unsigned k = 0; k < ROUTINES; k++)
    routine[k] = runtime->routine[k] ? t->entry + runtime->routine[k] : 0;
  return mains == !library;
}
bool witness_target(const Text *t, const uint32_t routine[ROUTINES],
                    uint32_t target, uint32_t *to) {
  const uint32_t which = LINK_TRAP - target;
  if (target < t->nf)
    *to = t->start[target];
  else if (which < ROUTINES && routine[which])
    *to = routine[which];
  else
    return false;
  return true;
}
