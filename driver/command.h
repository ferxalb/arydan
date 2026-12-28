#ifndef ERYDAN_DRIVER_COMMAND_H
#define ERYDAN_DRIVER_COMMAND_H
/* What a command line asks for. Its rules are in tooling/erydan/command.ery. */
#include "erydan/ery.h"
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
  bool wasm;    /* a WebAssembly module instead of either */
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
/* The words are kept by reference. False if they ask for nothing there is. */
bool read_command(int argc, char **argv, Request *);
/* The target of this host, whether anything can be built for it or not. */
const char *host_name(void);
#endif
