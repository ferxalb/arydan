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
  SOCKETS = 64,           /* connections and listeners at once (std::net) */
  NETX_SOCKETS = 4096,    /* scalable socket table (std::netx) */
  SOCKET_BYTES = 1024,    /* the most of a buffer that can hold sockets */
  STANDARD_MODULES = 14,  /* of the standard library */
  ROUTES = 48,            /* that one server registers (2026 edition) */
  ASSERTIONS = 100        /* of one test */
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
/* How the sources of a program are written. Classic is the language with braces,
   and every source without an edition has it. EDITION_2026 is the one with
   `def` and `end`. Both are read by one frontend and mean the same EryIR. */
typedef enum { EDITION_CLASSIC, EDITION_2026 } Edition;
typedef struct {
  const unsigned char *edition; /* an Edition for each source, or NULL */
  unsigned test; /* the test of the root, from 1, that is main, or 0 */
} Reading;
Program *compile_as(const Source *, unsigned count, const Reading *, Error *);
/* The edition of a source that says nothing: 2026 only if no source of Classic
   could begin its items like this one. */
Edition detect_edition(const unsigned char *, size_t);
/* The k-th `test "name"` of a source of the 2026 edition, from 1. */
bool find_test(const unsigned char *, size_t, unsigned k, Span *name);
/* What imports() gives, for a source of that edition. */
bool imports_as(Edition, const unsigned char *, size_t, Span names[MODULES],
                unsigned *count, Error *);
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
/* Sockets for TCP over IPv4 and the monotonic clock, as std::net reaches them.
   An operation ends in an outcome and a count, put into one number as above.
   No error number of the host is ever seen. */
typedef enum {
  NET_OK,
  NET_AGAIN,     /* nothing to be had now: see `wait` */
  NET_CLOSED,    /* the other side is gone */
  NET_EXPIRED,   /* the deadline passed first */
  NET_REFUSED,   /* nobody listens there */
  NET_IN_USE,    /* another socket has this address */
  NET_EXHAUSTED, /* no more sockets, of SOCKETS or of the host */
  NET_FAILED,    /* anything else */
  NET_MISSING,   /* the cell holds no socket */
  NET_BUSY,      /* the cell holds one already */
  NET_INVALID    /* no cell that can hold one, or no such address */
} NetOutcome;
/* What a wait is for, and what it finds. Both bits can be set. */
enum { NET_TO_RECEIVE = 1, NET_TO_SEND = 2 };
typedef struct {
  unsigned place;
  unsigned char wants, ready;
} NetAsk;
typedef struct {
  NetOutcome outcome;
  uint64_t count;
} NetAnswer;
/* The caller's network. A socket has the number of its place, from 0 to
   SOCKETS - 1, which the interpreter chooses. An endpoint is an IPv4 address
   above 16 bits of port. Nothing here waits but `wait`.
     - now: nanoseconds of a clock that never goes back.
     - listen: puts a listener into a free place and gives its port.
     - connect: with `begun` false puts a new connection into a free place, and
       with `begun` true asks after it. NET_AGAIN is the one other outcome than
       NET_OK after which the place holds a socket.
     - accept: puts a connection of `listener` into the free place, if NET_OK.
     - receive, send: at most n bytes, n being at least 1. NET_OK with 0 is the
       end of what the other side sends.
     - wait: until one of n sockets, at least 1 and each once, has what is
       wanted of it, something to receive or accept or room to send, or until
       `deadline`, which can have passed. NET_OK has the number of those whose
       `ready` is not 0, and `ready` has no bit that was not wanted. It has all
       of them where the connection is at its end or in error.
     - close: frees a place, whatever comes of it. The interpreter closes what a
       program leaves.
   An answer that contradicts the request is taken as NET_FAILED with 0. */
typedef struct {
  void *context;
  uint64_t (*now)(void *context);
  NetAnswer (*listen)(void *context, unsigned place, uint64_t endpoint);
  NetAnswer (*connect)(void *context, unsigned place, uint64_t endpoint,
                       bool begun);
  NetAnswer (*accept)(void *context, unsigned listener, unsigned place);
  NetAnswer (*receive)(void *context, unsigned place, unsigned char *,
                       size_t n);
  NetAnswer (*send)(void *context, unsigned place, const unsigned char *,
                    size_t n);
  NetAnswer (*wait)(void *context, NetAsk *, unsigned n, uint64_t deadline);
  NetAnswer (*close)(void *context, unsigned place);
} Net;
/* Scalable dual-stack IPv4/IPv6 sockets, DNS, persistent kqueue/epoll,
   graceful shutdown, cancellation and platform TLS (std::netx). All operations
   return (NetOutcome << OUTCOME_SHIFT) | value without exposing descriptors or
   host error numbers. */
typedef struct {
  void *context;
  NetAnswer (*bind)(void *context, const unsigned char *host, size_t n,
                    uint64_t port, uint64_t flags);
  NetAnswer (*connect)(void *context, const unsigned char *host, size_t n,
                       uint64_t port, uint64_t flags);
  NetAnswer (*accept)(void *context, uint64_t listener, uint64_t flags);
  NetAnswer (*recv)(void *context, uint64_t handle, unsigned char *, size_t n);
  NetAnswer (*send)(void *context, uint64_t handle, const unsigned char *,
                    size_t n);
  NetAnswer (*wait)(void *context, uint64_t deadline, unsigned char *events,
                    size_t n);
  NetAnswer (*ctl)(void *context, uint64_t cmd, uint64_t handle, uint64_t arg);
  NetAnswer (*tls_config)(void *context, uint64_t mode,
                          const unsigned char *data, size_t dn,
                          const unsigned char *pass, size_t pn);
  NetAnswer (*resolve)(void *context, const unsigned char *host, size_t n,
                       unsigned char *out, size_t out_n);
  void (*cleanup)(void *context);
} Netx;
/* All that a run may use. What is NULL is not permitted. The arguments go
   without the name of the program, and there may be none. */
typedef struct {
  const Host *streams;
  const Files *files;
  const Argument *arguments;
  unsigned count;
  const Net *net;
  const Netx *netx;
} Grants;
typedef enum {
  EFFECT_ARGUMENTS,
  EFFECT_READ_FILE,
  EFFECT_CREATE_FILE,
  EFFECT_CLOCK,
  EFFECT_LISTEN, /* a listener, and the connections that it accepts */
  EFFECT_CONNECT /* a connection to an address that the program chooses */
} Effect;
/* Whether any function of the program has such an operation, which is so
   whenever a module imports std::args, std::fs or std::net, and whether main
   can reach one. */
bool uses_effect(const Program *, Effect);
bool reaches_effect(const Program *, Effect);
/* Whether it has any operation on sockets or the clock: std::net/netx. */
bool uses_network(const Program *);
/* Whether it uses std::netx (scalable sockets, DNS, IPv6, TLS). */
bool uses_netx(const Program *);
/* Runs a program. One that uses anything of the host is refused before it
   starts, as nothing here permits that. */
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
/* C without a main, to be compiled into another program: every public function
   of the root module but main, as erydan_ and its name. A slice is an address
   and a count. `root` is the source that the program was compiled from. A trap
   ends the process as that of an application does, so this is for code that is
   known to have none. False for a program that uses the host, or if a public
   function has anything but unsigned integers and slices of them, or if there
   is none. */
bool emit_c_part(const Program *, const Source *root, FILE *);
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
  RUNTIME_LINUX_PROCESS, /* a static process that uses the kernel alone */
  RUNTIME_MACOS_PROCESS  /* a process that uses libSystem, which is loaded as it
                            starts, and nothing else */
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
/* The same, and with it the executable file that a linker would make of the
   object, with the pages of its code and nothing else. Both or neither. */
bool emit_program(const Program *, const Target *, Mode, Object *object,
                  Object *image, Error *);
/* The same for a library, which another program calls through the convention of
   C: every public function of the root module but main, as ery_ and its name.
   `root` is the source that the program was compiled from, as nothing of it is
   kept. A program that uses the host is refused, and so is one with a public
   function whose parameters are not integers, bool or slices of integers, or
   whose result is no integer, bool or nothing. */
bool emit_library(const Program *, const Target *, const Source *root, Object *,
                  Error *);
/* Its declarations for C and C++. False with a diagnostic, and then what was
   written is no header. */
bool emit_header(const Program *, const Source *root, FILE *, Error *);
/* Whether an executable file holds exactly the code of that object, linked at
   its entry, and no other code, writable memory or loader. */
bool matches_object(const Object *, const unsigned char *image, size_t);
/* Whether a dynamic library of macOS holds exactly the code of that object of
   emit_library, offers exactly its symbols, is named `install` and runs nothing
   as it loads. */
bool matches_library(const Object *, const unsigned char *image, size_t,
                     const char *install);
/* A WebAssembly module for `wasm32-core`: the core instructions of version 1, no
   import and one memory that cannot grow. It exports main and every public
   function of the root module, whose source is `root`. An independent check has
   accepted it. False with a diagnostic for a program outside the profile. This
   one is in the library ery_wasm, which is made with this compiler. */
bool emit_wasm(const Program *, const Source *root, Object *, Error *);
void free_object(Object *);
#endif
