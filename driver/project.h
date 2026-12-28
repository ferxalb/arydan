#ifndef ERYDAN_DRIVER_PROJECT_H
#define ERYDAN_DRIVER_PROJECT_H
/* What ery.toml says of a project. Its grammar is tooling/erydan/manifest.ery.
   Reading it runs nothing and opens no other file. */
#include "erydan/ery.h"
enum { PATH_ROOM = 4096, CLASSIC_MODULES = 16 };
typedef struct {
  char name[65], version[40], entry[201];
  bool wasm;       /* the target is the module, not a program */
  bool files, net; /* what its programs may use */
  Edition edition;
  char classic[CLASSIC_MODULES][64];
  unsigned nclassic;
} Project;
/* Looks for ery.toml here and in the directories above, and makes the one that
   has it the working directory. False with E018 at a place of the manifest,
   whose text is then given and is the caller's, or with *text NULL if there is
   no manifest. */
bool open_project(Project *, unsigned char **text, size_t *bytes, Error *);
/* A new project in the working directory. A file that is there stays as it is,
   but an ery.toml is refused. False if one cannot be written. */
bool write_project(const char *name, bool web);
/* The name of a directory as one of a project, or false. */
bool project_name(const char *from, char out[65]);
#endif
