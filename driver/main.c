#include "inspect.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef MODULE_HOST
#include "files.h"
#include "modules.h"
#include "netx.h"
#include "network.h"
#include "streams.h"
#endif
#ifdef HOST_CC
#include "archive.h"
#include "build.h"
#include "sha256.h"
#endif
typedef struct {
  const char *out;    /* NULL unless building */
  char *level;        /* the optimization flag given to the C compiler */
  bool record;        /* print the build record */
  bool direct;        /* machine code instead of C */
  bool alone;         /* and no linker either */
  const char *target; /* its name, as given */
  Mode mode;
  bool files; /* the application may use files */
  bool net;   /* and the network */
  /* For a library, where its declarations go. Then `out` is an archive, or
     only the object in it. */
  const char *header;
  bool object;
  bool dynamic; /* `out` is a library that is loaded */
} Build;
/* What a command line asks for. */
typedef struct {
  Build build;
  unsigned version; /* of inspection */
  bool application; /* run with the standard streams of this process */
  bool files;       /* and with the files of its working directory */
  bool net;         /* and with the network of this host */
  char **arguments; /* those of the application */
  int count;
} Request;
/* --allow-files or --allow-net, each at most once. */
static bool permission(const char *word, bool *files, bool *net) {
  bool *which = !strcmp(word, "--allow-files") ? files
                : !strcmp(word, "--allow-net") ? net
                                               : NULL;
  if (!which || *which)
    return false;
  return *which = true;
}
/* Options after the output of a build, each at most once. Only the C compiler
   has levels. */
static bool options(int argc, char **argv, int k, Build *b) {
  bool chosen = false;
  for (; k < argc; k++) {
    if (!strcmp(argv[k], "--json") && !b->record)
      b->record = true;
    else if (!strcmp(argv[k], "--no-linker") && b->direct && !b->alone)
      b->alone = true;
    else if (!strcmp(argv[k], "--app") && b->mode == MODE_RESULT)
      b->mode = MODE_APPLICATION;
    else if (permission(argv[k], &b->files, &b->net))
      continue;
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
  return (!b->files && !b->net) || b->mode == MODE_APPLICATION;
}
/* --library, --object or --dynamic, --out and a path, --header and a path, and
   maybe --json. */
static bool library(int argc, char **argv, int k, Build *b) {
  if (argc < k + 5 || strcmp(argv[k + 1], "--out") ||
      strcmp(argv[k + 3], "--header"))
    return false;
  b->object = !strcmp(argv[k], "--object");
  b->dynamic = !strcmp(argv[k], "--dynamic");
  b->out = argv[k + 2];
  b->header = argv[k + 4];
  b->record = argc == k + 6 && !strcmp(argv[k + 5], "--json");
  return argc == k + 5 || b->record;
}
/* The target of the system that this driver was built for, whether there is a
   backend for it or not. A system that is none of these has no name, and asking
   for it says so. */
#if defined(__linux__)
#define HOST_SYSTEM "linux"
#elif defined(__APPLE__)
#define HOST_SYSTEM "macos"
#else
#define HOST_SYSTEM "other"
#endif
#if defined(__x86_64__)
#define HOST_NAME "x86_64-" HOST_SYSTEM
#elif defined(__aarch64__)
#define HOST_NAME "aarch64-" HOST_SYSTEM
#else
#define HOST_NAME "other-" HOST_SYSTEM
#endif
/* build <file>, then a backend in full, --native, which is machine code for
   x86_64-linux on every host, or --host, which is that for the host itself.
   Then the output and the options. --app may stand before the output too, and
   permissions after it. */
static bool build(int argc, char **argv, Build *b) {
  int k = 5;
  if (argc < 4)
    return false;
  if (!strcmp(argv[3], "--native") || !strcmp(argv[3], "--host")) {
    b->direct = true;
    b->target = !strcmp(argv[3], "--host") ? HOST_NAME : "x86_64-linux";
    k = 4;
  } else if (argc < 5 || strcmp(argv[3], "--backend"))
    return false;
  else if (!strcmp(argv[4], "native")) {
    if (argc < 7 || strcmp(argv[5], "--target"))
      return false;
    b->direct = true;
    b->target = argv[6];
    k = 7;
  } else if (strcmp(argv[4], "c"))
    return false;
  if (argc > k && b->direct &&
      (!strcmp(argv[k], "--library") || !strcmp(argv[k], "--object") ||
       !strcmp(argv[k], "--dynamic")))
    return library(argc, argv, k, b);
  if (argc > k && !strcmp(argv[k], "--app")) {
    b->mode = MODE_APPLICATION;
    k++;
    while (argc > k && permission(argv[k], &b->files, &b->net))
      k++;
  }
  if (argc < k + 2 || strcmp(argv[k], "--out"))
    return false;
  b->out = argv[k + 1];
  return options(argc, argv, k + 2, b);
}
/* run <file> --app, then permissions, then `--` and whatever the program is
   given. */
static bool application_run(int argc, char **argv, Request *r) {
  int k = 4;
  r->application = true;
  while (k < argc && permission(argv[k], &r->files, &r->net))
    k++;
  if (k == argc)
    return true;
  r->arguments = argv + k + 1;
  r->count = argc - k - 1;
  return !strcmp(argv[k], "--");
}
static bool request(int argc, char **argv, Request *r) {
  *r = (Request){.build = {.level = "-O2"}, .version = 1};
  if (argc < 4)
    return false;
  if (!strcmp(argv[1], "build"))
    return build(argc, argv, &r->build);
  bool inspects = !strcmp(argv[1], "inspect"), runs = !strcmp(argv[1], "run");
  if (runs && !strcmp(argv[3], "--app"))
    return application_run(argc, argv, r);
  if (strcmp(argv[3], "--json"))
    return false;
  if (argc == 4)
    return inspects || runs || !strcmp(argv[1], "check");
  /* Inspection stays at version 1 unless a caller asks for a later one. */
  if (argc != 6 || !inspects || strcmp(argv[4], "--schema") ||
      strlen(argv[5]) != 1 || !strchr("2345678", argv[5][0]))
    return false;
  r->version = (unsigned)(argv[5][0] - '0');
  return true;
}
/* Version 3 of the record only says that the program is an application, and
   version 4 also that one was permitted files. Version 5 has every
   permission. */
static const char *application(const Build *b) {
  return b->mode == MODE_APPLICATION ? "\"mode\":\"application\"," : "";
}
static const char *permissions(const Build *b) {
  return b->files && b->net ? "\"permissions\":[\"files\",\"network\"],"
         : b->net           ? "\"permissions\":[\"network\"],"
         : b->files         ? "\"permissions\":[\"files\"],"
                            : "";
}
#ifdef HOST_CC
/* Version 8 is for every build for macOS, and says what was made. */
static void record_macos(const Build *b, const Object *o, const char *made,
                         const Target *t) {
  char digest[65];
  sha256_hex(o->bytes, o->size, digest);
  printf("{\"backend\":\"native\",");
  if (b->header) {
    const char *name;
    printf("\"exports\":[");
    for (size_t k = 0; (name = global_symbol(o, k)); k++)
      printf("%s\"%s\"", k ? "," : "", name);
    printf("],");
  }
  printf("\"kind\":\"build\",%s\"object\":{\"bytes\":%zu,\"sha256\":\"%s\"},"
         "\"ok\":true,\"output\":\"%s\",%s\"target\":\"%s\",\"version\":%d}\n",
         application(b), o->size, digest, made, permissions(b), t->name,
         b->dynamic ? 10 : t->isa == ISA_AARCH64 ? 9 : 8);
}
#endif
static unsigned record_version(const Build *b, unsigned otherwise) {
  return b->net                        ? 5
         : b->files                    ? 4
         : b->mode == MODE_APPLICATION ? 3
                                       : otherwise;
}
/* Machine code as a whole program, on any host that has files. */
static int build_alone(const Program *p, const Build *b,
                       const Source *sources) {
#ifdef HOST_CC
  Error e = {503, {0, 0}, "native target is unknown", 0};
  const Target *t = find_target(b->target);
  Object o, image;
  if (!t || !emit_program(p, t, b->mode, &o, &image, &e))
    return report(e, sources);
  const bool done = publish_program(&image, b->out);
  if (done && b->record) {
    char object[65], whole[65];
    sha256_hex(o.bytes, o.size, object);
    sha256_hex(image.bytes, image.size, whole);
    printf(
        "{\"backend\":\"native\",\"image\":{\"bytes\":%zu,\"sha256\":"
        "\"%s\"},\"kind\":\"build\",%s\"object\":{\"bytes\":%zu,"
        "\"sha256\":\"%s\"},\"ok\":true,%s\"target\":\"%s\",\"version\":7}\n",
        image.size, whole, application(b), o.size, object, permissions(b),
        t->name);
  }
  free_object(&o);
  free_object(&image);
  if (done)
    return 0;
  e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
#else
  (void)p, (void)b;
  Error e = {502, {0, 0}, "native driver unsupported on this host", 0};
#endif
  return report(e, sources);
}
/* Machine code, linked for this host. Nothing exists at the output unless every
   step and check succeeded. */
static int build_direct(const Program *p, const Build *b,
                        const Source *sources) {
  Error e = {503, {0, 0}, "native target is unknown", 0};
  const Target *t = find_target(b->target);
  Object o;
  if (!t || !emit_native_mode(p, t, b->mode, &o, &e))
    return report(e, sources);
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
  if (strcmp(t->name, HOST_TARGET)) {
    free_object(&o);
    e = (Error){
        503, {0, 0}, "no linker for this native target on this host", 0};
    return report(e, sources);
  }
  Linked linked = link_native(&o, b->out, uses_netx(p));
  if (linked == LINK_DONE && b->record && t->system == OS_MACOS)
    record_macos(b, &o, "program", t);
  else if (linked == LINK_DONE && b->record) {
    char digest[65];
    sha256_hex(o.bytes, o.size, digest);
    printf("{\"backend\":\"native\",\"kind\":\"build\",%s\"object\":{"
           "\"bytes\":%zu,\"sha256\":\"%s\"},\"ok\":true,%s\"target\":\"%s\","
           "\"version\":%u}\n",
           application(b), o.size, digest, permissions(b), t->name,
           record_version(b, 2));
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
#ifdef HOST_CC
/* A library that is loaded needs the linker of macOS, and is published only if
   it is the object. */
static int build_shared(const Program *p, const Build *b, const Target *t,
                        Object *o, const Source *sources) {
  Error e = {503, {0, 0}, "no linker for this native target on this host", 0};
#ifdef HOST_MACOS_TOOLCHAIN
  if (!strcmp(t->name, HOST_TARGET)) {
    unsigned char *image = NULL;
    size_t n = 0;
    const Linked linked = link_shared(o, b->out, &image, &n);
    const bool done =
        linked == LINK_DONE &&
        publish_library(p, sources, image, n, b->out, b->header);
    free(image);
    if (done && b->record)
      record_macos(b, o, "dynamic", t);
    free_object(o);
    if (done)
      return 0;
    e = linked == LINK_REFUSED
            ? (Error){505, {0, 0}, "linked program failed its independent check",
                      0}
            : (Error){501, {0, 0}, "native build failed or destination exists",
                      0};
    return report(e, sources);
  }
#else
  (void)p, (void)b, (void)t;
#endif
  free_object(o);
  return report(e, sources);
}
#endif
/* A library for C. No linker has a part in it, so any host can make one. */
static int build_library(const Program *p, const Build *b,
                         const Source *sources) {
#ifdef HOST_CC
  Error e = {503, {0, 0}, "native target is unknown", 0};
  const Target *t = find_target(b->target);
  Object o;
  if (!t || !emit_library(p, t, sources, &o, &e))
    return report(e, sources);
  if (b->dynamic)
    return build_shared(p, b, t, &o, sources);
  size_t n = o.size;
  unsigned char *made = b->object ? o.bytes : archive(&o, &n);
  const bool done =
      made && publish_library(p, sources, made, n, b->out, b->header);
  if (made != o.bytes)
    free(made);
  if (done && b->record && t->system == OS_MACOS)
    record_macos(b, &o, b->object ? "object" : "archive", t);
  else if (done && b->record) {
    char digest[65];
    sha256_hex(o.bytes, o.size, digest);
    printf("{\"backend\":\"native\",\"exports\":[");
    const char *name;
    for (size_t k = 0; (name = global_symbol(&o, k)); k++)
      printf("%s\"%s\"", k ? "," : "", name);
    printf("],\"kind\":\"build\",\"object\":{\"bytes\":%zu,\"sha256\":\"%s\"},"
           "\"ok\":true,\"output\":\"%s\",\"target\":\"%s\",\"version\":6}\n",
           o.size, digest, b->object ? "object" : "archive", t->name);
  }
  free_object(&o);
  if (done)
    return 0;
  e = (Error){501, {0, 0}, "native build failed or destination exists", 0};
#else
  (void)p, (void)b;
  Error e = {502, {0, 0}, "native driver unsupported on this host", 0};
#endif
  return report(e, sources);
}
static int execute(const Program *p, const char *cmd, const Request *r,
                   const Source *sources) {
  const Build *b = &r->build;
  if (b->header)
    return build_library(p, b, sources);
  if (b->out && !b->files &&
      (uses_effect(p, EFFECT_READ_FILE) || uses_effect(p, EFFECT_CREATE_FILE)))
    return report((Error){16, {0, 0}, "program needs permission for files", 0},
                  sources);
  if (b->out && !b->net && uses_network(p))
    return report(
        (Error){17, {0, 0}, "program needs permission for the network", 0},
        sources);
  if (b->out && b->direct)
    return b->alone ? build_alone(p, b, sources) : build_direct(p, b, sources);
  if (b->out) {
#ifdef HOST_CC
    if (native(p, b->mode, b->out, b->level)) {
      if (b->record)
        printf("{\"backend\":\"c\",\"flags\":[\"-std=c17\",\"%s\"],\"kind\":"
               "\"build\",%s\"ok\":true,%s\"version\":%u}\n",
               b->level, application(b), permissions(b), record_version(b, 1));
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
  if (r->application)
#ifdef MODULE_HOST
    return run_application(p, r->files ? &working_directory : NULL,
                           r->net ? &host_network_access : NULL,
                           r->net ? &host_netx_access : NULL, r->arguments,
                           (unsigned)r->count, sources);
#else
    return report(
        (Error){502, {0, 0}, "native driver unsupported on this host", 0},
        sources);
#endif
  if (!strcmp(cmd, "run")) {
    Error e;
    uint64_t value;
    if (!evaluate(p, &value, &e))
      return report(e, sources);
    printf("{\"backend\":\"interpreter\",\"kind\":\"run\",\"ok\":true,"
           "\"value\":\"%" PRIu64 "\",\"version\":1}\n",
           value);
  } else if (!strcmp(cmd, "inspect") &&
             (r->version > 1 || least_version(p, sources) > 1)) {
    return inspect(p, sources, r->version);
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
/* The library follows the sources of a program, as errors and modules may name
   it. Every table of sources has room for it after the most modules. */
static void with_library(Source *sources, unsigned count) {
  for (unsigned k = 0; k < STANDARD_MODULES; k++)
    sources[count + k] = *standard_source(k);
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--version")) {
    puts("erydan 0.15.1");
    return 0;
  }
  Request how;
  if (!request(argc, argv, &how))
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
  if (!imports(buf, n, at, &count, &head) || !count) {
    Program *p = compile(buf, n, &e);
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
  int status;
  Program *p = NULL;
  if (load_modules(l, argv[2], &e)) {
    with_library(l->source, l->count);
    p = compile_modules(l->source, l->count, &e);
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
