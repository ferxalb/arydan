/* args, number, filecat and filecopy of examples/system and load.ery in C, for
   bench_files: PROGRAM is the call that makes it one of them. The same buffers,
   the same calls of the system and the same statuses, for what the benchmark
   does with them. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { WORD = 65536, FILE_BYTES = 1048576, NAME = 255 };
enum { OPENED = O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC };

/* All n bytes to a descriptor. */
static int give(int fd, const void *from, size_t n) {
  const unsigned char *bytes = from;
  for (size_t done = 0; done < n;) {
    ssize_t part = write(fd, bytes + done, n - done);
    if (part > 0)
      done += (size_t)part;
    else if (part == 0 || errno != EINTR)
      return 0;
  }
  return 1;
}
static int named(const char *name) {
  size_t n = strlen(name);
  return n && n <= NAME && !strchr(name, '/') && strcmp(name, ".") &&
         strcmp(name, "..");
}
/* A whole regular file, or -1. */
static ssize_t load(const char *name, unsigned char *to, size_t room) {
  int fd = named(name) ? open(name, O_RDONLY | OPENED) : -1;
  if (fd < 0)
    return -1;
  struct stat st;
  size_t done = 0;
  int good = !fstat(fd, &st) && S_ISREG(st.st_mode);
  while (good) {
    unsigned char past;
    ssize_t got =
        done < room ? read(fd, to + done, room - done) : read(fd, &past, 1);
    if (got < 0 && errno == EINTR)
      continue;
    if (got == 0)
      break;
    good = got > 0 && done < room;
    if (good)
      done += (size_t)got;
  }
  return close(fd) || !good ? -1 : (ssize_t)done;
}
static int store(const char *name, const unsigned char *from, size_t n) {
  int fd =
      named(name) ? open(name, O_WRONLY | O_CREAT | O_EXCL | OPENED, 0666) : -1;
  if (fd < 0)
    return 0;
  int good = give(fd, from, n);
  return !close(fd) && good;
}
static size_t decimal(unsigned char *text, uint64_t value) {
  size_t n = 1;
  for (uint64_t rest = value / 10; rest; rest /= 10)
    n++;
  for (size_t i = n; i--; value /= 10)
    text[i] = (unsigned char)(48 + value % 10);
  return n;
}
static int line(const unsigned char *bytes, size_t n) {
  return give(1, bytes, n) && give(1, "\n", 1);
}
static int args(unsigned char *buffer, int argc, char **argv) {
  unsigned char digits[20];
  if (!line(digits, decimal(digits, (uint64_t)argc - 1)))
    return 1;
  size_t longest = 0;
  for (int i = 1; i < argc; i++) {
    size_t n = strlen(argv[i]);
    if (n > WORD)
      return 2;
    memcpy(buffer, argv[i], n);
    if (!line(buffer, n))
      return 1;
    if (n > longest)
      longest = n;
  }
  return !line(digits, decimal(digits, longest));
}
static int number(unsigned char *word, int argc, char **argv) {
  uint64_t sum = 0;
  for (int i = 1; i < argc; i++) {
    uint64_t value = 0;
    const char *s = argv[i];
    if (strlen(s) > 64)
      return 2;
    if (!*s)
      return 3;
    for (; *s; s++) {
      uint64_t digit = (uint64_t)(unsigned char)*s - 48;
      if (digit > 9)
        return 3;
      if (value > (UINT64_MAX - digit) / 10)
        return 4;
      value = value * 10 + digit;
    }
    if (value > UINT64_MAX - sum)
      return 4;
    sum += value;
  }
  size_t n = decimal(word, sum);
  word[n] = 10;
  return !give(1, word, n + 1);
}
static int filecat(unsigned char *buffer, int argc, char **argv) {
  if (argc != 2)
    return 2;
  ssize_t n = load(argv[1], buffer, FILE_BYTES);
  return n < 0 ? 10 : !give(1, buffer, (size_t)n);
}
static int filecopy(unsigned char *buffer, int argc, char **argv) {
  if (argc != 3)
    return 2;
  ssize_t n = load(argv[1], buffer, FILE_BYTES);
  return n < 0 ? 10 : store(argv[2], buffer, (size_t)n) ? 0 : 20;
}
static int again(unsigned char *buffer, int argc, char **argv) {
  uint64_t all = 0;
  (void)argc, (void)argv;
  for (int i = 0; i < 1024; i++) {
    ssize_t n = load("input", buffer, FILE_BYTES);
    if (n < 0)
      return 1;
    all += (uint64_t)n;
  }
  return all == 1073741824 ? 0 : 2;
}
int main(int argc, char **argv) {
  /* Each of these is used by one of the programs. */
  (void)args, (void)number, (void)filecat, (void)filecopy, (void)again;
  signal(SIGPIPE, SIG_IGN);
  unsigned char *buffer = calloc(SIZE, 1);
  if (!buffer)
    return 121;
  int status = PROGRAM(buffer, argc, argv);
  free(buffer);
  return status;
}
