#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "format.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "format_part.h"
#include "part.h"
#define ASK(result, name, ...) ran(ery_format_##name(__VA_ARGS__, &(result)))
#else
#include "format_part.c"
#define ASK(result, name, ...) (result) = erydan_format_##name(__VA_ARGS__)
#endif
enum { ROOM = 1 << 19, DEPTH = 256, STOP = 256, LINE = 257 };
/* A reader of what a layout may not change: every byte outside of blanks, and
   the end of every line that has one. What is quoted counts with its blanks. It
   knows nothing of how the layout was made. */
typedef struct {
  const unsigned char *s;
  size_t n, i;
  bool modern, some;
  unsigned char quote;
  bool comment;
  unsigned open; /* braces in a text */
} Reader;
static unsigned next_byte(Reader *r) {
  for (;;) {
    if (r->i == r->n)
      return STOP;
    const unsigned char c = r->s[r->i++];
    if (c == '\n') {
      r->quote = 0;
      r->comment = false;
      r->open = 0;
      if (!r->some)
        continue;
      r->some = false;
      return LINE;
    }
    if (r->comment || r->quote) {
      if (r->comment && (c == ' ' || c == '\t' || c == '\r')) {
        /* Only at the end of a line. */
        size_t k = r->i;
        while (k < r->n && (r->s[k] == ' ' || r->s[k] == '\t' ||
                            r->s[k] == '\r'))
          k++;
        if (k == r->n || r->s[k] == '\n')
          continue;
      }
      if (r->quote && c == '\\' && r->i < r->n && r->s[r->i] != '\n' &&
          !r->open) {
        /* The byte behind it closes nothing. Both are compared as one. */
        return 1000u + r->s[r->i++];
      }
      if (r->quote == '"' && r->modern) {
        r->open += c == '{';
        r->open -= c == '}' && r->open;
      }
      if (c == r->quote && !r->open)
        r->quote = 0;
      return c;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\f')
      continue;
    r->some = true;
    if (c == '"' || c == '\'')
      r->quote = c;
    r->comment = (r->modern && c == '#') ||
                 (c == '/' && r->i < r->n && r->s[r->i] == '/');
    return c;
  }
}
/* Whether two words of a source became one, or one two. */
static bool word_byte(unsigned c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || (c > 127 && c < 256);
}
static bool same_code(const unsigned char *a, size_t n, const unsigned char *b,
                      size_t m, Edition edition) {
  Reader x = {.s = a, .n = n, .modern = edition == EDITION_2026},
         y = {.s = b, .n = m, .modern = edition == EDITION_2026};
  unsigned before = 0;
  size_t xi = 0, yi = 0;
  for (;;) {
    const unsigned c = next_byte(&x), d = next_byte(&y);
    /* The last line may have had no end. */
    if (c == STOP || d == STOP)
      return (c == STOP || (c == LINE && next_byte(&x) == STOP)) &&
             (d == STOP || (d == LINE && next_byte(&y) == STOP));
    if (c != d)
      return false;
    if (word_byte(before) && word_byte(c) && !x.comment && !x.quote &&
        (x.i - xi > 1) != (y.i - yi > 1))
      return false;
    before = c;
    xi = x.i;
    yi = y.i;
  }
}
static bool lay_out(const unsigned char *s, size_t n, Edition edition,
                    unsigned char *out, size_t *made) {
  static unsigned char levels[DEPTH];
  uint64_t size = 0;
  ASK(size, run, s, n, edition == EDITION_2026, out, ROOM, levels, DEPTH);
  *made = size;
  return size <= ROOM;
}
/* Another file under the same name, at once or not at all. */
static bool replace(const char *path, const unsigned char *s, size_t n,
                    mode_t mode) {
  const size_t length = strlen(path);
  char *fresh = malloc(length + sizeof ".XXXXXX");
  if (!fresh)
    return false;
  memcpy(fresh, path, length);
  memcpy(fresh + length, ".XXXXXX", sizeof ".XXXXXX");
  int fd = mkstemp(fresh);
  bool ok = fd >= 0;
  for (size_t done = 0; ok && done < n;) {
    const ssize_t put = write(fd, s + done, n - done);
    if (put > 0)
      done += (size_t)put;
    else
      ok = put < 0 && errno == EINTR;
  }
  if (fd >= 0) {
    ok = !fchmod(fd, mode & 0777) && ok;
    ok = !close(fd) && ok;
    ok = ok && !rename(fresh, path);
    if (!ok)
      unlink(fresh);
  }
  free(fresh);
  return ok;
}
Layout format_file(const char *path, Edition edition, bool check) {
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  if (fd < 0)
    return NOT_FORMATTED;
  unsigned char *all = malloc(BYTES + 1 + 2 * (size_t)ROOM);
  size_t n = 0;
  ssize_t got = -1;
  if (all && !fstat(fd, &st) && S_ISREG(st.st_mode))
    while (n <= BYTES && (got = read(fd, all + n, BYTES + 1 - n)) > 0)
      n += (size_t)got;
  close(fd);
  if (!all)
    return NOT_FORMATTED;
  Layout result = NOT_FORMATTED;
  unsigned char *once = all + BYTES + 1, *twice = once + ROOM;
  size_t a, b;
  /* What it means has not changed, and the next time nothing does. */
  if (!got && n <= BYTES && lay_out(all, n, edition, once, &a) &&
      same_code(all, n, once, a, edition) &&
      lay_out(once, a, edition, twice, &b) && a == b &&
      !memcmp(once, twice, a)) {
    if (a == n && !memcmp(all, once, n))
      result = LAID_OUT;
    else if (check || (a <= BYTES && replace(path, once, a, st.st_mode)))
      result = CHANGED;
  }
  free(all);
  return result;
}
