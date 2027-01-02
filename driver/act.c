/* What a request does with a program that was compiled: its observations, or a
   build and the record of it. */
#include "act.h"
#include "inspect.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MODULE_HOST
#include "files.h"
#include "network.h"
#include "netx.h"
#include "streams.h"
#endif
#ifdef HOST_CC
#include "archive.h"
#include "build.h"
#include "sha256.h"
#endif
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
/* What was made, by name. Version 8 is for every build for macOS on x86-64 but
   a dynamic library, which has version 10. On ARM64 a program without
   permissions has version 9, and everything else 12. A dynamic library for
   Linux has version 14, and what else is made for Linux has records of its own.
 */
static void record_made(const Build *b, const Object *o, const char *made,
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
         t->system == OS_LINUX   ? 14
         : t->isa == ISA_AARCH64 ? (b->header || b->files || b->net ? 12 : 9)
         : b->dynamic            ? 10
                                 : 8);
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
    record_made(b, &o, "program", t);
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
/* A library that is loaded needs the linker of its system, and is published
   only if it is the object. */
static int build_shared(const Program *p, const Build *b, const Target *t,
                        Object *o, const Source *sources) {
  Error e = {503, {0, 0}, "no linker for this native target on this host", 0};
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
  if (!strcmp(t->name, HOST_TARGET)) {
    unsigned char *image = NULL;
    size_t n = 0;
    const Linked linked = link_shared(o, b->out, &image, &n);
    const bool done = linked == LINK_DONE &&
                      publish_library(p, sources, image, n, b->out, b->header);
    free(image);
    if (done && b->record)
      record_made(b, o, "dynamic", t);
    free_object(o);
    if (done)
      return 0;
    e = linked == LINK_REFUSED
            ? (Error){505,
                      {0, 0},
                      "linked program failed its independent check",
                      0}
            : (Error){
                  501, {0, 0}, "native build failed or destination exists", 0};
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
    record_made(b, &o, b->object ? "object" : "archive", t);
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
/* A module for WebAssembly. No other tool has a part in it. */
static int build_wasm(const Program *p, const Build *b, const Source *sources) {
#ifdef HOST_CC
  Error e = {503, {0, 0}, "native target is unknown", 0};
  Object o;
  if (strcmp(b->target, "wasm32-core") || !emit_wasm(p, sources, &o, &e))
    return report(e, sources);
  const bool done = publish_bytes(&o, b->out);
  if (done && b->record) {
    char digest[65];
    sha256_hex(o.bytes, o.size, digest);
    printf("{\"abi\":1,\"backend\":\"wasm\",\"kind\":\"build\",\"module\":{"
           "\"bytes\":%zu,\"sha256\":\"%s\"},\"ok\":true,\"target\":"
           "\"wasm32-core\",\"version\":11}\n",
           o.size, digest);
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
int execute(const Program *p, const char *cmd, const Request *r,
            const Source *sources) {
  const Build *b = &r->build;
  if (b->wasm)
    return build_wasm(p, b, sources);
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
  } else if (!strcmp(cmd, "inspect")) {
    return inspect(p, sources, r->version);
  } else
    puts("{\"kind\":\"check\",\"ok\":true,\"version\":1}");
  return 0;
}
