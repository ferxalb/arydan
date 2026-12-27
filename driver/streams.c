#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "streams.h"
#include "inspect.h"
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static uint64_t read_stream(void *context, unsigned char *to, size_t n) {
  (void)context;
  ssize_t moved;
  do
    moved = read(STDIN_FILENO, to, n);
  while (moved < 0 && errno == EINTR);
  return moved < 0 ? HOST_FAILED : (uint64_t)moved;
}
static uint64_t write_stream(void *context, Stream stream,
                             const unsigned char *from, size_t n) {
  (void)context;
  ssize_t moved;
  do
    moved =
        write(stream == STREAM_OUT ? STDOUT_FILENO : STDERR_FILENO, from, n);
  while (moved < 0 && errno == EINTR);
  return moved > 0                     ? (uint64_t)moved
         : moved < 0 && errno == EPIPE ? HOST_CLOSED
                                       : HOST_FAILED;
}
int run_application(const Program *p, const Files *files, const Net *net,
                    const Netx *netx, char **arguments, unsigned count,
                    const Source *sources) {
  static const Host host = {.read = read_stream, .write = write_stream};
  Argument *given = calloc(count ? count : 1, sizeof *given);
  if (!given)
    return report((Error){4, {0, 0}, "allocation failed", 0}, sources);
  for (unsigned k = 0; k < count; k++)
    given[k] =
        (Argument){(const unsigned char *)arguments[k], strlen(arguments[k])};
  signal(SIGPIPE, SIG_IGN);
  /* Past the limit of a file a write fails. A program that uses streams alone
     is stopped there instead, as it always was. */
  if (least_version(p, sources) >= 7)
    signal(SIGXFSZ, SIG_IGN);
  const Grants grants = {&host, files, given, count, net, netx};
  uint64_t value;
  Error e;
  bool ended = evaluate_granted(p, &grants, &value, &e);
  free(given);
  if (ended)
    return value > STATUS_LAST ? STATUS_RANGE : (int)value;
  if (e.code == 16 || e.code == 17)
    return report(e, sources);
  /* As a built program says it: with the module's number unless it is the root.
   */
  unsigned m = 0, root = modules(p) - 1;
  while (m < root && module_source(p, m) != e.source)
    m++;
  fprintf(stderr, "E%03u %u %u", e.code, e.at.start, e.at.end);
  if (m < root)
    fprintf(stderr, " m%u", m);
  fputc('\n', stderr);
  return STATUS_TRAP;
}
