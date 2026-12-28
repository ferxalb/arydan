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
typedef enum { RAN, RAN_OUT_OF_TIME, RAN_NOT } Ran;
/* Runs it without input until a deadline. What it prints is kept up to `room`
   bytes. Everything it started is ended with it. */
Ran run_limited(const char *path, unsigned milliseconds, char *output,
                size_t room, size_t *n, int *status);
#endif
