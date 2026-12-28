/* Gives the words of a command line to tooling/erydan/command.ery, in cells of
   one size, and takes what they mean. A word that does not fit a cell is no
   option, and a command line has all its options in the first words: what is
   behind them is for the application. */
#include "command.h"
#include <string.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "command_part.h"
#include "part.h"
#define ASK(result, name, ...) ran(ery_command_##name(__VA_ARGS__, &(result)))
#else
#include "command_part.c"
#define ASK(result, name, ...) (result) = erydan_command_##name(__VA_ARGS__)
#endif
enum { WIDTH = 32, WORDS = 32 };
/* The numbers of `Field`. */
enum {
  COMMAND,
  VERSION,
  APPLICATION,
  FILES,
  NETWORK,
  ARGUMENTS,
  BACKEND, /* 1 C, 2 machine code, 3 WebAssembly */
  TARGET,  /* 0 x86_64-linux, 1 the host, otherwise a word */
  OUT,
  HEADER,
  PLAIN,
  RECORD,
  ALONE,
  OBJECT,
  DYNAMIC,
  ANSWERS
};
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
const char *host_name(void) { return HOST_NAME; }
bool read_command(int argc, char **argv, Request *r) {
  uint8_t words[WORDS * WIDTH] = {0};
  uint32_t f[ANSWERS] = {0};
  for (int k = 0; k < argc && k < WORDS; k++) {
    const size_t n = strlen(argv[k]);
    memcpy(words + k * WIDTH, argv[k], n < WIDTH ? n : WIDTH);
  }
  uint64_t fine = 0;
  ASK(fine, read, words, sizeof words, (uint64_t)argc, f, ANSWERS);
  *r = (Request){.build = {.level = f[PLAIN] ? "-O0" : "-O2"},
                 .version = f[VERSION]};
  if (!fine)
    return false;
  if (!f[BACKEND]) {
    r->application = f[APPLICATION];
    r->files = f[FILES];
    r->net = f[NETWORK];
    if (f[ARGUMENTS] && f[ARGUMENTS] <= (uint32_t)argc) {
      r->arguments = argv + f[ARGUMENTS];
      r->count = argc - (int)f[ARGUMENTS];
    }
    return true;
  }
  Build *b = &r->build;
  b->out = argv[f[OUT]];
  b->header = f[HEADER] ? argv[f[HEADER]] : NULL;
  b->direct = f[BACKEND] == 2;
  b->wasm = f[BACKEND] == 3;
  if (f[BACKEND] != 1)
    b->target = f[TARGET] == 0   ? "x86_64-linux"
                : f[TARGET] == 1 ? HOST_NAME
                                 : argv[f[TARGET]];
  b->mode = f[APPLICATION] ? MODE_APPLICATION : MODE_RESULT;
  b->files = f[FILES];
  b->net = f[NETWORK];
  b->record = f[RECORD];
  b->alone = f[ALONE];
  b->object = f[OBJECT];
  b->dynamic = f[DYNAMIC];
  return true;
}
