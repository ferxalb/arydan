/* In which order the code of the blocks lies. EryIR has the test of a loop
   before its body, and the end of the body goes back to it: two jumps for each
   turn. With the test behind the body there is one, and the way into the loop
   takes one more. Nothing else about a block changes, and the witness follows
   each of them wherever it lies. */
#include "backend/native/native.h"
void arrange(Work *w) {
  const Block *block = &w->p->blocks[w->f->block];
  const uint32_t first = w->f->block;
  for (uint32_t b = 0; b < w->blocks; b++)
    w->turn[b] = b;
  /* The last block that goes back to each, or 0. The table for offsets is not
     in use before the code is made. */
  uint32_t *back = w->offset;
  for (uint32_t b = 0; b <= w->blocks; b++)
    back[b] = 0;
  for (uint32_t b = 0; b < w->blocks; b++) {
    const uint32_t to = block[b].to - first, other = block[b].other - first;
    if (block[b].term != RETURN && to <= b)
      back[to] = b;
    if (block[b].term == BRANCH && other <= b)
      back[other] = b;
  }
  /* From the inner loops to the outer ones, so that each test is still at its
     own number when its turn comes. Loops as the frontend makes them lie in one
     another, and what is moved then grows with their depth alone. EryIR of
     another form is left as it is once that has cost too much. */
  uint64_t moves = 0;
  for (uint32_t b = w->blocks; b-- > 1;) {
    const uint32_t last = back[b], to = block[b].to - first,
                   other = block[b].other - first;
    if (last <= b || block[b].term != BRANCH ||
        (to > b && to <= last) == (other > b && other <= last))
      continue;
    moves += last - b;
    if (moves > 64 * (uint64_t)w->blocks)
      return;
    for (uint32_t k = b; k < last; k++)
      w->turn[k] = w->turn[k + 1];
    w->turn[last] = b;
  }
}
