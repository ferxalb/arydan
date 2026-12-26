/* A library that is loaded before a program and makes the files of its working
   directory fail, for the interpreter and for generated C, whose calls it can
   replace. FAULT has any of these words:
     part    a read or a write moves at most 7 bytes
     again   each call is interrupted once before it does anything
     read2   the second read fails, and so on
     write2  the same of writes
     none    a write moves nothing
     close   a close fails, after it has closed
     look    the status of the file cannot be had
   A file is one that is opened as std::fs opens them. When the process ends,
   each of those has to have been closed once. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
enum { LIMIT = 1024 };
static bool ours[LIMIT];
static unsigned reads, writes;
static bool interrupted;
static bool fault(const char *word) {
  const char *all = getenv("FAULT");
  return all && strstr(all, word);
}
static bool again(void) {
  interrupted = fault("again") && !interrupted;
  if (interrupted)
    errno = EINTR;
  return interrupted;
}
static bool turn(const char *word, unsigned count) {
  const char *all = getenv("FAULT"), *at = all ? strstr(all, word) : NULL;
  return at && (unsigned)(at[strlen(word)] - '0') == count;
}
static bool file(int fd) { return fd >= 0 && fd < LIMIT && ours[fd]; }
static void complain(const char *what) {
  if (syscall(SYS_write, 2, what, strlen(what)) < 0)
    _exit(99);
}
int open(const char *name, int flags, ...) {
  va_list rest;
  va_start(rest, flags);
  const mode_t mode = flags & O_CREAT ? va_arg(rest, mode_t) : 0;
  va_end(rest);
  const bool one = flags & O_NOFOLLOW && !strchr(name, '/');
  if (one && again())
    return -1;
  const int fd = (int)syscall(SYS_openat, AT_FDCWD, name, flags, mode);
  if (one && fd >= 0) {
    if (fd >= LIMIT || !(flags & O_CLOEXEC) || !(flags & O_NONBLOCK) ||
        !(flags & O_NOCTTY))
      complain("a file is opened in another way\n");
    else
      ours[fd] = true;
  }
  return fd;
}
ssize_t read(int fd, void *to, size_t n) {
  if (file(fd)) {
    if (again())
      return -1;
    if (turn("read", ++reads)) {
      errno = EIO;
      return -1;
    }
    if (fault("part") && n > 7)
      n = 7;
  }
  return syscall(SYS_read, fd, to, n);
}
/* What the headers of some systems make of a read into a known array. */
ssize_t __read_chk(int fd, void *to, size_t n, size_t room);
ssize_t __read_chk(int fd, void *to, size_t n, size_t room) {
  if (n > room)
    abort();
  return read(fd, to, n);
}
ssize_t write(int fd, const void *from, size_t n) {
  if (file(fd)) {
    if (again())
      return -1;
    if (turn("write", ++writes)) {
      errno = ENOSPC;
      return -1;
    }
    if (fault("none"))
      return 0;
    if (fault("part") && n > 7)
      n = 7;
  }
  return syscall(SYS_write, fd, from, n);
}
int fstat(int fd, struct stat *st) {
  if (file(fd) && fault("look")) {
    errno = EIO;
    return -1;
  }
  return fstatat(fd, "", st, AT_EMPTY_PATH);
}
int close(int fd) {
  const bool one = file(fd);
  const int said = (int)syscall(SYS_close, fd);
  if (one)
    ours[fd] = false;
  else if (said)
    complain("something is closed that is not open\n");
  if (one && fault("close")) {
    errno = EIO;
    return -1;
  }
  return said;
}
__attribute__((destructor)) static void left(void) {
  for (int fd = 0; fd < LIMIT; fd++)
    if (ours[fd])
      complain("a file is left open\n");
}
