#include "inspect.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef MODULE_HOST
#include "modules.h"
#endif
#ifdef HOST_CC
#include "build.h"
#endif
#ifdef HOST_LD
#include "sha256.h"
#endif
typedef struct {
  const char *out;    /* NULL unless building */
  char *level;        /* the optimization flag given to the C compiler */
  bool record;        /* print the build record */
  bool direct;        /* machine code instead of C */
  const char *target; /* its name, as given */
} Build;
/* Options after the output of a build, each at most once. Only the C compiler
   has levels. */
static bool options(int argc, char **argv, Build *b) {
  bool chosen = false;
  for (int k = b->direct ? 9 : 7; k < argc; k++) {
    if (!strcmp(argv[k], "--json") && !b->record)
      b->record = true;
    else if (!strcmp(argv[k], "--opt") && !b->direct && !chosen &&
             k + 1 < argc) {
      chosen = true;
      ++k;
      if (!strcmp(argv[k], "0"))
        b->level = "-O0";
      else if (strcmp(argv[k], "2"))
        return false;
    } else
      return false;
  }
  return true;
}
/* Machine code, linked for this host. Nothing exists at the output unless every
   step and check succeeded. */
static int build_direct(const Program *p, const Build *b,
                        const Source *sources) {
  Error e = {503, {0, 0}, "native target is unknown", 0};
  const Target *t = find_target(b->target);
  Object o;
  if (!t || !emit_native(p, t, &o, &e))
    return report(e, sources);
#ifdef HOST_LD
  Linked linked = link_native(&o, b->out);
  if (linked == LINK_DONE && b->record) {
    char digest[65];
    sha256_hex(o.bytes, o.size, digest);
    printf(
        "{\"backend\":\"native\",\"kind\":\"build\",\"object\":{\"bytes\":%zu,"
        "\"sha256\":\"%s\"},\"ok\":true,\"target\":\"%s\",\"version\":2}\n",
        o.size, digest, t->name);
  }
  free_object(&o);
  if (linked == LINK_DONE)
    return 0;
  if (linked == LINK_REFUSED)
    e = (Error){505, {0, 0}, "linked program failed its independent check", 0};
  else
    e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
#else
  free_object(&o);
  e = (Error){503, {0, 0}, "no linker for this native target on this host", 0};
#endif
  return report(e, sources);
}
static int execute(const Program *p, const char *cmd, const Build *b,
                   const Source *sources, unsigned version) {
  if (b->out && b->direct)
    return build_direct(p, b, sources);
  if (b->out) {
#ifdef HOST_CC
    if (native(p, b->out, b->level)) {
      if (b->record)
        printf("{\"backend\":\"c\",\"flags\":[\"-std=c17\",\"%s\"],\"kind\":"
               "\"build\",\"ok\":true,\"version\":1}\n",
               b->level);
      return 0;
    }
    return report(
        (Error){501, {0, 0}, "native build failed or destination exists", 0},
        sources);
#else
    return report(
        (Error){502, {0, 0}, "native driver unsupported on this host", 0},
        sources);
#endif
  }
  if (!strcmp(cmd, "run")) {
    Error e;
    uint64_t value;
    if (!evaluate(p, &value, &e))
      return report(e, sources);
    printf("{\"backend\":\"interpreter\",\"kind\":\"run\",\"ok\":true,"
           "\"value\":\"%" PRIu64 "\",\"version\":1}\n",
           value);
  } else if (!strcmp(cmd, "inspect") && version > 1) {
    return inspect(p, sources, version);
  } else if (!strcmp(cmd, "inspect")) {
    Span s = entry(p);
    printf("{\"effects\":[],\"kind\":\"inspect\",\"ok\":true,\"returns\":"
           "\"u64\",\"span\":{\"end\":%u,\"start\":%u},\"symbol\":\"root::"
           "main\",\"terms\":%u,\"version\":1}\n",
           s.end, s.start, terms(p));
  } else
    puts("{\"kind\":\"check\",\"ok\":true,\"version\":1}");
  return 0;
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--version")) {
    puts("erydan 0.8.1");
    return 0;
  }
  Build how = {.level = "-O2"};
  how.direct = argc >= 5 && !strcmp(argv[4], "native");
  bool build =
      argc >= 7 && !strcmp(argv[1], "build") && !strcmp(argv[3], "--backend") &&
      (how.direct ? argc >= 9 && !strcmp(argv[5], "--target") &&
                        !strcmp(argv[7], "--out")
                  : !strcmp(argv[4], "c") && !strcmp(argv[5], "--out")) &&
      options(argc, argv, &how);
  /* Inspection stays at version 1 unless a caller asks for a later one. */
  bool detailed = argc == 6 && !strcmp(argv[1], "inspect") &&
                  !strcmp(argv[3], "--json") && !strcmp(argv[4], "--schema") &&
                  strlen(argv[5]) == 1 && strchr("2345", argv[5][0]);
  if (!build && !detailed &&
      !(argc == 4 && !strcmp(argv[3], "--json") &&
        (!strcmp(argv[1], "check") || !strcmp(argv[1], "inspect") ||
         !strcmp(argv[1], "run"))))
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
  if (build) {
    how.out = argv[how.direct ? 8 : 6];
    how.target = argv[6];
  }
  unsigned version = detailed ? (unsigned)(argv[5][0] - '0') : 1;
  /* A file that imports nothing is compiled as it is. One whose head cannot be
     read is too, and the compiler reports why. */
  Source one = {.text = buf, .bytes = n};
  Span at[MODULES];
  unsigned count;
  Error head;
  if (!imports(buf, n, at, &count, &head) || !count) {
    Program *p = compile(buf, n, &e);
    if (!p)
      return report(e, &one);
    int status = execute(p, argv[1], &how, &one, version);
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
  int status;
  Program *p = NULL;
  if (load_modules(l, argv[2], &e))
    p = compile_modules(l->source, l->count, &e);
  if (p) {
    status = execute(p, argv[1], &how, l->source, version);
    release(p);
  } else
    status = report(e, l->source);
  unload(l);
  free(l);
  return status;
#else
  return report(
      (Error){14, at[0], "module loading unsupported on this host", 0}, &one);
#endif
}
