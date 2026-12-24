#include "erydan/ery.h"
#include <inttypes.h>
#include <string.h>
#include <sys/stat.h>
#ifdef HOST_CC
bool native(const Program *, const char *, char *level);
#endif
static int report(Error e) {
  printf("{\"code\":\"E%03u\",\"kind\":\"diagnostic\",\"message\":\"%s\","
         "\"ok\":false,\"repairs\":[],\"span\":{\"end\":%u,\"start\":%u},"
         "\"version\":1}\n",
         e.code, e.message, e.at.end, e.at.start);
  return e.code == 10 || e.code == 12 || e.code == 13 ? 2 : 1;
}
static void span(Span s) {
  printf("\"span\":{\"end\":%u,\"start\":%u}", s.end, s.start);
}
/* An identifier, which is ASCII letters, digits and underscores. */
static void spell(const unsigned char *source, Span s) {
  fwrite(source + s.start, 1, s.end - s.start, stdout);
}
static void type(const unsigned char *source, TypeName t) {
  printf("\"type\":\"");
  if (t.builtin)
    fputs(t.builtin, stdout);
  else
    spell(source, t.declared);
  fputs(t.slice ? "[]\"" : "\"", stdout);
}
static const char *truth(bool b) { return b ? "true" : "false"; }
/* The first inspection version after 1 that can state a signature. Version 2
   has no owned buffer and no function without a result, and version 3 no struct
   that owns something. */
static unsigned needed(const Signature *f) {
  bool buffer = f->returns.slice,
       nothing = f->returns.builtin && f->returns.builtin[0] == '(',
       record = f->returns.owned && !f->returns.slice;
  for (unsigned x = 0; x < f->arity; x++) {
    const TypeName *t = &f->parameters[x].type;
    buffer |= t->owned && t->slice;
    record |= t->owned && !t->slice;
  }
  return record ? 4 : buffer || nothing ? 3 : 2;
}
/* Inspection versions from 2 on: every signature as resolved, in source order.
 */
static int signatures(const Program *p, const unsigned char *source,
                      unsigned version) {
  static const char *const access[] = {[ACCESS_COPY] = "copy",
                                       [ACCESS_SHARED] = "shared",
                                       [ACCESS_EXCLUSIVE] = "exclusive",
                                       [ACCESS_MOVE] = "move"};
  for (unsigned k = 0; version < 4 && k < functions(p); k++) {
    Signature f = signature(p, k);
    unsigned least = needed(&f);
    if (least > version)
      return report((Error){13, f.name,
                            least == 3
                                ? "signature needs inspection version 3"
                                : "signature needs inspection version 4"});
  }
  printf("{\"effects\":[],\"entry\":\"root::main\",\"functions\":[");
  for (unsigned k = 0; k < functions(p); k++) {
    Signature f = signature(p, k);
    printf("%s{\"parameters\":[", k ? "," : "");
    for (unsigned x = 0; x < f.arity; x++) {
      const Parameter *a = &f.parameters[x];
      printf("%s{\"access\":\"%s\",\"inferred\":%s,\"name\":\"", x ? "," : "",
             access[a->access], truth(a->inferred));
      spell(source, a->name);
      printf("\",");
      span(a->name);
      putchar(',');
      type(source, a->type);
      putchar('}');
    }
    printf("],\"returns\":{\"inferred\":%s,", truth(f.returns_inferred));
    if (version > 3)
      printf("\"owned\":%s,", truth(f.returns.owned));
    type(source, f.returns);
    printf("},");
    span(f.name);
    printf(",\"symbol\":\"root::");
    spell(source, f.name);
    printf("\"}");
  }
  printf("],\"kind\":\"inspect\",\"ok\":true,\"terms\":%u,\"version\":%u}\n",
         terms(p), version);
  return 0;
}
typedef struct {
  const char *out; /* NULL unless building */
  char *level;     /* the optimization flag given to the C compiler */
  bool record;     /* print the build record */
} Build;
/* Options after `build FILE --backend c --out PATH`, each at most once. */
static bool options(int argc, char **argv, Build *b) {
  bool chosen = false;
  for (int k = 7; k < argc; k++) {
    if (!strcmp(argv[k], "--json") && !b->record)
      b->record = true;
    else if (!strcmp(argv[k], "--opt") && !chosen && k + 1 < argc) {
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
static int execute(const Program *p, const char *cmd, const Build *b,
                   const unsigned char *source, unsigned version) {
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
        (Error){501, {0, 0}, "native build failed or destination exists"});
#else
    return report(
        (Error){502, {0, 0}, "native driver unsupported on this host"});
#endif
  }
  if (!strcmp(cmd, "run")) {
    Error e;
    uint64_t value;
    if (!evaluate(p, &value, &e))
      return report(e);
    printf("{\"backend\":\"interpreter\",\"kind\":\"run\",\"ok\":true,"
           "\"value\":\"%" PRIu64 "\",\"version\":1}\n",
           value);
  } else if (!strcmp(cmd, "inspect") && version > 1) {
    return signatures(p, source, version);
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
    puts("erydan 0.5.0");
    return 0;
  }
  Build how = {.level = "-O2"};
  bool build = argc >= 7 && !strcmp(argv[1], "build") &&
               !strcmp(argv[3], "--backend") && !strcmp(argv[4], "c") &&
               !strcmp(argv[5], "--out") && options(argc, argv, &how);
  /* Inspection stays at version 1 unless a caller asks for a later one. */
  bool detailed = argc == 6 && !strcmp(argv[1], "inspect") &&
                  !strcmp(argv[3], "--json") && !strcmp(argv[4], "--schema") &&
                  strlen(argv[5]) == 1 && strchr("234", argv[5][0]);
  if (!build && !detailed &&
      !(argc == 4 && !strcmp(argv[3], "--json") &&
        (!strcmp(argv[1], "check") || !strcmp(argv[1], "inspect") ||
         !strcmp(argv[1], "run"))))
    return report((Error){12, {0, 0}, "invalid command or options"});
  Error e = {10, {0, 0}, "cannot read file"};
  struct stat st;
  if (stat(argv[2], &st) != 0)
    return report(e);
#ifdef _WIN32
  if ((st.st_mode & _S_IFMT) != _S_IFREG)
    return report(e);
#else
  if (!S_ISREG(st.st_mode))
    return report(e);
#endif
  FILE *in = fopen(argv[2], "rb");
  if (!in)
    return report(e);
  unsigned char buf[BYTES + 1];
  size_t n = fread(buf, 1, sizeof buf, in);
  int bad = ferror(in);
  if (fclose(in) || bad)
    return report(e);
  Program *p = compile(buf, n, &e);
  if (!p)
    return report(e);
  if (build)
    how.out = argv[6];
  int status = execute(p, argv[1], &how, buf,
                       detailed ? (unsigned)(argv[5][0] - '0') : 1);
  release(p);
  return status;
}
