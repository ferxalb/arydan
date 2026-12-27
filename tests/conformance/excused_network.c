/* The changes to the routines for sockets that make no difference, for the
   suite `sockets`. One that is noticed after all, or that nothing makes any
   more, fails the suite. */
#include "excused_network.h"
#include <stdio.h>
#include <string.h>
/* What a change that makes no difference is excused by. */
typedef struct {
  uint32_t at;
  const char *changes, *why;
} Excuse;
/* A test leaves no carry and no overflow, and what it looked at is a count, a
   difference of descriptors, or 0 and an error below it. So another condition
   says the same of every number that can be there. */
#define FLAGS "the condition is the same for every number there can be"
static const Excuse excused[] = {
    {0x452, "q4", FLAGS},
    {0x485, "c1", "any length but 0 is as good"},
    {0x48f, "q2 q10", FLAGS},
    {0x4ba, "q7 q9 q13", FLAGS},
    {0x4c3, "c0 c1", "the system writes there before anything reads it"},
    {0x4c5, "c0 c1", "the system writes there before anything reads it"},
    {0x4ed, "q2 q10", FLAGS},
    {0x523, "q7 q9 q13", FLAGS},
    {0x52e, "q2 q10", FLAGS},
    {0x535, "q2 q10", FLAGS},
    {0x54d, "q2 q10", FLAGS},
    {0x557, "q2 q10", FLAGS},
    {0x560, "q2 q10", FLAGS},
    {0x5d5, "n0", "nothing reads the descriptor of a free place"},
    {0x5f7, "q2 q9 q13", FLAGS},
    {0x660, "q4", FLAGS},
    {0x685, "q2 q9 q13", FLAGS},
    {0x698, "q2 q9 q13", FLAGS},
    {0x6a8, "q2 q9 q13", FLAGS},
    {0x6be, "q2 q9 q13", FLAGS},
    {0x70d, "q2 q10", FLAGS},
    {0x71b, "q2 q10", FLAGS},
    {0x729, "q2 q9 q13", FLAGS},
    {0x73c, "c0", "any number below 0 stands for no descriptor"},
    {0x751, "q4", FLAGS},
    {0x758, "q4", FLAGS},
    {0x76b, "q2 q9 q13", FLAGS},
    {0x7dc, "q4", FLAGS},
    {0x80d, "q2 q10", FLAGS},
    {0x826, "q4", FLAGS},
    {0x87b, "q4", "what is left is 0 in both ways"},
    {0x8b1, "q4", FLAGS},
    {0x8b7, "q2 q10", FLAGS},
    {0x8cc, "q2 q10", FLAGS},
    {0x8e3, "c0", "any descriptor below 0 is left out"},
    {0x8f6, "c1", "what is not asked needs no events"},
    {0x8f6, "q10 q14", FLAGS},
    {0x900, "c1", "what is not asked needs no events"},
    {0x900, "q2 q10", FLAGS},
    {0x92b, "q7 q9 q13", FLAGS},
    {0x935, "q2 q10", FLAGS},
    {0x967, "q4", FLAGS},
    {0x972, "n0 c1", "the system tells of nothing else without an error"},
    {0x97f, "q2 q10", FLAGS},
    {0x99a, "q7 q9 q13", FLAGS},
};
enum { EXCUSED = sizeof excused / sizeof *excused };
static bool used[EXCUSED];
bool is_excused(size_t at, const char *name) {
  for (unsigned k = 0; k < EXCUSED; k++) {
    if (excused[k].at != at)
      continue;
    const size_t n = strlen(name);
    for (const char *p = excused[k].changes; (p = strstr(p, name)); p++)
      if ((p == excused[k].changes || p[-1] == ' ') && (!p[n] || p[n] == ' '))
        return used[k] = true;
  }
  return false;
}
unsigned excuses_left(size_t from, size_t to) {
  unsigned left = 0;
  for (unsigned k = 0; k < EXCUSED; k++)
    if (!used[k] && excused[k].at >= from && excused[k].at < to) {
      fprintf(stderr, "%03x: an excuse for nothing: %s\n", excused[k].at,
              excused[k].why);
      left++;
    }
  return left;
}
