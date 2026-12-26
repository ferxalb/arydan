/* By instruction, with the changes as runtime.c names them. */
#include "excused.h"
#include <stdint.h>
#include <string.h>
typedef struct {
  uint16_t at;
  unsigned char stateful, reason;
  const char *changes;
} Excuse;
#define MANY                                                                   \
  "b24 b25 b26 b27 b28 b29 b30 b31 b32 b33 b34 b35 b36 b37 b38 b39 "           \
  "b40 b41 b42 b43 b44 b45 b46 b47"
#define MORE "b24 b25 b26 b27 b28 b29 c0 c1"
enum { NEW = 0x1000 }; /* of those that only a runtime of the streams has */
static const Excuse excused[] = {
    {0x002, 0, ROOM, "b24 b25 b26 b28 b29 b30 c1"},
    {0x00e, 0, ROOM, MORE},
    {0x01e, 0, HALF, "b3"},
    {0x026, 0, ROOM, MORE},
    {0x02a, 0, HALF, "b3"},
    {0x02d, 0, HALF, "b3"},
    {0x037, 0, HALF, "b3"},
    {0x04f, 0, HALF, "b3"},
    {0x04f, 0, ZERO, "b15"},
    {0x062, 0, HALF, "b3"},
    {0x062, 0, ZERO, "b15"},
    {0x075, 0, HALF, "b3"},
    {0x075, 0, ZERO, "b15"},
    {0x086, 0, SYSTEM, MANY},
    {0x08f, 0, HALF, "b3"},
    {0x092, 0, NUMBERS, "b1 q2 q10"},
    {0x0a0, 0, HALF, "b3"},
    {0x0a4, 0, COUNTS, "b11"},
    {0x0a6, 0, HALF, "b3"},
    {0x0ab, 0, ZERO, "b12"},
    {0x0b0, 0, HALF, "b3 b8"},
    {0x0b3, 0, NUMBERS, "b1 q2 q10"},
    {0x0b5, 0, SYSTEM, MANY},
    {0x0bb, 0, HALF, "b3"},
    {0x0bb, 0, SYSTEM, "b8"},
    {0x0c5, 0, NEVER,
     "b0 b1 b2 b3 b4 b5 b6 b7 b8 b9 b10 b11 b12 b13 b14 b15 n0"},
    {0x0d1, 0, ZERO, "b11"},
    {0x0dc, 0, NUMBERS, "b1 q2 q10"},
    {0x002, 1, ROOM, "b24 b25 b26 b28 b29 b30 c1"},
    {0x006, 1, ROOM, "b30 b31 b33 b34 b35"},
    {0x022, 1, HALF, "b3"},
    {0x022, 1, ZERO, "o0"},
    {0x026, 1, HALF, "b3"},
    {0x026, 1, UNREAD, "b9"},
    {0x026, 1, NUMBERS, "b11"},
    {0x026, 1, ZERO, "o0"},
    {0x02a, 1, NUMBERS, "b9 q2 q10"},
    {0x038, 1, ZERO, "b15"},
    {0x03e, 1, ROOM, MORE},
    {0x04e, 1, HALF, "b3"},
    {0x053, 1, HALF, "b3"},
    {0x056, 1, HALF, "b3"},
    {0x059, 1, UNREAD, "b9"},
    {0x061, 1, ROOM, MORE},
    {0x06c, 1, HALF, "b3"},
    {0x084, 1, HALF, "b3"},
    {0x084, 1, ZERO, "b15"},
    {0x097, 1, HALF, "b3"},
    {0x097, 1, ZERO, "b15"},
    {0x0aa, 1, HALF, "b3"},
    {0x0aa, 1, ZERO, "b15"},
    {0x0bb, 1, SYSTEM, MANY},
    {0x0c4, 1, HALF, "b3"},
    {0x0c7, 1, NUMBERS, "b1 q2 q10"},
    {0x0d5, 1, HALF, "b3"},
    {0x0d9, 1, COUNTS, "b11"},
    {0x0db, 1, HALF, "b3"},
    {0x0e0, 1, ZERO, "b12"},
    {0x0e5, 1, HALF, "b3 b8"},
    {0x0e8, 1, NUMBERS, "b1 q2 q10"},
    {0x0ea, 1, SYSTEM, MANY},
    {0x0f0, 1, HALF, "b3"},
    {0x0f0, 1, SYSTEM, "b8"},
    {0x106, 1, ZERO, "b11"},
    {0x111, 1, NUMBERS, "b1 q2 q10"},
    {0x121, 1, SYSTEM, "b3"},
    {0x128, 1, HALF, "b3"},
    {0x13a, 1, NEVER, "b0 b8 b10 b11 b13"},
    {0x13c, 1, NUMBERS, "b1 q2 q9 q13"},
    {0x13f, 1, HALF, "b3"},
    {0x146, 1, NUMBERS, "b14 q7 q10 q14"},
    {0x148, 1, HALF, "b3"},
    {0x14c, 1, UNREAD, "b3"},
    {0x151, 1, HALF, "b0"},
    {0x153, 1, HALF, "b3 b8"},
    {0x158, 1, HALF, "b3 b8"},
    {0x15c, 1, NUMBERS, "b2 q4"},
    {0x15e, 1, HALF, "b3"},
    {0x162, 1, HALF, "b3"},
    {0x166, 1, NUMBERS, "b9"},
    {0x189, 1, HALF, "b3"},
    {0x189, 1, ZERO, "b19 b20 o0"},
    {0x18e, 1, NUMBERS, "b9 q2 q10"},
    {0x194, 1, UNREAD, "b9"},
    {0x199, 1, HALF, "b3"},
    {0x1ad, 1, HALF, "b3"},
    {0x1c2, 1, NUMBERS, "q7 q10 q14"},
    {0x1cc, 1, ZERO, "b19 b20"},
    {0x1d0, 1, NUMBERS, "b1 q2 q10"},
    {0x1d2, 1, SYSTEM, "c0"},
    {0x1dc, 1, PLACE,
     "b3 b16 b28 b29 b30 b31 b32 b33 b34 b35 b36 b37 b38 b39 b40 b41 b42 b43 "
     "b44 b45 b46 c0"},
    {0x1e8, 1, ZERO, "b15"},
    {0x1eb, 1, HALF, "b0"},
    {0x1ef, 1, HALF, "b3"},
    {0x1f4, 1, HALF, "b3"},
    {0x1ff, 1, NUMBERS, "b3 q8"},
    {0x201, 1, ZERO, "b12"},
    {0x209, 1, PLACE,
     "b3 b16 b28 b29 b30 b31 b32 b33 b34 b35 b36 b37 b38 b39 b40 b41 b42 b43 "
     "b44 b45 b46 c0"},
    {0x215, 1, HALF, "b3"},
    {0x21b, 1, NUMBERS, "b2 q4"},
    {0x21d, 1, HALF, "b3"},
    {0x220, 1, HALF, "b3"},
    {0x227, 1, HALF, "b3"},
    {0x231, 1, HALF, "b3"},
    {0x231, 1, COUNTS, "b26"},
    {0x235, 1, HALF, "b3"},
    {0x239, 1, HALF, "b3"},
    {0x23c, 1, HALF, "b3"},
    {0x247, 1, HALF, "b3"},
    {0x24c, 1, ZERO, "b20"},
    {0x250, 1, HALF, "b3"},
    {0x250, 1, ZERO, "b12"},
    {0x254, 1, HALF, "b3"},
    {0x25b, 1, UNREAD, "b3"},
    {0x262, 1, NUMBERS, "b1 b9 q2 q10"},
    {0x264, 1, ZERO, "b7"},
    {0x266, 1, ZERO, "b19 b20"},
    {0x26a, 1, ZERO, "b15"},
    {0x26e, 1, HALF, "b3"},
    {0x278, 1, NUMBERS, "b12"},
    {0x289, 1, ZERO, "b15"},
    {0x28f, 1, ZERO, "b0 b3 b4 b8 n0"},
    {0x294, 1, ZERO, "b15"},
    {0x297, 1, HALF, "b3"},
    {0x297, 1, ZERO, "b15"},
    {0x2ab, 1, ZERO, "b3"},
    {0x2af, 1, UNREAD, "b0"},
    {0x2bd, 1, PLACE, "c0"},
    {0x2c4, 1, PLACE, "b24 b25 b26 b27 b28 c0 c1"},
    {0x2cb, 1, PLACE, "b2 q4"},
    {0x2cd, 1, NUMBERS, "b12"},
    {0x2df, 1, HALF, "b3"},
    {0x2e2, 1, HALF, "b3"},
    {0x2e9, 1, NUMBERS, "b9"},
    {0x2e9, 1, UNREAD, "b11 b12 b13"},
    {0x2f7, 1, HALF, "b3"},
    {0x305, 1, HALF, "b3"},
    {0x30b, 1, NUMBERS, "b12"},
    {0x30e, 1, HALF, "b3"},
    {0x312, 1, NUMBERS, "q10 q14"},
    {0x31c, 1, NUMBERS, "b10 q4"},
    {0x322, 1, HALF, "b21 b22 b23"},
    {0x32d, 1, NUMBERS, "b3 q8"},
    {0x32f, 1, ZERO, "b12"},
    {0x336, 1, UNREAD, "b0"},
    {0x33c, 1, ZERO, "b19 b20"},
    {0x340, 1, NUMBERS, "b1 q2 q10"},
    {0x342, 1, HALF, "b3"},
    {0x348, 1, NUMBERS, "b2 q4"},
    {0x34a, 1, UNREAD, "b3"},
    {0x357, 1, PLACE, "b3 b8"},
    {0x35a, 1, NUMBERS, "b1 q2 q10"},
    {0x361, 1, NUMBERS, "b12"},
    {0x364, 1, HALF, "b21 b22 b23"},
    {0x36f, 1, NUMBERS, "b3 q8"},
    {0x371, 1, ZERO, "b12"},
    {0x382, 1, SYSTEM, "c0"},
    {0x387, 1, UNREAD, "b0"},
    {0x38c, 1, UNREAD, MANY " b48 b49 b50 b51 b52 b53 b54 b55 b3 b10 n0 c0 c1"},
    {NEW + 0x025, 0, ROOM, "b0 b17 b18 b19 b20 b29 b31 n0"},
    {NEW + 0x033, 0, HALF, "b0"},
    {NEW + 0x035, 0, NUMBERS, "b1 q2 q10"},
    {NEW + 0x037, 0, SYSTEM, MANY},
    {NEW + 0x03d, 0, ALIKE, "c1"},
    {NEW + 0x041, 0, HALF, "b3"},
    {NEW + 0x045, 0, ROOM, "b0"},
    {NEW + 0x123, 0, NUMBERS, "b1 q2 q10"},
    {NEW + 0x123, 0, ALIKE, "b8 c1"},
    {NEW + 0x12b, 0, COUNTS, "b11"},
    {NEW + 0x131, 0, HALF, "b3"},
    {NEW + 0x135, 0, ALIKE, "b9"},
    {NEW + 0x13a, 0, NUMBERS, "b2 q4"},
    {NEW + 0x157, 0, NUMBERS, "b1 q2 q10"},
    {NEW + 0x15f, 0, HALF, "b3"},
    {NEW + 0x169, 0, HALF, "b3"},
    {NEW + 0x174, 0, HALF, "b3"},
    {NEW + 0x174, 0, UNREAD, "b19 b20 b21"},
    {NEW + 0x181, 0, HALF, "b8"},
    {NEW + 0x03c, 1, ROOM, "b0 b17 b18 b19 b20 b29 n0"},
    {NEW + 0x37f, 1, ALIKE, "b13"},
};
const char *const reason_names[REASONS] = {"only the lower half counts",
                                           "room on the stack",
                                           "the same for all numbers",
                                           "combined with 0",
                                           "the same for the system",
                                           "no address between them",
                                           "never read",
                                           "equal counts",
                                           "never reached",
                                           "another way to the same"};
/* A runtime of the streams is the other one with more behind the first
   instructions, before the decimal text, and at the end. What both have stands
   in the list as it is in the other. What is new has NEW added to its offset,
   and where it is the same in both of them, as in the one without memory. */
typedef struct {
  bool stateful;
  size_t at;
} Place;
static Place without_streams(bool stateful, size_t at) {
  if (!stateful)
    return (Place){false, at < 0x06                  ? at
                          : at < 0x4a || at >= 0x11e ? NEW + at
                                                     : at - 0x3f};
  if (at >= 0x3d3)
    return (Place){false, NEW + at - 0x2b5};
  if (at >= 0x5e && at < 0x7a)
    return (Place){false, NEW + at - 0x30};
  return (Place){true, at < 0x1d   ? at
                       : at < 0x45 ? NEW + at
                       : at < 0x5e ? at - 0x23
                                   : at - 0x3f};
}
static bool lists(const char *changes, const char *name) {
  const size_t n = strlen(name);
  for (const char *p = changes; (p = strstr(p, name)); p += n)
    if ((p == changes || p[-1] == ' ') && (!p[n] || p[n] == ' '))
      return true;
  return false;
}
/* Of the entry that this one has for itself and of its last routines. A system
   call that fails gives -1 to -4095, and one that looks at a file gives no
   other number but 0. */
static const Excuse access_excused[] = {
    {0x005, 1, ROOM, "b24 b25 b26 b28 b29 b30 c1"},
    {0x009, 1, ROOM, "b30 b31 b33 b34 b35"},
    {0x016, 1, UNREAD, "c0"},
    {0x020, 1, ZERO, "b15"},
    {0x046, 1, UNREAD, "b11 b12"},
    {0x04e, 1, NUMBERS, "q7 q9 q13"},
    {0x050, 1, ROOM, "b0 b17 b18 b19 b20 b29 n0"},
    {0x465, 1, HALF, "b3"},
    {0x47f, 1, NUMBERS, "b1 q2"},
    {0x488, 1, NUMBERS, "b3 q8"},
    {0x493, 1, ALIKE, "n0"},
    {0x497, 1, NUMBERS, "b3 q8"},
    {0x497, 1, ALIKE, "b8 c0"},
    {0x49d, 1, NUMBERS, "b2 q4"},
    {0x4b1, 1, ZERO, "b11"},
    {0x4d0, 1, HALF, "b3"},
    {0x4de, 1, UNREAD, "b20 b21"},
    {0x4eb, 1, HALF, "b0"},
    {0x4f2, 1, NUMBERS, "b9 q2"},
    {0x500, 1, UNREAD, "b0"},
    {0x503, 1, HALF, "b0"},
    {0x505, 1, NUMBERS, "b1"},
    {0x507, 1, NUMBERS, "q7 q9 q13"},
    {0x513, 1, ZERO, "b11 b12 b13"},
    {0x518, 1, NUMBERS, "b9 q2"},
    {0x525, 1, ZERO, "b11 b12 b13"},
    {0x52a, 1, NUMBERS, "b9 q2"},
    {0x530, 1, HALF, "b3"},
    {0x548, 1, HALF, "b3"},
    {0x54c, 1, ALIKE, "b12"},
    {0x552, 1, NUMBERS, "b10 q4"},
    {0x558, 1, HALF, "b3"},
    {0x55b, 1, NUMBERS, "b17 b18 b19 b20 b21 b22 b23"},
    {0x55e, 1, NUMBERS, "b1 q2 q10"},
    {0x567, 1, NUMBERS, "b8 b9 b10 b11 b12 b13"},
    {0x569, 1, NUMBERS, "b1 q2 q9 q13"},
    {0x569, 1, ALIKE, "b13"},
    {0x56b, 1, ZERO, "b7 b21"},
    {0x56b, 1, ALIKE, "b17"},
    {0x56f, 1, HALF,
     "b24 b25 b26 b27 b28 b29 b30 b31 b32 b33 b34 b35 b36 b37 b38 b39"},
    {0x574, 1, UNREAD, "b3 b4 b5"},
    {0x57f, 1, HALF, "b3"},
    {0x582, 1, HALF, "b3"},
    {0x585, 1, NUMBERS, "b1 q2 q10"},
    {0x58a, 1, HALF, "b0"},
    {0x590, 1, HALF, "b3"},
    {0x599, 1, NUMBERS, "b2 q4"},
    {0x59b, 1, NUMBERS, "b1 q2 q10"},
    {0x59d, 1, NUMBERS, "b9"},
    {0x59d, 1, HALF, "b3"},
    {0x5a0, 1, NUMBERS, "q7 q9 q13"},
    {0x5a2, 1, HALF, "b3"},
    {0x5a5, 1, ALIKE, "b12"},
    {0x5ab, 1, HALF, "b3"},
    {0x5ae, 1, HALF, "b3"},
    {0x5b1, 1, NUMBERS, "b1 q2 q10"},
    {0x5ba, 1, HALF, "b3"},
    {0x5c5, 1, ZERO, "b12"},
    {0x5c5, 1, HALF, "b3"},
    {0x5ca, 1, HALF, "b3"},
    {0x5cd, 1, ALIKE, "b12"},
    {0x5d5, 1, ALIKE, "b7 b11"},
    {0x5dd, 1, ALIKE, "b7"},
    {0x5ec, 1, NUMBERS, "b8 b10 b11 b13"},
    {0x5ee, 1, NUMBERS, "b1 q2 q9 q13"},
    {0x5f0, 1, HALF, "b3 b8"},
    {0x5f3, 1, NUMBERS, "b1 q2 q10"},
    {0x5fb, 1, HALF, "b3"},
    {0x602, 1, ZERO, "b11"},
    {0x607, 1, HALF, "b3"},
    {0x61e, 1, ALIKE, "b12"},
    {0x620, 1, HALF, "b3 b8"},
    {0x626, 1, ALIKE, "b12"},
    {0x628, 1, UNREAD, "b11 b12 b13"},
    {0x62d, 1, HALF, "b3 b8"},
    {0x630, 1, ALIKE, "b11"},
};
Reason excuse_access(size_t at, const char *name) {
  for (size_t k = 0; k < sizeof access_excused / sizeof *access_excused; k++)
    if (access_excused[k].at == at && lists(access_excused[k].changes, name))
      return (Reason)access_excused[k].reason;
  return REASONS;
}
Reason excuse(bool stateful, bool host, size_t at, const char *name) {
  const Place other = host ? without_streams(stateful, at) : (Place){0};
  for (size_t k = 0; k < sizeof excused / sizeof *excused; k++) {
    const Excuse *e = &excused[k];
    bool same = e->stateful == stateful && e->at == (host ? NEW + at : at);
    if (host && e->stateful == other.stateful && e->at == other.at)
      same = true;
    if (same && lists(e->changes, name))
      return (Reason)e->reason;
  }
  return REASONS;
}
