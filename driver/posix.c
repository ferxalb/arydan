#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "build.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <stdint.h>
#endif
#include <limits.h>
#include <stdio.h>
/* The driver test builds with a short deadline and a stand-in for each tool. */
#ifndef TOOL_DEADLINE_MS
#define TOOL_DEADLINE_MS 30000
#endif
static long long milliseconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
/* Waits for a tool until the deadline. The child and its descendants hold
   the write end of a pipe, so the last of them to exit wakes poll at once. A
   descendant that stays behind cannot delay the result: the child is checked at
   least every 10 ms. After end of file, or without a pipe, the checks back off
   from 50 us to 10 ms. */
static bool await(pid_t child, int wake) {
  long long deadline = milliseconds() + TOOL_DEADLINE_MS;
  long pause = 50000;
  do {
    int status;
    pid_t r = waitpid(child, &status, WNOHANG);
    if (r == child) {
      if (wake >= 0)
        close(wake);
      return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    if (r < 0 && errno != EINTR)
      break;
    struct pollfd ready = {wake, POLLIN, 0};
    if (wake >= 0) {
      char unused[64];
      if (poll(&ready, 1, 10) > 0 && read(wake, unused, sizeof unused) <= 0) {
        close(wake);
        wake = -1;
      }
    } else {
      nanosleep(&(struct timespec){0, pause}, NULL);
      pause = pause < 5000000 ? pause * 2 : 10000000;
    }
  } while (milliseconds() < deadline);
  if (wake >= 0)
    close(wake);
  kill(-child, SIGKILL);
  kill(child, SIGKILL);
  while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
  }
  return false;
}
/* Starts a tool in the scratch directory with these arguments and no more. */
static bool tool(const char *dir, char **args) {
  /* Kept above the standard streams, so that nothing writes to it by
     accident. Without it the wait still works. */
  int ends[2], wake = -1, held = -1;
  if (!pipe(ends)) {
    wake = fcntl(ends[0], F_DUPFD_CLOEXEC, 3);
    held = fcntl(ends[1], F_DUPFD, 3);
    close(ends[0]);
    close(ends[1]);
  }
  pid_t child = fork();
  if (child < 0) {
    if (wake >= 0)
      close(wake);
    if (held >= 0)
      close(held);
    return false;
  }
  if (!child) {
    if (setpgid(0, 0) || chdir(dir))
      _exit(126);
    char *env[] = {"PATH=/usr/bin:/bin", "LC_ALL=C", "TMPDIR=.", NULL};
    execve(args[0], args, env);
    _exit(127);
  }
  if (held >= 0)
    close(held);
  else if (wake >= 0) {
    close(wake);
    wake = -1;
  }
  return await(child, wake);
}
/* A private directory beside the output, on the same file system so that a link
   can publish the result, and the files that a build makes in it. */
typedef struct {
  char dir[4096], unit[4120], program[4120], image[4120];
} Scratch;
static bool scratch_open(Scratch *s, const char *out, const char *unit) {
  const char *slash = strrchr(out, '/');
  size_t n = slash ? (size_t)(slash - out) + 1 : 0;
  if (n > sizeof s->dir - sizeof ".ery-XXXXXX")
    return false;
  memcpy(s->dir, out, n);
  strcpy(s->dir + n, ".ery-XXXXXX");
  if (!mkdtemp(s->dir))
    return false;
  snprintf(s->unit, sizeof s->unit, "%s/%s", s->dir, unit);
  snprintf(s->program, sizeof s->program, "%s/program", s->dir);
  snprintf(s->image, sizeof s->image, "%s/image", s->dir);
  return true;
}
static void scratch_close(const Scratch *s) {
  unlink(s->unit);
  unlink(s->program);
  unlink(s->image);
  rmdir(s->dir);
}
bool native(const Program *p, Mode mode, const char *out, char *level) {
  Scratch s;
  if (!scratch_open(&s, out, "unit.c"))
    return false;
  FILE *f = fopen(s.unit, "wx");
  bool ok = false;
  if (f) {
    ok = emit_c_mode(p, mode, f);
    if (fclose(f))
      ok = false;
    /* These are the flags the build record reports. */
    bool with_netx = uses_netx(p);
    char *args[16];
    int na = 0;
    args[na++] = HOST_CC;
    args[na++] = "-std=c17";
    args[na++] = level;
    args[na++] = "unit.c";
#if defined(__APPLE__)
    if (with_netx) {
      args[na++] = "-framework";
      args[na++] = "Security";
      args[na++] = "-framework";
      args[na++] = "CoreFoundation";
    }
#elif defined(HOST_TLS_OPENSSL)
    if (with_netx) {
      args[na++] = "-DERY_USE_OPENSSL";
      args[na++] = "-lssl";
      args[na++] = "-lcrypto";
    }
#else
    (void)with_netx;
#endif
    args[na++] = "-o";
    args[na++] = "program";
    args[na] = NULL;
    ok = ok && tool(s.dir, args) && link(s.program, out) == 0;
  }
  scratch_close(&s);
  return ok;
}
/* A new file with exactly these bytes. */
static bool save(const char *path, mode_t mode, const unsigned char *bytes,
                 size_t n) {
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
  if (fd < 0)
    return false;
  while (n) {
    ssize_t done = write(fd, bytes, n);
    if (done < 0 && errno == EINTR)
      continue;
    if (done <= 0)
      break;
    bytes += done;
    n -= (size_t)done;
  }
  return !close(fd) && !n;
}
bool publish_program(const Object *image, const char *out) {
  Scratch s;
  if (!scratch_open(&s, out, "unit"))
    return false;
  const bool ok =
      save(s.image, 0777, image->bytes, image->size) && link(s.image, out) == 0;
  scratch_close(&s);
  return ok;
}
bool publish_library(const Program *p, const Source *root,
                     const unsigned char *bytes, size_t n, const char *out,
                     const char *header) {
  Scratch s, h;
  if (!scratch_open(&s, out, "library"))
    return false;
  bool ok = scratch_open(&h, header, "header");
  if (ok) {
    Error e;
    FILE *f = fopen(h.unit, "wx");
    ok = f && emit_header(p, root, f, &e);
    if (f && fclose(f))
      ok = false;
    ok = ok && save(s.unit, 0666, bytes, n) && link(h.unit, header) == 0;
    if (ok && link(s.unit, out) != 0) {
      unlink(header); /* the one made here, as a link replaces nothing */
      ok = false;
    }
    scratch_close(&h);
  }
  scratch_close(&s);
  return ok;
}
#ifdef HOST_LD
/* A regular file of at most `most` bytes, or NULL. */
static unsigned char *load(const char *path, size_t most, size_t *n) {
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0)
    return NULL;
  struct stat st;
  unsigned char *bytes = NULL;
  size_t size = 0, have = 0;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 &&
      (uintmax_t)st.st_size <= most) {
    size = (size_t)st.st_size;
    bytes = malloc(size);
  }
  while (bytes && have < size) {
    ssize_t got = read(fd, bytes + have, size - have);
    if (got < 0 && errno == EINTR)
      continue;
    if (got <= 0)
      break;
    have += (size_t)got;
  }
  close(fd);
  if (have < size) {
    free(bytes);
    return NULL;
  }
  *n = size;
  return bytes;
}
#if defined(HOST_SDK) && defined(HOST_NETX)
/* The runtime of std::netx: beside the driver as it was built, or in
   ../lib/erydan from where it was installed. No path of a build tree is in the
   driver. */
static bool netx_runtime(char out[4096]) {
  char self[4096], real[PATH_MAX];
  uint32_t n = sizeof self;
  if (_NSGetExecutablePath(self, &n) || !realpath(self, real))
    return false;
  char *slash = strrchr(real, '/');
  if (!slash)
    return false;
  *slash = 0;
  static const char *const places[] = {"libery_netx.a",
                                       "../lib/erydan/libery_netx.a"};
  for (unsigned k = 0; k < 2; k++) {
    const int length = snprintf(out, 4096, "%s/%s", real, places[k]);
    if (length > 0 && length < 4096 && !access(out, R_OK))
      return true;
  }
  return false;
}
#endif
/* Links an object into a program for this host, which is static on Linux and
   has libSystem alone on macOS. The linker is not believed: its output
   is read back and compared with the object, and what is published is a copy of
   the bytes that passed. */
Linked link_native(const Object *o, const char *out, bool with_netx) {
  enum { HEADERS = 1 << 20 }; /* what a linker may add: headers and symbols */
  Scratch s;
  if (!scratch_open(&s, out, "unit.o"))
    return LINK_FAILED;
  Linked result = LINK_FAILED;
#ifdef HOST_SDK
  char *args_plain[] = {HOST_LD,
                        "-arch",
                        HOST_ARCH,
                        "-platform_version",
                        "macos",
                        "13.0",
                        "13.0",
                        "-syslibroot",
                        HOST_SDK,
                        "-lSystem",
                        "-e",
                        "_main",
                        "-fixup_chains",
                        "-no_exported_symbols",
                        "-no_function_starts",
                        "-no_data_in_code_info",
                        "-o",
                        "program",
                        "unit.o",
                        NULL};
#ifdef HOST_NETX
  char runtime[4096];
  if (with_netx && !netx_runtime(runtime)) {
    scratch_close(&s);
    return LINK_FAILED;
  }
  char *args_netx[] = {HOST_LD,
                       "-arch",
                       HOST_ARCH,
                       "-platform_version",
                       "macos",
                       "13.0",
                       "13.0",
                       "-syslibroot",
                       HOST_SDK,
                       "-lSystem",
                       "-framework",
                       "Security",
                       "-framework",
                       "CoreFoundation",
                       "-e",
                       "_main",
                       "-fixup_chains",
                       "-no_exported_symbols",
                       "-no_function_starts",
                       "-no_data_in_code_info",
                       "-o",
                       "program",
                       "unit.o",
                       runtime,
                       NULL};
  char **args = with_netx ? args_netx : args_plain;
#else
  (void)with_netx;
  char **args = args_plain;
#endif
#else
  (void)with_netx;
  char *args[] = {
      HOST_LD, "-m",          "elf_x86_64", "-static",       "-nostdlib",
      "-z",    "noexecstack", "-z",         "separate-code", "--build-id=none",
      "-e",    "_start",      "-o",         "program",       "unit.o",
      NULL};
#endif
  size_t n;
  unsigned char *image = NULL;
  if (save(s.unit, 0600, o->bytes, o->size) && tool(s.dir, args) &&
      (image = load(s.program, o->size + HEADERS, &n))) {
    if (!matches_object(o, image, n))
      result = LINK_REFUSED;
    else if (save(s.image, 0777, image, n) && link(s.image, out) == 0)
      result = LINK_DONE;
  }
  free(image);
  scratch_close(&s);
  return result;
}
/* The same for a library that is loaded: its name is found by the run path of
   whoever links it. */
Linked link_shared(const Object *o, const char *out, unsigned char **image,
                   size_t *size) {
  *image = NULL;
#ifdef HOST_SDK
  enum { HEADERS = 1 << 20, NAME = 512 };
  const char *slash = strrchr(out, '/');
  char install[NAME];
  const int length =
      snprintf(install, sizeof install, "@rpath/%s", slash ? slash + 1 : out);
  Scratch s;
  if (length < 0 || length >= NAME || !scratch_open(&s, out, "unit.o"))
    return LINK_FAILED;
  char *args[] = {HOST_LD,
                  "-dylib",
                  "-arch",
                  HOST_ARCH,
                  "-platform_version",
                  "macos",
                  "13.0",
                  "13.0",
                  "-syslibroot",
                  HOST_SDK,
                  "-lSystem",
                  "-install_name",
                  install,
                  "-fixup_chains",
                  "-no_function_starts",
                  "-no_data_in_code_info",
                  "-o",
                  "program",
                  "unit.o",
                  NULL};
  Linked result = LINK_FAILED;
  size_t n;
  if (save(s.unit, 0600, o->bytes, o->size) && tool(s.dir, args) &&
      (*image = load(s.program, o->size + HEADERS, &n))) {
    if (!matches_library(o, *image, n, install)) {
      result = LINK_REFUSED;
    } else {
      *size = n;
      result = LINK_DONE;
    }
  }
  if (result != LINK_DONE) {
    free(*image);
    *image = NULL;
  }
  scratch_close(&s);
  return result;
#else
  (void)o, (void)out, (void)size;
  return LINK_FAILED;
#endif
}
#endif
