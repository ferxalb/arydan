#include "erydan/ery.h"
#include <inttypes.h>
#include <string.h>
#include <sys/stat.h>
#ifdef HOST_CC
bool native(const Program *, const char *);
#endif
static int report(Error e) {
  printf("{\"code\":\"E%03u\",\"kind\":\"diagnostic\",\"message\":\"%s\","
         "\"ok\":false,\"repairs\":[],\"span\":{\"end\":%u,\"start\":%u},"
         "\"version\":1}\n",
         e.code, e.message, e.at.end, e.at.start);
  return e.code == 10 || e.code == 12 ? 2 : 1;
}
static int execute(const Program *p, const char *cmd, const char *out) {
  if (out) {
#ifdef HOST_CC
    if (native(p, out))
      return 0;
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
    puts("erydan 0.2.0");
    return 0;
  }
  bool build = argc == 7 && !strcmp(argv[1], "build") &&
               !strcmp(argv[3], "--backend") && !strcmp(argv[4], "c") &&
               !strcmp(argv[5], "--out");
  if (!build && !(argc == 4 && !strcmp(argv[3], "--json") &&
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
  int status = execute(p, argv[1], build ? argv[6] : NULL);
  release(p);
  return status;
}
