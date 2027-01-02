#ifndef ERYDAN_DRIVER_BUILD_H
#define ERYDAN_DRIVER_BUILD_H
/* Complete builds on a POSIX host. They work in a private directory beside each
   output and never replace a file. The two that make a program start one tool,
   with a fixed environment and a deadline. */
#include "erydan/ery.h"
/* Through the host C compiler, at an optimization level such as "-O2". */
bool native(const Program *, Mode, const char *out, char *level);
typedef enum {
  LINK_DONE,
  LINK_FAILED, /* the linker, the file system, or a file that is there */
  LINK_REFUSED /* the linked program is not the object */
} Linked;
/* Through the host linker. Only where one was configured. */
Linked link_native(const Object *, const char *out, bool with_netx);
/* A dynamic library for this host from an object of emit_library, for a file of this
   name. The bytes are the caller's, and are only given if they passed the
   check. */
Linked link_shared(const Object *, const char *out, unsigned char **image,
                   size_t *size);
/* A program that is complete, as a new file that can run. No tool is needed. */
bool publish_program(const Object *image, const char *out);
/* The file of this compiler, without links in its path. */
bool own_path(char out[4096]);
/* The archive that programs with std::netx link, or false. */
bool netx_runtime(char out[4096]);
/* Whether a usable C compiler can be resolved on this host. */
bool host_cc_available(void);
/* Any other bytes, as a new file that cannot run by itself. */
bool publish_bytes(const Object *, const char *out);
/* The bytes of a library and its header, both or neither. No tool is needed.
   `root` is the source of the root module. */
bool publish_library(const Program *, const Source *root,
                     const unsigned char *bytes, size_t n, const char *out,
                     const char *header);
#endif
