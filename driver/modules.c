/* The only place that turns a module's name into a file. A name is an
   identifier, so it has no separator and no dot; the file is the entry of the
   root's directory spelled exactly so, a regular file and not a link, and no
   file is two modules. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "modules.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
enum { NAME_BYTES = 250 };
typedef struct {
  dev_t device;
  ino_t file;
} Identity;
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }
static bool same_but_case(const char *a, const char *b) {
  while (*a && lower((unsigned char)*a) == lower((unsigned char)*b))
    a++, b++;
  return !*a && !*b;
}
/* One entry, spelled exactly, and none that differs from it only in case: the
   same program must name the same file on every host. */
static bool exact(int directory, const char *file) {
  int copy = openat(directory, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (copy < 0)
    return false;
  DIR *d = fdopendir(copy);
  if (!d) {
    close(copy);
    return false;
  }
  unsigned matches = 0;
  bool spelled = false;
  struct dirent *entry;
  while ((entry = readdir(d)) != NULL)
    if (same_but_case(entry->d_name, file)) {
      matches++;
      spelled |= !strcmp(entry->d_name, file);
    }
  closedir(d);
  return matches == 1 && spelled;
}
/* The whole file, or one byte more than the limit so that the compiler reports
   it as too large. */
static unsigned char *contents(int fd, size_t *bytes) {
  unsigned char *text = malloc(BYTES + 1);
  if (!text)
    return NULL;
  size_t n = 0;
  while (n <= BYTES) {
    ssize_t got = read(fd, text + n, BYTES + 1 - n);
    if (got < 0) {
      free(text);
      return NULL;
    }
    if (!got)
      break;
    n += (size_t)got;
  }
  *bytes = n;
  return text;
}
static bool module(Loaded *l, Identity *seen, int directory, const char *name) {
  char file[NAME_BYTES + sizeof ".ery"];
  size_t n = strlen(name);
  memcpy(file, name, n);
  memcpy(file + n, ".ery", sizeof ".ery");
  if (!exact(directory, file))
    return false;
  /* Not blocking, so that a name that turns out to be a pipe cannot hang. */
  int fd =
      openat(directory, file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0)
    return false;
  struct stat st;
  bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode);
  for (unsigned k = 0; ok && k < l->count; k++)
    ok = seen[k].device != st.st_dev || seen[k].file != st.st_ino;
  Source *s = &l->source[l->count];
  if (ok) {
    s->text = contents(fd, &s->bytes);
    s->name = strdup(name);
    ok = s->text && s->name;
    if (ok) {
      seen[l->count++] = (Identity){st.st_dev, st.st_ino};
    } else {
      free((void *)s->text);
      free((void *)s->name);
      *s = (Source){0};
    }
  }
  close(fd);
  return ok;
}
static void choose_edition(Loaded *l, unsigned k) {
  const Source *s = &l->source[k];
  Edition e = l->choose == BY_CONTENT ? detect_edition(s->text, s->bytes)
              : l->choose == ALL_2026 ? EDITION_2026
                                      : EDITION_CLASSIC;
  for (unsigned c = 0; k && c < l->nclassic; c++)
    if (!strcmp(l->classic[c], s->name))
      e = EDITION_CLASSIC;
  l->edition[k] = (unsigned char)e;
}
static bool loaded(const Loaded *l, const unsigned char *at, size_t n) {
  for (unsigned k = 1; k < l->count; k++)
    if (strlen(l->source[k].name) == n && !memcmp(l->source[k].name, at, n))
      return true;
  return false;
}
/* The directory of the root file, which is the one the caller authorized. */
static int root_directory(const char *root, Identity *self) {
  struct stat st;
  if (stat(root, &st))
    return -1;
  *self = (Identity){st.st_dev, st.st_ino};
  const char *slash = strrchr(root, '/');
  if (!slash)
    return open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  size_t n = slash == root ? 1 : (size_t)(slash - root);
  char *path = malloc(n + 1);
  if (!path)
    return -1;
  memcpy(path, root, n);
  path[n] = 0;
  int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  free(path);
  return fd;
}
bool load_modules(Loaded *l, const char *root, Error *e) {
  Identity seen[MODULES];
  int directory = root_directory(root, &seen[0]);
  int beside = l->beside ? open(l->beside, O_RDONLY | O_DIRECTORY | O_CLOEXEC)
                         : -1;
  *e = (Error){14, {0, 0}, "module file unavailable or ambiguous", 0};
  if (directory < 0) {
    if (beside >= 0)
      close(beside);
    return false;
  }
  bool ok = true;
  /* Each source in turn, including those this loop appends. A name is read
     once, so the loop ends; cycles are the compiler's to reject. */
  for (unsigned k = 0; ok && k < l->count; k++) {
    const Source *s = &l->source[k];
    Span at[MODULES];
    unsigned count;
    if (s->bytes > BYTES) {
      *e = (Error){1, {0, 0}, "source too large", k};
      ok = false;
      break;
    }
    choose_edition(l, k);
    if (!imports_as((Edition)l->edition[k], s->text, s->bytes, at, &count,
                    e)) {
      e->source = k;
      ok = false;
      break;
    }
    for (unsigned j = 0; ok && j < count; j++) {
      const unsigned char *spelling = l->source[k].text + at[j].start;
      size_t n = at[j].end - at[j].start;
      if (loaded(l, spelling, n))
        continue;
      *e = (Error){14, at[j], "module file unavailable or ambiguous", k};
      char name[NAME_BYTES + 1];
      if (l->count == MODULES) {
        *e = (Error){2, at[j], "module limit", k};
        ok = false;
      } else if (n > NAME_BYTES)
        ok = false;
      else {
        memcpy(name, spelling, n);
        name[n] = 0;
        const unsigned here = l->count;
        ok = module(l, seen, directory, name);
        if (beside >= 0) {
          const bool there = module(l, seen, beside, name);
          l->aside[here] = there && !ok;
          ok = ok != there;
        }
      }
    }
  }
  close(directory);
  if (beside >= 0)
    close(beside);
  if (ok)
    *e = (Error){0};
  return ok;
}
bool load_program(Loaded *l, const char *root, Error *e) {
  *e = (Error){10, {0, 0}, "cannot read file", 0};
  int fd = open(root, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0)
    return false;
  struct stat st;
  Source *s = &l->source[0];
  if (!fstat(fd, &st) && S_ISREG(st.st_mode))
    s->text = contents(fd, &s->bytes);
  close(fd);
  if (!s->text)
    return false;
  l->count = 1;
  return load_modules(l, root, e);
}
void unload(Loaded *l) {
  for (unsigned k = 0; k < l->count; k++) {
    free((void *)l->source[k].text);
    free((void *)l->source[k].name);
  }
  l->count = 0;
}
