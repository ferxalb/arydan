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
    {916,
     30,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x53,
      [ROUTINE_ENTER] = 0x13f,
      [ROUTINE_LEAVE] = 0x158,
      [ROUTINE_ALLOC] = 0x189,
      [ROUTINE_NEW] = 0x1a8,
      [ROUTINE_DROP] = 0x2b4},
     {0xed7a076f, 0xb0fe525d, 0x734548be, 0xdbdd07ed, 0x029847bf, 0x5497dd80,
      0x0d40b5ae, 0xe644ce32}},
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
    {1082,
     65,
     MODE_RESULT,
     {STREAMS_AND_MEMORY},
     {0xdfe2e97d, 0x92156c4f, 0x5148e6de, 0x5436c073, 0xc3a11b3e, 0x2950b6c5,
      0x91a77c89, 0x4c46cef7}},
    {1082,
     65,
     MODE_APPLICATION,
     {STREAMS_AND_MEMORY},
     {0x19322461, 0xb5ec885d, 0x6634fd29, 0x253c219e, 0xa6d72cde, 0x518061af,
      0xc50d5903, 0x08b83a88}},
    /* Version 5, version 4 behind another entry and with the arguments. */
    {1215,
     85,
     MODE_RESULT,
     {ARGUMENTS},
     {0x8b0a0fc6, 0xcfa23c02, 0xa02ca2e0, 0x3608ef88, 0x599cc259, 0xd1f446c1,
      0xfa53c353, 0x7d531828}},
    {1215,
     85,
     MODE_APPLICATION,
     {ARGUMENTS},
     {0x956c78be, 0x68f3642e, 0x6be3a483, 0xaa65f9c1, 0x729d63a4, 0x9aca7dfe,
      0xc5048adf, 0x247aeb08}},
    /* Version 6, version 5 with files. */
    {1603,
     85,
     MODE_RESULT,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0x901e12be, 0x2f9cc265, 0xf7e856ff, 0x8f878e4a, 0xed527e1b, 0xe3068d50,
      0x10deb4b6, 0x02b241bb}},
    {1603,
     85,
     MODE_APPLICATION,
     {ARGUMENTS, [ROUTINE_READ_FILE] = 0x4bf, [ROUTINE_CREATE_FILE] = 0x4c7},
     {0xccafce14, 0xbdaf0aa0, 0xa3939035, 0xc218643e, 0xe04abf58, 0x24181d51,
      0x658e2104, 0xb8fb8cc3}},
    /* Version 7, version 5 with sockets and the clock, and a longer state. */
    {2588,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x2e7fe22b, 0x97d4debb, 0x16e37e57, 0xec8a896c, 0x2a0c3001, 0x74155406,
      0x31f0c546, 0xa8d958ec}},
    {2588,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb},
     {0x763b2a13, 0xe255840f, 0x8e497d45, 0x1322584b, 0x027fe642, 0x27d85e4e,
      0x28dbc61c, 0x134455a9}},
    /* Version 8, version 6 with them. */
    {2976,
     85,
     MODE_RESULT,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x2b213b53, 0x7580808c, 0x42f24b41, 0x533aae79, 0xf0eba2dd, 0xb70c1e55,
      0x6d5b5ba9, 0xc0b76ffc}},
    {2976,
     85,
     MODE_APPLICATION,
     {SOCKETS_TOO, [ROUTINE_COUNT] = 0x9ab, [ROUTINE_ARGUMENT] = 0x9bb,
      [ROUTINE_READ_FILE] = 0xa1c, [ROUTINE_CREATE_FILE] = 0xa24},
     {0x716cb0c8, 0xc404306d, 0x328911f9, 0xddcad567, 0x23d4a7c1, 0x8ee0a768,
      0x1dc07b50, 0xdfaea640}},
    /* Version 9, the memory of version 2 for the calls of a library. */
    {877,
     0,
     MODE_RESULT,
     {[ROUTINE_TRAP] = 0x10,
      [ROUTINE_ENTER] = 0xfc,
      [ROUTINE_LEAVE] = 0x115,
      [ROUTINE_ALLOC] = 0x146,
      [ROUTINE_NEW] = 0x165,
      [ROUTINE_DROP] = 0x271,
      [ROUTINE_RETURN] = 0x351},
     {0xd9005643, 0x074eb3f9, 0x0fa7cc36, 0x31b987e3, 0xd312add5, 0x09a53b63,
      0x35b91767, 0xffdd2c8a}}};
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
     952,
     {0x2f2eed67, 0x2b4c42d6, 0xda0b327e, 0x8d73420a, 0x2aced710, 0x4c335613,
      0x2fc5f462, 0x6f661b1b}},
    {4,
     1118,
     {0xddf5ce6e, 0xe9e16eae, 0x0785944d, 0xe2d8d300, 0x9f917d3d, 0xe6cde66d,
      0x0601e9ed, 0xae6e7b8e}},
    {5,
     1118,
     {0x1f483065, 0x4c67941c, 0x745f62f9, 0x3b54e22a, 0x742307f0, 0xa4206fbb,
      0xb52a4940, 0xaebd2e80}},
    {6,
     1261,
     {0x4b1aed8c, 0x864fbc13, 0x0ae4f24f, 0x85b5aeb0, 0xf5f94379, 0xa43938c4,
      0x64db18e7, 0xefc4470c}},
    {7,
     1261,
     {0x46b16db9, 0x91739266, 0x837a60ea, 0xcf73e81d, 0xcc04f528, 0x126fcf1b,
      0xcf73b0b8, 0xbd516563}},
    {8,
     1649,
     {0x9b2311be, 0xa8444e7b, 0xb1704bc7, 0x948faec9, 0x670eba5a, 0x22e5b7b4,
      0xab69d9a6, 0x56ffba1e}},
    {9,
     1649,
     {0x53c2230e, 0xaf5fa576, 0xecab0d35, 0xe71b9280, 0x684f0d11, 0x937b3bba,
      0x20c4f47b, 0xf8ed4580}},
    {10,
     2634,
     {0x0f2d243c, 0xcdd4daa1, 0xc751218c, 0x46065694, 0xa798ddde, 0x7d421414,
      0x68e2ab26, 0x2cbdd784}},
    {11,
     2634,
     {0xd877c1ce, 0x8651fc13, 0xb1498b99, 0xe599d260, 0xbb492300, 0xa419ab20,
      0x78095b8b, 0xf7759c42}},
    {12,
     3022,
     {0xe01508e3, 0x4a468e20, 0x0bb5c148, 0xb822e041, 0xc8366650, 0x84bf329f,
      0xc44d8e53, 0x1d54a9d6}},
    {13,
     3022,
     {0xc1b0bc95, 0x02108f6f, 0x5da80dbd, 0x2f5e2145, 0x3e40eb1a, 0x4b83304a,
      0xad8e5d53, 0xdf4e0258}},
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
