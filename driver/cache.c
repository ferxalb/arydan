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
static bool digest_file(const char *path, char out[65], size_t *size_out) {
  size_t n;
  unsigned char *all = whole_file(path, &n);
  if (!all)
    return false;
  sha256_hex(all, n, out);
  if (size_out)
    *size_out = n;
  free(all);
  return true;
}
/* This compiler. What it makes depends on all of it. */
static bool digest_self(char out[65]) {
#ifdef __APPLE__
  char path[PATH_MAX];
  uint32_t n = sizeof path;
  return !_NSGetExecutablePath(path, &n) && digest_file(path, out, NULL);
#else
  return digest_file("/proc/self/exe", out, NULL);
#endif
}
static const char *profile_name(Profile prof) {
  return prof == PROFILE_RELEASE ? "release" : "debug";
}
static const char *c_flags(Profile prof) {
  return prof == PROFILE_RELEASE ? "-O2" : "-O0";
}
static bool host_has_native(void) {
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
  return true;
#else
  return false;
#endif
}
static const char *runtime_of(const Program *p, Backend actual) {
  if (actual == BACKEND_WASM)
    return "none";
  if (actual == BACKEND_C) {
#if defined(__APPLE__)
    return uses_netx(p) ? "c-darwin-tls" : "c-host";
#elif defined(HOST_TLS_OPENSSL)
    return uses_netx(p) ? "c-openssl" : "c-host";
#else
    return "c-host";
#endif
  }
#ifdef HOST_MACOS_TOOLCHAIN
  return uses_netx(p) ? "libery_netx.a" : "libSystem";
#else
  return "linux-static";
#endif
}
static const char *verification_of(Backend actual) {
  return actual == BACKEND_WASM     ? "wasm-check"
         : actual == BACKEND_NATIVE ? "witness+image"
                                    : "c-compiler";
}
static const char *backend_name(Backend actual) {
  return actual == BACKEND_WASM     ? "wasm"
         : actual == BACKEND_NATIVE ? "native"
                                    : "c";
}
static const char *target_of(Backend actual) {
  if (actual == BACKEND_WASM)
    return "wasm32-core";
  if (actual == BACKEND_C)
    return "host";
#ifdef HOST_TARGET
  return HOST_TARGET;
#else
  return "unsupported";
#endif
}
/* Separates optimization profile from backend selection. Explicit requests
   never silently fall back. BACKEND_AUTO defaults compatible projects to native
   in both debug and release profiles. */
static bool resolve_backend(const Program *p, const Plan *plan,
                            Backend *actual, bool *fallback, Error *e) {
  *fallback = false;
  if (plan->backend == BACKEND_WASM) {
    *actual = BACKEND_WASM;
    return true;
  }
  if (plan->backend == BACKEND_C) {
    *actual = BACKEND_C;
    return true;
  }
  if (plan->backend == BACKEND_NATIVE) {
    if (!host_has_native()) {
      *e = (Error){503, {0, 0}, "no native backend for this host target", 0};
      return false;
    }
    *actual = BACKEND_NATIVE;
    return true;
  }
  /* BACKEND_AUTO */
  if (!host_has_native()) {
    *actual = BACKEND_C;
    *fallback = true;
    return true;
  }
#if defined(HOST_LD)
  if (uses_netx(p)) {
    *actual = BACKEND_C;
    *fallback = true;
    return true;
  }
#else
  (void)p;
#endif
  *actual = BACKEND_NATIVE;
  return true;
}
static void fill_info(const Program *p, const Plan *plan, Backend actual,
                      bool fallback, BuildInfo *info) {
  if (!info)
    return;
  memset(info, 0, sizeof *info);
  snprintf(info->backend, sizeof info->backend, "%s", backend_name(actual));
  snprintf(info->target, sizeof info->target, "%s", target_of(actual));
  snprintf(info->profile, sizeof info->profile, "%s",
           profile_name(plan->profile));
  snprintf(info->flags, sizeof info->flags, "%s",
           actual == BACKEND_C ? c_flags(plan->profile) : "-");
  snprintf(info->runtime, sizeof info->runtime, "%s", runtime_of(p, actual));
  snprintf(info->verification, sizeof info->verification, "%s",
           verification_of(actual));
  info->fallback = fallback;
}
/* Verifies the actual file produced on disk: regular, non-empty, executable
   bit for native/C binaries, and WASM magic header for WebAssembly modules. */
static bool verify_artifact(const char *path, Backend actual,
                            BuildInfo *info) {
  struct stat st;
  if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0)
    return false;
  if (actual != BACKEND_WASM && !(st.st_mode & 0111))
    return false;
  if (actual == BACKEND_WASM) {
    unsigned char magic[4] = {0};
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      return false;
    const ssize_t got = read(fd, magic, 4);
    close(fd);
    if (got != 4 || magic[0] != 0 || magic[1] != 'a' || magic[2] != 's' ||
        magic[3] != 'm')
      return false;
  }
  if (info)
    return digest_file(path, info->sha256, &info->bytes);
  return true;
}
bool make_program(const Program *p, const Plan *plan, const Source *sources,
                  const char *out, BuildInfo *info, Error *e) {
  Backend actual = BACKEND_C;
  bool fallback = false;
  if (!resolve_backend(p, plan, &actual, &fallback, e))
    return false;
  if (actual != BACKEND_WASM && !plan->files &&
      (uses_effect(p, EFFECT_READ_FILE) ||
       uses_effect(p, EFFECT_CREATE_FILE))) {
    *e = (Error){16, {0, 0}, "program needs permission for files", 0};
    return false;
  }
  if (actual != BACKEND_WASM && !plan->net && uses_network(p)) {
    *e = (Error){17, {0, 0}, "program needs permission for the network", 0};
    return false;
  }
  if (fallback)
    fprintf(stderr,
            "note: auto backend selected c (%s) because native does not "
            "support this program on %s\n",
            c_flags(plan->profile), target_of(BACKEND_NATIVE));
  fill_info(p, plan, actual, fallback, info);
  Object o;
  bool ok = false;
  if (actual == BACKEND_WASM) {
    if (!emit_wasm(p, sources, &o, e))
      return false;
    ok = publish_bytes(&o, out);
    free_object(&o);
  } else if (actual == BACKEND_NATIVE) {
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
    const Target *t = find_target(HOST_TARGET);
    *e = (Error){503, {0, 0}, "native target is unknown", 0};
    if (!t || !emit_native_mode(p, t, MODE_APPLICATION, &o, e))
      return false; /* NEVER fall back to C when native was selected */
    const Linked linked = link_native(&o, out, uses_netx(p));
    free_object(&o);
    if (linked == LINK_REFUSED) {
      *e = (Error){
          505, {0, 0}, "linked program failed its independent check", 0};
      return false;
    }
    ok = linked == LINK_DONE;
#else
    *e = (Error){503, {0, 0}, "no native backend for this host target", 0};
    return false;
#endif
  } else {
    char *lvl = (char *)(plan->profile == PROFILE_RELEASE ? "-O2" : "-O0");
    ok = native(p, MODE_APPLICATION, out, lvl);
  }
  if (!ok) {
    *e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
    return false;
  }
  if (!verify_artifact(out, actual, info)) {
    unlink(out);
    *e = (Error){505, {0, 0}, "built artifact failed verification", 0};
    return false;
  }
  return true;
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
static bool key_of(const Program *p, const Plan *plan, Backend actual,
                   bool fallback, const Loaded *l, char out[65]) {
  char self[65], runtime[65] = "-", path[4096];
  if (!digest_self(self))
    return false;
  if (actual == BACKEND_NATIVE && uses_netx(p) && netx_runtime(path) &&
      !digest_file(path, runtime, NULL))
    return false;
  char *text = NULL;
  size_t n = 0;
  FILE *f = open_memstream(&text, &n);
  if (!f)
    return false;
  fprintf(f,
          "cache 2\ncompiler %s\nruntime %s %s\ntarget %s\nbackend %s\n"
          "profile %s\nflags %s\nverification %s\nfallback %d\n"
          "abi 1\npermissions %d %d\ntest %u\n",
          self, runtime_of(p, actual), runtime, target_of(actual),
          backend_name(actual), profile_name(plan->profile),
          actual == BACKEND_C ? c_flags(plan->profile) : "-",
          verification_of(actual), fallback ? 1 : 0, plan->files, plan->net,
          plan->test);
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
static bool write_text(const char *path, const char *text, size_t n) {
  char fresh[4096];
  if (snprintf(fresh, sizeof fresh, "%s.new", path) >= (int)sizeof fresh)
    return false;
  unlink(fresh); /* left by a build that was stopped */
  int fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
  if (fd < 0)
    return false;
  size_t done = 0;
  while (done < n) {
    const ssize_t put = write(fd, text + done, n - done);
    if (put < 0 && errno == EINTR)
      continue;
    if (put <= 0)
      break;
    done += (size_t)put;
  }
  return !close(fd) && done == n && !rename(fresh, path);
}
bool cached_program(const Program *p, const Plan *plan, const Loaded *l,
                    char out[4096], bool *reused, BuildInfo *info, Error *e) {
  char key[65], sum[4096], digest[65];
  *reused = false;
  Backend actual = BACKEND_C;
  bool fallback = false;
  if (!resolve_backend(p, plan, &actual, &fallback, e))
    return false;
  if (actual != BACKEND_WASM && !plan->files &&
      (uses_effect(p, EFFECT_READ_FILE) ||
       uses_effect(p, EFFECT_CREATE_FILE))) {
    *e = (Error){16, {0, 0}, "program needs permission for files", 0};
    return false;
  }
  if (actual != BACKEND_WASM && !plan->net && uses_network(p)) {
    *e = (Error){17, {0, 0}, "program needs permission for the network", 0};
    return false;
  }
  *e = (Error){20, {0, 0}, "the directory build cannot be used", 0};
  if (!own_build() || !key_of(p, plan, actual, fallback, l, key))
    return false;
  snprintf(out, 4096, "build/cache/%s", key);
  snprintf(sum, sizeof sum, "build/cache/%s.sum", key);
  /* A file that is not what was made is made again. */
  size_t n = 0, size = 0;
  unsigned char *said = whole_file(sum, &n);
  *reused = said && n == 64 && digest_file(out, digest, &size) &&
            !memcmp(said, digest, 64) && verify_artifact(out, actual, NULL);
  free(said);
  if (*reused) {
    fill_info(p, plan, actual, fallback, info);
    if (info) {
      memcpy(info->sha256, digest, 65);
      info->bytes = size;
      info->reused = true;
    }
    return true;
  }
  unlink(sum);
  unlink(out);
  BuildInfo local;
  if (!make_program(p, plan, l->source, out, &local, e))
    return false;
  if (write_text(sum, local.sha256, 64)) {
    local.reused = false;
    if (info)
      *info = local;
    return true;
  }
  *e = (Error){20, {0, 0}, "the directory build cannot be used", 0};
  return false;
}
bool deliver(const char *cached, const char *kind, const char *name,
             const BuildInfo *info, char out[4096]) {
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
  const mode_t mode = !strcmp(kind, "wasm") ? 0666 : 0777;
  int fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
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
  if (info && info->sha256[0]) {
    char got[65];
    size_t got_n = 0;
    if (!digest_file(out, got, &got_n) || got_n != info->bytes ||
        strcmp(got, info->sha256) != 0) {
      unlink(out);
      return false;
    }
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
