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
  AGG_CELLS = 16384,      /* scalar members of all struct registers and slots */
  /* What a program may be given from outside. */
  ARGUMENT_BYTES = 65536, /* one argument, without its end */
  FILE_NAME_BYTES = 255,  /* one component of a path */
  STANDARD_MODULES = 4    /* of the standard library */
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
/* The names that a source imports, in written order, so that a caller can
   gather the sources. Reads only the import lines and leaves out the standard
   library, which the compiler has. False with a diagnostic. */
bool imports(const unsigned char *, size_t, Span names[MODULES],
             unsigned *count, Error *);
/* Module k of the standard library, or NULL. Source `count` + k of a program is
   this one, whichever of them it imports, so an error or a module may name it.
   Only those that a program imports are modules of it. */
const Source *standard_source(unsigned k);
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
/* The standard streams, as a program that imports std::io reaches them. Nothing
   else of the host is reachable, and which stream is meant is part of the
   program, never a value that it computes. */
typedef enum { STREAM_IN, STREAM_OUT, STREAM_ERR } Stream;
/* What a transfer gives in place of a count: nobody reads the stream any more,
   or anything else went wrong. No error number of the host is ever seen. */
#define HOST_CLOSED UINT64_MAX
#define HOST_FAILED (UINT64_MAX - 1)
/* The caller's streams. Each function transfers at most n bytes, n being at
   least 1, and gives how many, or one of the two above. No bytes read is the
   end of the input. An interrupted transfer is the function's to repeat. */
typedef struct {
  void *context;
  uint64_t (*read)(void *context, unsigned char *, size_t n);
  uint64_t (*write)(void *context, Stream, const unsigned char *, size_t n);
} Host;
/* Whether any function of the program has an operation on a standard stream,
   which is so whenever a module imports std::io. */
bool uses_streams(const Program *);
/* Whether main can reach an operation on this one. */
bool reaches_stream(const Program *, Stream);
/* The arguments of a program and the files of its working directory, as
   std::args and std::fs reach them. An operation on one ends in an outcome and
   a count of bytes. No error number of the host is ever seen. */
typedef enum {
  OUTCOME_OK,
  OUTCOME_MISSING, /* there is no such argument or file */
  OUTCOME_SMALL,   /* there is more than the program has room for */
  OUTCOME_LARGE,   /* an argument of more than ARGUMENT_BYTES */
  OUTCOME_INVALID, /* a name that is not one component of a path */
  OUTCOME_EXISTS,  /* something has the name of a file to create */
  OUTCOME_REFUSED, /* a link, or no regular file */
  OUTCOME_FAILED,  /* anything else, after `count` bytes */
  OUTCOME_UNCLOSED /* all `count` bytes moved, and then the close failed */
} AccessOutcome;
/* An operation gives both in one number: the count in the lower 32 bits. */
enum { OUTCOME_SHIFT = 32 };
typedef struct {
  const unsigned char *bytes; /* any, and not ended by anything */
  size_t n;
} Argument;
typedef struct {
  AccessOutcome outcome;
  uint64_t count;
} Moved;
/* The caller's files. A name has 1 to FILE_NAME_BYTES bytes and a null, no
   separator, and is neither "." nor "..". `read` gives a whole regular file, or
   its first n bytes with OUTCOME_SMALL if it has more. `create` makes a file
   that was not there, with these bytes. Neither follows a link or leaves
   anything open. An answer that contradicts the request, such as a count above
   n, is taken as OUTCOME_FAILED with 0. */
typedef struct {
  void *context;
  Moved (*read)(void *context, const char *name, unsigned char *, size_t n);
  Moved (*create)(void *context, const char *name, const unsigned char *,
                  size_t n);
} Files;
/* All that a run may use. What is NULL is not permitted. The arguments go
   without the name of the program, and there may be none. */
typedef struct {
  const Host *streams;
  const Files *files;
  const Argument *arguments;
  unsigned count;
} Grants;
typedef enum { EFFECT_ARGUMENTS, EFFECT_READ_FILE, EFFECT_CREATE_FILE } Effect;
/* Whether any function of the program has such an operation, which is so
   whenever a module imports std::args or std::fs, and whether main can reach
   one. */
bool uses_effect(const Program *, Effect);
bool reaches_effect(const Program *, Effect);
/* Runs a program. One that uses the streams, arguments or files is refused
   before it starts, as nothing here permits that. */
bool evaluate(const Program *, uint64_t *, Error *);
/* The same with permission to use these streams and no others. */
bool evaluate_with(const Program *, const Host *, uint64_t *, Error *);
/* The same with permission for all of this. */
bool evaluate_granted(const Program *, const Grants *, uint64_t *, Error *);
/* What the process made from a program does with the result of main. */
typedef enum {
  MODE_RESULT, /* prints it in decimal. The status is 0, and 1 after a trap */
  MODE_APPLICATION /* prints nothing. It is the status, or STATUS_RANGE if it is
                      larger than STATUS_LAST. A trap is reported on standard
                      error with STATUS_TRAP */
} Mode;
enum { STATUS_LAST = 119, STATUS_RANGE = 120, STATUS_TRAP = 121 };
bool emit_c(const Program *, FILE *); /* MODE_RESULT */
bool emit_c_mode(const Program *, Mode, FILE *);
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
/* Machine code for a program, as a relocatable object that an independent check
   has accepted. False with a diagnostic and no object for a program or target
   that is not taken. Nothing is ever emitted in part. */
bool emit_native(const Program *, const Target *, Object *, Error *);
bool emit_native_mode(const Program *, const Target *, Mode, Object *, Error *);
/* Whether an executable file holds exactly the code of that object, linked at
   its entry, and no other code, writable memory or loader. */
bool matches_object(const Object *, const unsigned char *image, size_t);
void free_object(Object *);
#endif
