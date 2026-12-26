#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "files.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
/* The interpreter has checked that `name` is one component. The last flags keep
   a link from being followed, a pipe or device from being waited for and a
   terminal from becoming that of the process. */
static int open_name(const char *name, int flags, Moved *said) {
  int fd;
  do
    fd = open(name, flags | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC,
              0666);
  while (fd < 0 && errno == EINTR);
  *said = (Moved){fd >= 0                            ? OUTCOME_OK
                  : errno == ENOENT                  ? OUTCOME_MISSING
                  : errno == EEXIST                  ? OUTCOME_EXISTS
                  : errno == ELOOP || errno == ENXIO ? OUTCOME_REFUSED
                                                     : OUTCOME_FAILED,
                  0};
  return fd;
}
/* A close is never repeated: the descriptor is gone, whatever it says. The
   first failure is the one that is reported. */
static Moved finish(int fd, Moved said) {
  if (close(fd) && said.outcome == OUTCOME_OK)
    said.outcome = OUTCOME_UNCLOSED;
  return said;
}
static Moved read_file(void *context, const char *name, unsigned char *to,
                       size_t n) {
  (void)context;
  Moved said;
  int fd = open_name(name, O_RDONLY, &said);
  if (fd < 0)
    return said;
  struct stat st;
  if (fstat(fd, &st))
    said.outcome = OUTCOME_FAILED;
  else if (!S_ISREG(st.st_mode))
    said.outcome = OUTCOME_REFUSED;
  while (said.outcome == OUTCOME_OK) {
    /* With no room left one more byte tells whether that was all. */
    unsigned char past;
    const size_t room = n - (size_t)said.count;
    ssize_t got = read(fd, room ? to + said.count : &past, room ? room : 1);
    if (got < 0 && errno == EINTR)
      continue;
    if (!got)
      break;
    if (got < 0)
      said.outcome = OUTCOME_FAILED;
    else if (!room)
      said.outcome = OUTCOME_SMALL;
    else
      said.count += (uint64_t)got;
  }
  return finish(fd, said);
}
static Moved create_file(void *context, const char *name,
                         const unsigned char *from, size_t n) {
  (void)context;
  Moved said;
  int fd = open_name(name, O_WRONLY | O_CREAT | O_EXCL, &said);
  if (fd < 0)
    return said;
  while (said.outcome == OUTCOME_OK && said.count < n) {
    ssize_t put = write(fd, from + said.count, n - (size_t)said.count);
    if (put < 0 && errno == EINTR)
      continue;
    if (put <= 0)
      said.outcome = OUTCOME_FAILED;
    else
      said.count += (uint64_t)put;
  }
  return finish(fd, said);
}
const Files working_directory = {.read = read_file, .create = create_file};
