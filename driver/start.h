#ifndef ERYDAN_DRIVER_START_H
#define ERYDAN_DRIVER_START_H
/* Starting a program that was built here, with an argument vector and a small
   environment that is always the same. */
#include <stdbool.h>
#include <stddef.h>
/* Runs it with the streams of this process and gives its exit status, or 121 if
   a signal ended it. With `once`, a private directory that holds only the
   program, both are removed as soon as it has started. */
int run_program(const char *path, char **arguments, int count,
                const char *once);
typedef enum { RAN, RAN_OUT_OF_TIME, RAN_NOT, RAN_TOO_MUCH } Ran;
/* A program that runs without input until a deadline, and everything that it
   started ends with it. */
typedef struct {
  char **arguments;      /* the first is its path, and NULL is behind the last */
  const char *directory; /* where it runs, or NULL for this one */
  unsigned milliseconds;
  char *output; /* what it prints, up to `room` bytes */
  size_t room;
  /* Only its standard output is kept, and one byte more than there is room for
     ends it. Otherwise its errors are kept too, and the rest is lost. */
  bool exact;
} Job;
Ran run_job(const Job *, size_t *n, int *status);
/* The same for a program without arguments. */
Ran run_limited(const char *path, unsigned milliseconds, char *output,
                size_t room, size_t *n, int *status);
#endif
