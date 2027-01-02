#include "unkept.h"
#include <string.h>
enum { CALL = 5, PLACE = 7 };
bool unkept(unsigned char *code, size_t *size, Kept *kept) {
  size_t to[2] = {0, 0};
  for (size_t at = 0; *size - at >= PLACE; at++) {
    if (code[at] != 0xe8 || code[at + CALL] != 0x90 ||
        code[at + CALL + 1] != 0x90)
      continue;
    size_t target = at + CALL;
    for (unsigned k = 0; k < 4; k++)
      target += (size_t)code[at + 1 + k] << 8 * k;
    /* The first asks for the arena. What is lower is the same routine. */
    const unsigned which = to[0] && target != to[0];
    if (target <= at || target >= *size || (to[which] && to[which] != target))
      return false;
    to[which] = target;
    static const unsigned char call[2][PLACE] = {
        {0xb8, 9, 0, 0, 0, 0x0f, 0x05}, {0xb8, 11, 0, 0, 0, 0x0f, 0x05}};
    memcpy(code + at, call[which], PLACE);
  }
  if (!to[0] || to[1] <= to[0])
    return false;
  *kept = (Kept){to[0], to[1]};
  *size = to[0];
  return true;
}
