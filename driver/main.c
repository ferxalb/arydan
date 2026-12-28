#include "command.h"
#include "identity.h"
#include "inspect.h"
#include "act.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef MODULE_HOST
#include "modules.h"
#endif
#ifdef HOST_CC
#include "develop.h"
#endif
/* Takes `--edition NAME` out of a command line, before the words of the
   application. 0 is Classic, 1 the 2026 edition and 2 what the source looks
   like. False if the name is no edition. */
static bool take_edition(int *argc, char **argv, unsigned *how) {
  static const char *const names[] = {"classic", "2026", "auto"};
  for (int k = 3; k < *argc && strcmp(argv[k], "--") != 0; k++) {
    if (strcmp(argv[k], "--edition") != 0)
      continue;
    for (*how = 0; k + 1 < *argc && *how < 3; ++*how)
      if (!strcmp(argv[k + 1], names[*how])) {
        for (int j = k; j + 2 <= *argc; j++)
          argv[j] = argv[j + 2];
        *argc -= 2;
        return true;
      }
    return false;
  }
  return true;
}
/* The library follows the sources of a program, as errors and modules may name
   it. Every table of sources has room for it after the most modules. */
static void with_library(Source *sources, unsigned count) {
  for (unsigned k = 0; k < STANDARD_MODULES; k++)
    sources[count + k] = *standard_source(k);
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--version")) {
    printf("erydan %s\n", erydan_version);
    return 0;
  }
  Request how;
  unsigned edition = 0;
#ifdef HOST_CC
  int status_;
  if (develop(argc, argv, &status_))
    return status_;
#endif
  if (!take_edition(&argc, argv, &edition) || !read_command(argc, argv, &how))
    return report((Error){12, {0, 0}, "invalid command or options", 0}, NULL);
  Error e = {10, {0, 0}, "cannot read file", 0};
  struct stat st;
  if (stat(argv[2], &st) != 0)
    return report(e, NULL);
#ifdef _WIN32
  if ((st.st_mode & _S_IFMT) != _S_IFREG)
    return report(e, NULL);
#else
  if (!S_ISREG(st.st_mode))
    return report(e, NULL);
#endif
  FILE *in = fopen(argv[2], "rb");
  if (!in)
    return report(e, NULL);
  unsigned char buf[BYTES + 1];
  size_t n = fread(buf, 1, sizeof buf, in);
  int bad = ferror(in);
  if (fclose(in) || bad)
    return report(e, NULL);
  /* A file that imports nothing is compiled as it is. One whose head cannot be
     read is too, and the compiler reports why. */
  Source one[1 + STANDARD_MODULES] = {{.text = buf, .bytes = n}};
  with_library(one, 1);
  Span at[MODULES];
  unsigned count;
  Error head;
  const unsigned char written = (unsigned char)(
      edition == 2 ? detect_edition(buf, n) : (Edition)edition);
  if (!imports_as((Edition)written, buf, n, at, &count, &head) || !count) {
    Program *p = compile_as(one, 1, &(Dialect){&written, 0}, &e);
    if (!p)
      return report(e, one);
    int status = execute(p, argv[1], &how, one);
    release(p);
    return status;
  }
#ifdef MODULE_HOST
  Loaded *l = calloc(1, sizeof *l);
  unsigned char *root = malloc(n);
  if (!l || !root) {
    free(l);
    free(root);
    return report((Error){4, {0, 0}, "allocation failed", 0}, NULL);
  }
  memcpy(root, buf, n);
  l->source[0] = (Source){.text = root, .bytes = n};
  l->count = 1;
  l->choose = edition == 0 ? ALL_CLASSIC : edition == 1 ? ALL_2026 : BY_CONTENT;
  int status;
  Program *p = NULL;
  if (load_modules(l, argv[2], &e)) {
    with_library(l->source, l->count);
    p = compile_as(l->source, l->count, &(Dialect){l->edition, 0}, &e);
  }
  if (p) {
    status = execute(p, argv[1], &how, l->source);
    release(p);
  } else
    status = report(e, l->source);
  unload(l);
  free(l);
  return status;
#else
  return report(
      (Error){14, at[0], "module loading unsupported on this host", 0}, one);
#endif
}
