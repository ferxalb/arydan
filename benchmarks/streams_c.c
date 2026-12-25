/* hello, copy or count of examples/system in C, for bench_streams: PROGRAM is
   the call that makes it one of them. The same buffer, the same transfers and
   the same statuses, with `read` and `write` of the system and the checks that
   those programs have: a transfer that was interrupted is made again, and a
   part that was written is continued. */
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

enum { BUFFER = 65536 };

static ssize_t take(unsigned char *bytes, size_t size) {
  ssize_t got;
  do
    got = read(0, bytes, size);
  while (got < 0 && errno == EINTR);
  return got;
}
static int give(const unsigned char *bytes, size_t size) {
  for (size_t done = 0; done < size;) {
    ssize_t part = write(1, bytes + done, size - done);
    if (part > 0)
      done += (size_t)part;
    else if (part == 0 || errno != EINTR)
      return 0;
  }
  return 1;
}
static int hello(void) {
  return !give((const unsigned char *)"Hello, world\n", 13);
}
static int copy(unsigned char *buffer) {
  for (;;) {
    ssize_t got = take(buffer, BUFFER);
    if (got <= 0)
      return got < 0;
    if (!give(buffer, (size_t)got))
      return 2;
  }
}
static uint64_t lines(const unsigned char *bytes, size_t size) {
  uint64_t n = 0;
  for (size_t i = 0; i < size; i++)
    if (bytes[i] == 10)
      n++;
  return n;
}
static size_t decimal(unsigned char *text, size_t end, uint64_t value) {
  do {
    text[--end] = (unsigned char)(48 + value % 10);
    value /= 10;
  } while (value > 0);
  return end;
}
static int count(unsigned char *buffer) {
  uint64_t all = 0, ends = 0;
  for (;;) {
    ssize_t got = take(buffer, BUFFER);
    if (got < 0)
      return 1;
    if (got == 0)
      break;
    ends += lines(buffer, (size_t)got);
    all += (uint64_t)got;
  }
  unsigned char text[42];
  text[41] = 10;
  size_t at = decimal(text, 41, all);
  text[--at] = 32;
  at = decimal(text, at, ends);
  return give(text + at, 42 - at) ? 0 : 2;
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);
  unsigned char *buffer = calloc(BUFFER, 1);
  if (!buffer)
    return 121;
  int status = PROGRAM;
  free(buffer);
  return status;
}
