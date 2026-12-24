#ifndef ERY_H
#define ERY_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
enum {
  /* Per module: one source file. */
  BYTES = 65536,
  FUNCS = 64, /* functions and generic functions that a module declares */
  /* Per function, a specialization included. */
  TERMS = 1024,
  OPS = 3072,
  BLOCKS = 1024,
  SLOTS = 4096,
  OPERANDS = TERMS, /* struct construction operands */
  ARGS = 8,
  NEST = 32,
  /* Per program. */
  MODULES = 128,
  PROGRAM_FUNCS = 8192, /* declared functions and specializations */
  PROGRAM_OPS = 1 << 20,
  PROGRAM_BLOCKS = 1 << 19,
  PROGRAM_SLOTS = 1 << 18,
  PROGRAM_OPERANDS = 1 << 19,
  GENERICS = 1024,        /* generic function declarations */
  SPECIALIZATIONS = 1024, /* concrete instances of generic functions */
  CALL_DEPTH = 64,        /* functions active at once */
  WORK = 1 << 22,         /* instructions that one function expands to */
  REGIONS = 64,           /* region blocks */
  ARRAY_CELLS = 4096,     /* fixed array elements */
  HEAP_CELLS = 1 << 20,   /* live buffer elements, part of program meaning */
  ALLOCS = 4096,          /* live buffer allocations, part of program meaning */
  FUEL = 10000000,        /* interpreter only, not part of program meaning */
  TYPES = 64,             /* struct and enum declarations */
  FIELDS = 256,           /* struct fields */
  MEMBERS = 32,           /* fields per struct */
  VARIANTS = 256,         /* enum variants */
  TYPE_NEST = 8,          /* structs within structs */
  AGG_BYTES = 256,        /* bytes of one struct */
  AGG_CELLS = 16384       /* scalar members of all struct registers and slots */
};
typedef struct {
  unsigned start, end;
} Span;
/* A span counts bytes of one source: sources[source] of compile_modules, and 0
   for compile. */
typedef struct {
  unsigned code;
  Span at;
  const char *message;
  unsigned source;
} Error;
typedef struct Program Program;
Program *compile(const unsigned char *, size_t, Error *);
/* One module of a program. `name` is the identifier that imports it, spelled as
   an Erydan name. The first source is the root: nothing imports it and its name
   is ignored. Every other source must be imported, directly or not. */
typedef struct {
  const char *name;
  const unsigned char *text;
  size_t bytes;
} Source;
/* Compiles the root and what it imports. Nothing is read from anywhere else. */
Program *compile_modules(const Source *, unsigned count, Error *);
/* The names that a source imports, in written order, so that a caller can gather
   the sources. Reads only the import lines. False with a diagnostic. */
bool imports(const unsigned char *, size_t, Span names[MODULES],
             unsigned *count, Error *);
void release(Program *);
Span entry(const Program *);
unsigned terms(const Program *);
/* Modules in dependency order: each imports only earlier ones and the root is
   last. */
unsigned modules(const Program *);
unsigned module_source(const Program *, unsigned module);
bool module_imports(const Program *, unsigned module, unsigned imported);
/* How a call uses an argument. Scalars are copied. A slice is a loan of the
   caller's elements for the length of the call. An owned buffer, or a struct
   that has some, is given to the callee for good. */
typedef enum {
  ACCESS_COPY,
  ACCESS_SHARED,
  ACCESS_EXCLUSIVE,
  ACCESS_MOVE
} AccessMode;
/* A type as the source spells it: a built-in name, or the span of the name of
   a declared type in the source of its module. The result of a function that
   returns nothing is "()", which no source can spell. */
typedef struct {
  const char *builtin; /* NULL for a declared type */
  Span declared;
  unsigned module; /* of a declared type */
  bool slice; /* elements of this type: a window, or an owned buffer */
  bool owned; /* an owned buffer, or a struct that has some */
} TypeName;
typedef struct {
  Span name;
  TypeName type;
  AccessMode access;
  bool inferred; /* not written in the source */
} Parameter;
typedef struct {
  Span name;
  unsigned module;
  unsigned arity;
  Parameter parameters[ARGS];
  TypeName returns;
  bool returns_inferred;
  bool public;      /* other modules may call it */
  bool specialized; /* an instance of a generic function */
} Signature;
unsigned functions(const Program *);
Signature signature(const Program *, unsigned function); /* in call order */
bool evaluate(const Program *, uint64_t *, Error *);
bool emit_c(const Program *, FILE *);
/* Experimental System V AMD64 assembly body for a validated main. */
bool emit_x64_body(const Program *, FILE *);
/* A machine that native code can be made for. Every part is stated, and nothing
   is taken from the host. */
typedef enum { ISA_X86_64 = 1, ISA_AARCH64 } Isa;
typedef enum { ABI_SYSV_AMD64 = 1, ABI_AAPCS64, ABI_AAPCS64_DARWIN } Abi;
typedef enum { OS_LINUX = 1, OS_MACOS } System;
typedef enum { OBJECT_ELF64 = 1, OBJECT_MACHO64 } ObjectFormat;
/* Instructions beyond the first version of an architecture need a feature. */
enum { FEATURE_X86_64_BASELINE = 1 };
typedef enum {
  RUNTIME_NONE,
  RUNTIME_LINUX_PROCESS /* a static process that uses the kernel alone */
} Runtime;
typedef struct {
  const char *name;
  Isa isa;
  Abi abi;
  System system;
  ObjectFormat object;
  uint64_t features;
  Runtime runtime;
  bool supported; /* there is a backend for it */
} Target;
const Target *find_target(const char *name); /* NULL if it has no name here */
typedef struct {
  unsigned char *bytes;
  size_t size;
} Object;
/* Machine code for a program of the scalar profile, as a relocatable object
   that an independent check has accepted. False with a diagnostic and no object
   for every other program or target. Nothing is ever emitted in part. */
bool emit_native(const Program *, const Target *, Object *, Error *);
/* Whether an executable file holds exactly the code of that object, linked at
   its entry, and no other code, writable memory or loader. */
bool matches_object(const Object *, const unsigned char *image, size_t);
void free_object(Object *);
#endif
