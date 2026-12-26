#include "inspect.h"
#include "sha256.h"
#include <stdio.h>
#include <string.h>
/* Names in output are identifiers, which are ASCII letters, digits and
   underscores, so none needs escaping. */
static const char *module_name(const Program *p, const Source *sources,
                               unsigned m) {
  unsigned k = module_source(p, m);
  return k ? sources[k].name : "root";
}
/* A module of the library, whose name is no identifier. */
static bool of_library(const char *name) { return !strncmp(name, "std::", 5); }
int report(Error e, const Source *sources) {
  printf("{\"code\":\"E%03u\",\"kind\":\"diagnostic\",\"message\":\"%s\",",
         e.code, e.message);
  /* Version 2 only says which module, so that one file reports as before, and
     version 3 that it is one of the library. */
  if (e.source)
    printf("\"module\":\"%s\",", sources[e.source].name);
  printf("\"ok\":false,\"repairs\":[],\"span\":{\"end\":%u,\"start\":%u},"
         "\"version\":%u}\n",
         e.at.end, e.at.start,
         !e.source                            ? 1u
         : of_library(sources[e.source].name) ? 3u
                                              : 2u);
  return e.code == 10 || e.code == 12 || e.code == 13 || e.code == 15 ||
                 e.code == 16 || e.code == 17
             ? 2
             : 1;
}
static void span(Span s) {
  printf("\"span\":{\"end\":%u,\"start\":%u}", s.end, s.start);
}
static void spell(const unsigned char *source, Span s) {
  fwrite(source + s.start, 1, s.end - s.start, stdout);
}
typedef struct {
  const Program *p;
  const Source *sources;
  unsigned version;
} Output;
/* A declared type is spelled from the module that declares it, which version 5
   names with it. */
static void type(const Output *o, TypeName t) {
  printf("\"type\":\"");
  if (t.builtin)
    fputs(t.builtin, stdout);
  else {
    if (o->version > 4)
      printf("%s::", module_name(o->p, o->sources, t.module));
    spell(o->sources[module_source(o->p, t.module)].text, t.declared);
  }
  fputs(t.slice ? "[]\"" : "\"", stdout);
}
static const char *truth(bool b) { return b ? "true" : "false"; }
/* The first inspection version after 1 that can state a signature. Version 2
   has no owned buffer and no function without a result, version 3 no struct
   that owns something, and version 4 one file without generics. */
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
/* A program that uses the network has an effect that no version before 8 can
   name, one that uses arguments or files one that none before 7 can, and any
   other with a module of the library a name that none before 6 can. */
unsigned least_version(const Program *p, const Source *sources) {
  if (uses_network(p))
    return 8;
  if (uses_effect(p, EFFECT_ARGUMENTS) || uses_effect(p, EFFECT_READ_FILE) ||
      uses_effect(p, EFFECT_CREATE_FILE))
    return 7;
  for (unsigned m = 0; m < modules(p); m++)
    if (of_library(module_name(p, sources, m)))
      return 6;
  return 1;
}
static int representable(const Output *o) {
  static const char *const message[] = {"signature needs inspection version 3",
                                        "signature needs inspection version 4",
                                        "program needs inspection version 5",
                                        "program needs inspection version 6",
                                        "program needs inspection version 7",
                                        "program needs inspection version 8"};
  const unsigned whole = least_version(o->p, o->sources);
  if (whole > o->version)
    return report((Error){13, entry(o->p), message[whole - 3], 0}, o->sources);
  for (unsigned k = 0; o->version < 6 && k < functions(o->p); k++) {
    Signature f = signature(o->p, k);
    unsigned least = f.specialized || modules(o->p) > 1 ? 5 : needed(&f);
    if (least > o->version)
      return report((Error){13, f.name, message[least - 3],
                            module_source(o->p, f.module)},
                    o->sources);
  }
  return 0;
}
static void function(const Output *o, const Signature *f) {
  static const char *const access[] = {[ACCESS_COPY] = "copy",
                                       [ACCESS_SHARED] = "shared",
                                       [ACCESS_EXCLUSIVE] = "exclusive",
                                       [ACCESS_MOVE] = "move"};
  const unsigned char *source = o->sources[module_source(o->p, f->module)].text;
  putchar('{');
  if (o->version > 4)
    printf("\"module\":%u,\"name\":\"%.*s\",", f->module,
           (int)(f->name.end - f->name.start),
           (const char *)source + f->name.start);
  printf("\"parameters\":[");
  for (unsigned x = 0; x < f->arity; x++) {
    const Parameter *a = &f->parameters[x];
    printf("%s{\"access\":\"%s\",\"inferred\":%s,\"name\":\"", x ? "," : "",
           access[a->access], truth(a->inferred));
    spell(source, a->name);
    printf("\",");
    span(a->name);
    putchar(',');
    type(o, a->type);
    putchar('}');
  }
  printf("],");
  if (o->version > 4)
    printf("\"public\":%s,", truth(f->public));
  printf("\"returns\":{\"inferred\":%s,", truth(f->returns_inferred));
  if (o->version > 3)
    printf("\"owned\":%s,", truth(f->returns.owned));
  type(o, f->returns);
  printf("},");
  span(f->name);
  if (o->version > 4)
    printf(",\"specialized\":%s", truth(f->specialized));
  printf(",\"symbol\":\"%s::", module_name(o->p, o->sources, f->module));
  spell(source, f->name);
  printf("\"}");
}
/* Modules in dependency order, each with the revision of the bytes that were
   compiled and the modules it imports. */
static void dependencies(const Output *o) {
  printf("\"modules\":[");
  for (unsigned m = 0; m < modules(o->p); m++) {
    const Source *s = &o->sources[module_source(o->p, m)];
    char revision[65];
    sha256_hex(s->text, s->bytes, revision);
    printf("%s{\"id\":%u,\"imports\":[", m ? "," : "", m);
    bool some = false;
    for (unsigned other = 0; other < m; other++)
      if (module_imports(o->p, m, other)) {
        printf("%s%u", some ? "," : "", other);
        some = true;
      }
    printf("],\"name\":\"%s\",\"revision\":\"sha256:%s\"}",
           module_name(o->p, o->sources, m), revision);
  }
  printf("],");
}
/* What main can reach, by name. */
static void effects(const Program *p) {
  const struct {
    const char *name;
    bool reached;
  } all[] = {{"arguments", reaches_effect(p, EFFECT_ARGUMENTS)},
             {"clock", reaches_effect(p, EFFECT_CLOCK)},
             {"connect", reaches_effect(p, EFFECT_CONNECT)},
             {"create_file", reaches_effect(p, EFFECT_CREATE_FILE)},
             {"listen", reaches_effect(p, EFFECT_LISTEN)},
             {"read_file", reaches_effect(p, EFFECT_READ_FILE)},
             {"stderr", reaches_stream(p, STREAM_ERR)},
             {"stdin", reaches_stream(p, STREAM_IN)},
             {"stdout", reaches_stream(p, STREAM_OUT)}};
  bool some = false;
  for (unsigned k = 0; k < sizeof all / sizeof *all; k++)
    if (all[k].reached) {
      printf("%s\"%s\"", some ? "," : "", all[k].name);
      some = true;
    }
}
int inspect(const Program *p, const Source *sources, unsigned version) {
  Output o = {p, sources, version};
  int status = representable(&o);
  if (status)
    return status;
  printf("{\"effects\":[");
  effects(p);
  printf("],\"entry\":\"root::main\",\"functions\":[");
  for (unsigned k = 0; k < functions(p); k++) {
    Signature f = signature(p, k);
    if (k)
      putchar(',');
    function(&o, &f);
  }
  printf("],\"kind\":\"inspect\",");
  if (version > 4)
    dependencies(&o);
  printf("\"ok\":true,\"terms\":%u,\"version\":%u}\n", terms(p), version);
  return 0;
}
