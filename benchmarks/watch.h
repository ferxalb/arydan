#ifndef WATCH_H
#define WATCH_H
/* Processes that a benchmark starts together and that have to end in time. The
   parent keeps the time and wakes as soon as one ends, so that waiting adds
   nothing to what is measured. How the caller has set its signals makes no
   difference. A Watch belongs to its caller and is used again after its end. */
#include <stdbool.h>
#include <sys/resource.h>
#include <sys/types.h>
enum { WATCHED = 3 };
typedef struct {
  pid_t pid[WATCHED]; /* 0 once it has been waited for */
  int count;
  pid_t group;  /* that of all of them, or 0 */
  double until; /* in milliseconds of the monotonic clock */
} Watch;
typedef enum { WATCH_DONE, WATCH_FAILED, WATCH_LATE } Watched;
/* Takes over SIGCHLD in this process. Once, before the first start. */
bool watch_open(void);
/* Forks as fork does. The first start sets the deadline, and each process also
   ends itself by an alarm a second after it, should the parent be gone. */
pid_t watch_start(Watch *, unsigned milliseconds);
/* Waits for all. WATCH_DONE if each has status 0. Else all are killed, with
   what they started in their group, and waited for. `which` is the number of the
   first that failed, in order of start, and `used` is of the last started. */
Watched watch_end(Watch *, int *which, struct rusage *used);
/* Kills and waits for all that is left. */
void watch_kill(Watch *);
#endif
