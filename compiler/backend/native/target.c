/* The targets that have a name, each stated in full and none guessed from the
   host. A name without a backend is known so that asking for it says what is
   missing. Another backend adds an entry here, a directory beside x64 with the
   functions that native.h declares for it, and an object writer if its format
   is new. */
#include "erydan/ery.h"
#include <string.h>
static const Target targets[] = {
    {"x86_64-linux", ISA_X86_64, ABI_SYSV_AMD64, OS_LINUX, OBJECT_ELF64,
     FEATURE_X86_64_BASELINE, RUNTIME_LINUX_PROCESS, true},
    {"aarch64-linux", ISA_AARCH64, ABI_AAPCS64, OS_LINUX, OBJECT_ELF64, 0,
     RUNTIME_NONE, false},
    {"x86_64-macos", ISA_X86_64, ABI_SYSV_AMD64, OS_MACOS, OBJECT_MACHO64,
     FEATURE_X86_64_BASELINE, RUNTIME_MACOS_PROCESS, true},
    {"aarch64-macos", ISA_AARCH64, ABI_AAPCS64_DARWIN, OS_MACOS, OBJECT_MACHO64,
     0, RUNTIME_MACOS_PROCESS, true}};
const Target *find_target(const char *name) {
  for (size_t k = 0; k < sizeof targets / sizeof *targets; k++)
    if (!strcmp(targets[k].name, name))
      return &targets[k];
  return NULL;
}
