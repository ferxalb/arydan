#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "cache.h"
#include "build.h"
#include "sha256.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
static const char marker[] = "build/.erydan";
static const char *const kinds[] = {"debug", "release", "wasm", "cache"};
enum { KINDS = 4, MOST = 1 << 28 };
static unsigned char *whole_file(const char *path, size_t *n) {
  int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  unsigned char *all = NULL;
  *n = 0;
  if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 &&
      st.st_size <= MOST && (all = malloc((size_t)st.st_size + 1)))
    while (*n < (size_t)st.st_size) {
      const ssize_t got = read(fd, all + *n, (size_t)st.st_size - *n);
      if (got < 0 && errno == EINTR)
        continue;
      if (got <= 0) {
        free(all);
        all = NULL;
        break;
      }
      *n += (size_t)got;
    }
  if (fd >= 0)
    close(fd);
  return all;
}
static bool digest_file(const char *path, char out[65]) {
  size_t n;
  unsigned char *all = whole_file(path, &n);
  if (!all)
    return false;
  sha256_hex(all, n, out);
  free(all);
  return true;
}
/* This compiler. What it makes depends on all of it. */
static bool digest_self(char out[65]) {
#ifdef __APPLE__
  char path[PATH_MAX];
  uint32_t n = sizeof path;
  return !_NSGetExecutablePath(path, &n) && digest_file(path, out);
#else
  return digest_file("/proc/self/exe", out);
#endif
}
/* Machine code of this compiler where it can be linked, and otherwise C. */
static bool direct(const Program *p, const Plan *plan) {
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
#ifdef HOST_LD
  if (uses_netx(p))
    return false;
#else
  (void)p;
#endif
  return !plan->release;
#else
  (void)p, (void)plan;
  return false;
#endif
}
static const char *target_of(const Plan *plan) {
#ifdef HOST_TARGET
  return plan->wasm ? "wasm32-core" : HOST_TARGET;
#else
  return plan->wasm ? "wasm32-core" : "host";
#endif
}
bool make_program(const Program *p, const Plan *plan, const Source *sources,
                  const char *out, Error *e) {
  if (!plan->wasm && !plan->files &&
      (uses_effect(p, EFFECT_READ_FILE) ||
       uses_effect(p, EFFECT_CREATE_FILE))) {
    *e = (Error){16, {0, 0}, "program needs permission for files", 0};
    return false;
  }
  if (!plan->wasm && !plan->net && uses_network(p)) {
    *e = (Error){17, {0, 0}, "program needs permission for the network", 0};
    return false;
  }
  Object o;
  if (plan->wasm) {
    if (!emit_wasm(p, sources, &o, e))
      return false;
    const bool done = publish_bytes(&o, out);
    free_object(&o);
    if (done)
      return true;
  } else if (direct(p, plan)) {
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
    const Target *t = find_target(HOST_TARGET);
    *e = (Error){503, {0, 0}, "native target is unknown", 0};
    if (!t || !emit_native_mode(p, t, MODE_APPLICATION, &o, e)) {
      /* What that backend has no form for, the C compiler can make. */
      if (e->code == 504 && native(p, MODE_APPLICATION, out, "-O2"))
        return true;
      return false;
    }
    const Linked linked = link_native(&o, out, uses_netx(p));
    free_object(&o);
    if (linked == LINK_DONE)
      return true;
    if (linked == LINK_REFUSED) {
      *e = (Error){
          505, {0, 0}, "linked program failed its independent check", 0};
      return false;
    }
#endif
  } else if (native(p, MODE_APPLICATION, out, "-O2"))
    return true;
  *e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
  return false;
}
static bool make_directory(const char *path) {
  struct stat st;
  return !mkdir(path, 0777) ||
         (errno == EEXIST && !lstat(path, &st) && S_ISDIR(st.st_mode));
}
static bool ours(void) {
  struct stat st;
  return !lstat("build", &st) && S_ISDIR(st.st_mode) && !lstat(marker, &st) &&
         S_ISREG(st.st_mode);
}
bool own_build(void) {
  if (!ours()) {
    /* Only a directory that is new here can become one of this kind. */
    if (mkdir("build", 0777))
      return false;
    int fd = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (fd < 0 || close(fd))
      return false;
  }
  return make_directory("build/cache");
}
/* All that a build depends on, as one text, and its digest. */
static bool key_of(const Program *p, const Plan *plan, const Loaded *l,
                   char out[65]) {
  char self[65], runtime[65] = "-", path[4096];
  if (!digest_self(self) ||
      (uses_netx(p) && netx_runtime(path) && !digest_file(path, runtime)))
    return false;
  char *text = NULL;
  size_t n = 0;
  FILE *f = open_memstream(&text, &n);
  if (!f)
    return false;
  fprintf(f,
          "cache 1\ncompiler %s\nruntime %s\ntarget %s\nbackend %s\nflags %s\n"
          "abi 1\npermissions %d %d\ntest %u\n",
          self, runtime, target_of(plan),
          plan->wasm        ? "wasm"
          : direct(p, plan) ? "native"
                            : "c",
          plan->release ? "-O2" : "-", plan->files, plan->net, plan->test);
  for (unsigned k = 0; k < l->count; k++) {
    char digest[65];
    sha256_hex(l->source[k].text, l->source[k].bytes, digest);
    fprintf(f, "source %s %u %zu %s\n", k ? l->source[k].name : "-",
            l->edition[k], l->source[k].bytes, digest);
  }
  const bool ok = !fclose(f);
  if (ok)
    sha256_hex((const unsigned char *)text, n, out);
  free(text);
  return ok;
}
static bool write_digest(const char *path, const char digest[65]) {
  char fresh[4096];
  if (snprintf(fresh, sizeof fresh, "%s.new", path) >= (int)sizeof fresh)
    return false;
  unlink(fresh); /* left by a build that was stopped */
  int fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
  if (fd < 0)
    return false;
  const bool ok = write(fd, digest, 64) == 64;
  return !close(fd) && ok && !rename(fresh, path);
}
bool cached_program(const Program *p, const Plan *plan, const Loaded *l,
                    char out[4096], bool *reused, Error *e) {
  char key[65], sum[4096], digest[65];
  *reused = false;
  *e = (Error){20, {0, 0}, "the directory build cannot be used", 0};
  if (!own_build() || !key_of(p, plan, l, key))
    return false;
  snprintf(out, 4096, "build/cache/%s", key);
  snprintf(sum, sizeof sum, "build/cache/%s.sum", key);
  /* A file that is not what was made is made again. */
  size_t n;
  unsigned char *said = whole_file(sum, &n);
  *reused = said && n == 64 && digest_file(out, digest) &&
            !memcmp(said, digest, 64);
  free(said);
  if (*reused)
    return true;
  unlink(sum);
  unlink(out);
  if (!make_program(p, plan, l->source, out, e))
    return false;
  if (digest_file(out, digest) && write_digest(sum, digest))
    return true;
  *e = (Error){20, {0, 0}, "the directory build cannot be used", 0};
  return false;
}
bool deliver(const char *cached, const char *kind, const char *name,
             char out[4096]) {
  char fresh[4096], directory[64];
  snprintf(directory, sizeof directory, "build/%s", kind);
  snprintf(out, 4096, "build/%s/%s", kind, name);
  snprintf(fresh, sizeof fresh, "build/%s/.%s.new", kind, name);
  if (!make_directory(directory))
    return false;
  size_t n;
  unsigned char *all = whole_file(cached, &n);
  if (!all)
    return false;
  unlink(fresh);
  int fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0777);
  size_t done = 0;
  while (fd >= 0 && done < n) {
    const ssize_t put = write(fd, all + done, n - done);
    if (put < 0 && errno == EINTR)
      continue;
    if (put <= 0)
      break;
    done += (size_t)put;
  }
  free(all);
  if (fd < 0)
    return false;
  if (close(fd) || done < n || rename(fresh, out)) {
    unlink(fresh);
    return false;
  }
  return true;
}
static bool hexadecimal(const char *s, size_t n) {
  for (size_t k = 0; k < n; k++)
    if (!((s[k] >= '0' && s[k] <= '9') || (s[k] >= 'a' && s[k] <= 'f')))
      return false;
  return true;
}
/* A name that only this file gives. For what was delivered that is any plain
   file in the directory of its kind. */
static bool made_here(const char *kind, const char *name) {
  if (strcmp(kind, "cache") != 0)
    return true;
  const size_t n = strlen(name);
  return n >= 64 && hexadecimal(name, 64) &&
         (n == 64 || !strcmp(name + 64, ".sum") ||
          !strcmp(name + 64, ".sum.new"));
}
/* The private directory of a build that was stopped, with the names that
   posix.c gives. */
static void clean_scratch(int parent, const char *name) {
  static const char *const names[] = {"unit",    "unit.c", "unit.o", "library",
                                      "program", "image",  "header"};
  int fd = openat(parent, name,
                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0)
    return;
  for (size_t k = 0; k < sizeof names / sizeof *names; k++)
    unlinkat(fd, names[k], 0);
  close(fd);
  unlinkat(parent, name, AT_REMOVEDIR);
}
bool clean_build(void) {
  struct stat st;
  if (lstat("build", &st))
    return errno == ENOENT;
  if (!ours())
    return false;
  int build = open("build", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (build < 0)
    return false;
  for (unsigned k = 0; k < KINDS; k++) {
    int fd = openat(build, kinds[k],
                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *d = fd < 0 ? NULL : fdopendir(fd);
    if (!d) {
      if (fd >= 0)
        close(fd);
      continue;
    }
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
      if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..") ||
          fstatat(fd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW))
        continue;
      if (S_ISDIR(st.st_mode) && !strncmp(entry->d_name, ".ery-", 5) &&
          strlen(entry->d_name) == 11)
        clean_scratch(fd, entry->d_name);
      else if (S_ISREG(st.st_mode) && made_here(kinds[k], entry->d_name))
        unlinkat(fd, entry->d_name, 0);
    }
    closedir(d);
    unlinkat(build, kinds[k], AT_REMOVEDIR); /* unless something is left */
  }
  close(build);
  /* With anything else in it the directory stays, and stays ours. */
  DIR *d = opendir("build");
  unsigned left = 0;
  if (d) {
    while (readdir(d))
      left++;
    closedir(d);
  }
  return left != 3 || (!unlink(marker) && !rmdir("build"));
}
