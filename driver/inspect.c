/* The records are tooling/erydan/inspect.ery: which version can state what, and
   every byte that is printed. Here is what it takes from a program, one function
   or module at a time, so that no slice comes near the most elements that an
   entry takes. A function is a table of words and the text of its names:
     0 place in the list    4 span of its name, 2    10 result, a type of 5
     1 module               6 name, 2                15 parameters, 11 each:
     2 flags                8 name of its module, 2     0 access  1 inferred
     3 parameters                                       2 span, 2  4 name, 2
                                                        6 type of 5
   A type is its flags, its name, 2, and the name of its module, 2. A name is
   where it starts and ends in the text. Names
   are ASCII letters, digits, underscores and the :: of the library, and
   messages are fixed, so nothing needs escaping. */
#include "inspect.h"
#include "sha256.h"
#include <stdlib.h>
#include <string.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "inspect_part.h"
#include "part.h"
#define ASK(result, name, ...)                                                 \
  ran(ery_inspect_##name(__VA_ARGS__, &(result)))
#else
#include "inspect_part.c"
#define ASK(result, name, ...)                                                 \
  (result) = erydan_inspect_##name(__VA_ARGS__)
#endif
enum { USES_NETWORK = 1, USES_SYSTEM = 2 };
enum { IS_PUBLIC = 1, IS_SPECIALIZED = 2, RESULT_INFERRED = 4 };
enum { TYPE_SLICE = 1, TYPE_OWNED = 2, TYPE_DECLARED = 4 };
enum {
  HEAD = 10,
  TYPE = 5,
  PARAMETER = 6 + TYPE,
  WORDS = HEAD + TYPE + ARGS * PARAMETER,
  /* A function has at most 10 names out of files and 10 of modules. Its record
     has each once, but its own and that of its module twice. */
  ROOM = 1 << 20
};
static uint32_t words[WORDS];
static unsigned char text[ROOM], out[ROOM];
static size_t used;
static void print(uint64_t n) {
  if (n > sizeof out) /* what was appended last had no room */
    abort();
  fwrite(out, 1, (size_t)n, stdout);
}
static const char *module_name(const Program *p, const Source *sources,
                               unsigned m) {
  unsigned k = module_source(p, m);
  return k ? sources[k].name : "root";
}
static void name(uint32_t *to, const void *bytes, size_t n) {
  if (n > sizeof text - used)
    abort();
  memcpy(text + used, bytes, n);
  to[0] = (uint32_t)used;
  used += n;
  to[1] = (uint32_t)used;
}
static void spelled(uint32_t *to, const Source *s, Span at) {
  name(to, s->text + at.start, at.end - at.start);
}
static void named(uint32_t *to, const char *module) {
  name(to, module, strlen(module));
}
static void type(uint32_t *to, const Program *p, const Source *sources,
                 TypeName t) {
  to[0] = (t.slice ? TYPE_SLICE : 0u) | (t.owned ? TYPE_OWNED : 0u) |
          (t.builtin ? 0u : TYPE_DECLARED);
  if (t.builtin) {
    named(to + 1, t.builtin);
    to[3] = to[4] = 0;
  } else {
    /* A declared type is spelled from the module that declares it. */
    spelled(to + 1, &sources[module_source(p, t.module)], t.declared);
    named(to + 3, module_name(p, sources, t.module));
  }
}
/* Fills the table and gives how many words it has. */
static size_t describe(const Program *p, const Source *sources, unsigned k,
                       const Signature *f) {
  const Source *s = &sources[module_source(p, f->module)];
  used = 0;
  words[0] = k;
  words[1] = f->module;
  words[2] = (f->public ? IS_PUBLIC : 0u) |
             (f->specialized ? IS_SPECIALIZED : 0u) |
             (f->returns_inferred ? RESULT_INFERRED : 0u);
  words[3] = f->arity;
  words[4] = f->name.start;
  words[5] = f->name.end;
  spelled(words + 6, s, f->name);
  named(words + 8, module_name(p, sources, f->module));
  type(words + HEAD, p, sources, f->returns);
  uint32_t *w = words + HEAD + TYPE;
  for (unsigned x = 0; x < f->arity; x++, w += PARAMETER) {
    const Parameter *a = &f->parameters[x];
    w[0] = (uint32_t)a->access;
    w[1] = a->inferred;
    w[2] = a->name.start;
    w[3] = a->name.end;
    spelled(w + 4, s, a->name);
    type(w + 6, p, sources, a->type);
  }
  return (size_t)(w - words);
}
int report(Error e, const Source *sources) {
  const char *module = e.source ? sources[e.source].name : "";
  uint64_t n = 0, status = 1;
  ASK(n, diagnostic, e.code, e.at.start, e.at.end,
      (const unsigned char *)e.message, strlen(e.message),
      (const unsigned char *)module, strlen(module), out, sizeof out);
  print(n);
  ASK(status, status, e.code);
  return (int)status;
}
unsigned least_version(const Program *p, const Source *sources) {
  const uint64_t uses =
      (uses_network(p) ? USES_NETWORK : 0u) |
      (uses_effect(p, EFFECT_ARGUMENTS) || uses_effect(p, EFFECT_READ_FILE) ||
               uses_effect(p, EFFECT_CREATE_FILE)
           ? USES_SYSTEM
           : 0u);
  uint64_t least = 1;
  ASK(least, uses_version, uses);
  for (unsigned m = 0; m < modules(p); m++) {
    const char *called = module_name(p, sources, m);
    uint64_t needed = 1;
    ASK(needed, module_version, (const unsigned char *)called, strlen(called));
    if (needed > least)
      least = needed;
  }
  return (unsigned)least;
}
static int representable(const Program *p, const Source *sources,
                         unsigned version) {
  static const char *const message[] = {"signature needs inspection version 3",
                                        "signature needs inspection version 4",
                                        "program needs inspection version 5",
                                        "program needs inspection version 6",
                                        "program needs inspection version 7",
                                        "program needs inspection version 8"};
  const unsigned whole = least_version(p, sources);
  if (whole > version)
    return report((Error){13, entry(p), message[whole - 3], 0}, sources);
  for (unsigned k = 0; version > 1 && version < 5 && k < functions(p); k++) {
    const Signature f = signature(p, k);
    const size_t n = describe(p, sources, k, &f);
    uint64_t least = 0;
    ASK(least, function_version, words, n, text, used, modules(p));
    if (least > version)
      return report((Error){13, f.name, message[least - 3],
                            module_source(p, f.module)},
                    sources);
  }
  return 0;
}
/* What main can reach, a bit for each effect in the order of their names. */
static uint64_t reached(const Program *p) {
  const bool all[] = {
      reaches_effect(p, EFFECT_ARGUMENTS),   reaches_effect(p, EFFECT_CLOCK),
      reaches_effect(p, EFFECT_CONNECT),     reaches_effect(p, EFFECT_CREATE_FILE),
      reaches_effect(p, EFFECT_LISTEN),      reaches_effect(p, EFFECT_READ_FILE),
      reaches_stream(p, STREAM_ERR),         reaches_stream(p, STREAM_IN),
      reaches_stream(p, STREAM_OUT)};
  uint64_t set = 0;
  for (unsigned k = 0; k < sizeof all / sizeof *all; k++)
    set |= (uint64_t)all[k] << k;
  return set;
}
int inspect(const Program *p, const Source *sources, unsigned version) {
  const int status = representable(p, sources, version);
  if (status)
    return status;
  uint64_t n = 0;
  if (version == 1) {
    ASK(n, entry, entry(p).start, entry(p).end, terms(p), out, sizeof out);
    print(n);
    return 0;
  }
  ASK(n, open, reached(p), out, sizeof out);
  print(n);
  for (unsigned k = 0; k < functions(p); k++) {
    const Signature f = signature(p, k);
    const size_t count = describe(p, sources, k, &f);
    ASK(n, function, words, count, text, used, version, out, sizeof out);
    print(n);
  }
  ASK(n, functions_end, version, out, sizeof out);
  print(n);
  /* Modules in dependency order, each with the revision of the bytes that were
     compiled and the modules it imports. */
  for (unsigned m = 0; version > 4 && m < modules(p); m++) {
    const Source *s = &sources[module_source(p, m)];
    const char *called = module_name(p, sources, m);
    unsigned char imported[MODULES + STANDARD_MODULES];
    char revision[65];
    if (m > sizeof imported)
      abort();
    for (unsigned other = 0; other < m; other++)
      imported[other] = module_imports(p, m, other);
    sha256_hex(s->text, s->bytes, revision);
    ASK(n, module, m, imported, m, (const unsigned char *)called,
        strlen(called), (const unsigned char *)revision, 64, out, sizeof out);
    print(n);
  }
  ASK(n, close, version, terms(p), out, sizeof out);
  print(n);
  return 0;
}
