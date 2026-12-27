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
   start. Each call of the system is a part of the digest, as 4 bytes for where
   it is and 1 for the function, behind all bytes of the runtime. So none can go
   to another function than the one that was reviewed. */
enum { SHIFTED = 2, CALL_BYTES = 5, CALLS = 64, LONGEST = 8192 };
static const struct {
  unsigned char like; /* its place in the table above */
  uint32_t size, digest[8];
} known_darwin[] = {{0,
                     384,
                     {0xbcfbed80, 0xdfea058c, 0x33a64eab, 0x2a26c742,
                      0xac6fccb9, 0x8e1fa293, 0x4dde59a5, 0xfac6447a}},
                    {1,
                     1148,
                     {0x6d3b276b, 0x353e2655, 0x006f5386, 0x6e596ed5,
                      0x79c29795, 0x7bd49e07, 0x90515358, 0x09c938a1}},
                    {2,
                     647,
                     {0x0d0d6502, 0x0f360b05, 0xbc07d92d, 0xb7a90764,
                      0x9c6b06b3, 0x69a7ea47, 0x5156e49e, 0x3598458a}},
                    {3,
                     647,
                     {0xa54ce696, 0xa2842596, 0x7c56d23e, 0x81f1ccef,
                      0xd8a44060, 0x860a1294, 0x6f0b16fb, 0xe3d3e697}},
                    {4,
                     1411,
                     {0x69879ea6, 0xd0739e5b, 0x3fcf1fc6, 0x2f2f3303,
                      0xfc815438, 0xa4a845a8, 0x025e4f9b, 0x1d0676c5}},
                    {5,
                     1411,
                     {0x029d4db3, 0x1bd8f5d5, 0x76b20a37, 0x51d89f1f,
                      0xb3c96520, 0xd74c8c0c, 0x96bea95e, 0x28593355}},
                    {6,
                     1554,
                     {0x0d03b1c1, 0x0039a71e, 0xe7a60beb, 0xd0ca54b7,
                      0x27580a4b, 0xf2f9f824, 0x44be57a8, 0xec413a76}},
                    {7,
                     1554,
                     {0x19069cd2, 0xcdb89434, 0xc20a7d3d, 0xe357f7e2,
                      0x37aea93f, 0x93dbb477, 0x42838eb7, 0x73ca797e}},
                    {8,
                     2089,
                     {0xa3d4d07c, 0x4a0f4356, 0x7321157c, 0xeb1b36ec,
                      0x6c2fab1e, 0x9bbc090d, 0xfefa5035, 0x2bb8f779}},
                    {9,
                     2089,
                     {0x68e42d12, 0x3d3ffacd, 0xb65ee844, 0x91cee391,
                      0xbe1fce21, 0x84a581b8, 0x4f83a308, 0x120289e9}},
                    {10,
                     3643,
                     {0x589713ae, 0xa63c8dc0, 0x6ab8b248, 0x03f3153d,
                      0x402ec2fe, 0x3e479090, 0x5dad45ac, 0xddc42f72}},
                    {11,
                     3643,
                     {0x748e4b22, 0x94edab1c, 0x047d9397, 0x916c58b7,
                      0xbe131673, 0x33dce43f, 0x1827fdb6, 0xfa6e794a}},
                    {12,
                     4146,
                     {0x11d6a88f, 0x81ff72c6, 0x228c7cb6, 0x6114b44e,
                      0x631a1da3, 0x741501ff, 0x301bd5c2, 0x171cbb9d}},
                    {13,
                     4146,
                     {0x9d65c01b, 0xe09d1542, 0xf90ff69b, 0x60d923c9,
                      0x32e754dc, 0x7e50f003, 0xcbd3fb2f, 0x3b4d3799}},
                    {14,
                     963,
                     {0x61c25dcb, 0xbae9e3f5, 0x356bf4f0, 0x5e1a76d3,
                      0x0768e7a5, 0xeac0f35d, 0x9dcbd199, 0x389edece}}};
static bool recognized_darwin(const Text *t, Known *found) {
  unsigned char all[LONGEST + CALLS * CALL_BYTES];
  const uint32_t size = t->size - t->entry;
  uint32_t n = size, calls = 0, is[8];
  if (size > LONGEST)
    return false;
  memcpy(all, t->text + t->entry, size);
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const uint32_t at = t->links[k].at,
                   external = LINK_EXTERNAL(0) - t->links[k].target;
    if (external >= EXTERNALS)
      continue;
    if (at < t->entry || size < 4 || at - t->entry > size - 4 ||
        calls++ == CALLS)
      return false;
    for (unsigned b = 0; b < 4; b++)
      all[n++] = (unsigned char)((at - t->entry) >> (8 * b));
    all[n++] = (unsigned char)external;
  }
  digest(all, n, is);
  for (unsigned k = 0; k < sizeof known_darwin / sizeof *known_darwin; k++)
    if (size == known_darwin[k].size &&
        !memcmp(is, known_darwin[k].digest, sizeof is)) {
      *found = known_runtime[known_darwin[k].like];
      if (found->routine[ROUTINE_RETURN])
        return true;
      found->main += SHIFTED;
      for (unsigned j = 0; j < ROUTINES; j++)
        found->routine[j] += found->routine[j] ? SHIFTED : 0;
      return true;
    }
  return false;
}
bool witness_runtime(const Text *t, uint32_t routine[ROUTINES]) {
  const bool library = t->nexported;
  if (t->entry > t->size)
    return false;
  /* Functions follow one another with only int3 between them, then the entries
     of a library do, and the runtime follows them. */
  const uint32_t pieces = t->nf + t->nexported;
  uint32_t past = 0;
  for (uint32_t k = 0; k <= pieces; k++) {
    uint32_t next = k < pieces ? t->start[k] : t->entry;
    if (next < past || next - past >= 16 || next % 16 || next > t->size)
      return false;
    for (; past < next; past++)
      if (t->text[past] != 0xcc)
        return false;
    if (k < pieces)
      past = t->end[k];
  }
  Known here;
  const Known *runtime = &here;
  if (t->system == OS_LINUX)
    runtime = recognized(t);
  else if (t->system != OS_MACOS || !recognized_darwin(t, &here))
    return false;
  /* One that ends the process in the other way is not what was asked for. */
  if (!runtime || runtime->mode != t->mode ||
      !runtime->routine[ROUTINE_RETURN] == library || !permitted(t->p, runtime))
    return false;
  /* The runtime calls main and nothing else of the program, and that of a
     library nothing. Only a runtime calls the system. */
  uint32_t mains = 0;
  for (uint32_t k = 0; k < t->nlinks; k++) {
    const Link *l = &t->links[k];
    if (LINK_EXTERNAL(0) - l->target < EXTERNALS) {
      if (t->system != OS_MACOS || l->at < t->entry)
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
