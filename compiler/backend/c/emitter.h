#ifndef EMITTER_H
#define EMITTER_H
/* Shared by the parts of the C backend and by nothing else. emit.c writes the
   types, the functions and their control flow, scalar.c arithmetic and
   conversions, storage.c whatever reaches or hands on storage, runtime.c the
   functions that the generated code calls, access.c those for arguments and
   files, network.c those for sockets and ready.c how they are waited for, and
   part.c what other C calls where there is no main. All of them read validated
   EryIR and append to one stream. */
#include "ir/internal.h"
#include <inttypes.h>
typedef struct {
  FILE *out;
  const IR *p;
  const Layout *layout;
  unsigned owners;      /* buffers that registers can own */
  unsigned transit;     /* roots for those that a function returns, from 0 */
  const uint32_t *root; /* the root of a register's first buffer */
  const char *unwind;   /* what a trap releases first */
  bool handles;         /* a struct has a buffer in it */
  bool network;         /* a buffer can have a socket */
  bool netx;            /* scalable sockets, DNS, IPv6, TLS */
  unsigned module;      /* of the function being written */
  unsigned modules;
  Mode mode;
} Unit;
/* The buffers a register, parameter or result of this type owns. */
static inline unsigned owned_by(const Unit *u, unsigned type) {
  return type == HEAP ? 1 : buffers_in(u->p, u->layout, type);
}
/* An `if` precedes this: the program reports a trap and ends. */
void trap(const Unit *, unsigned code, Span);
/* The C type that stores a primitive or enum. */
const char *narrow(const Unit *, unsigned type);
/* The C type of a register, slot, parameter or result. */
void value_type(const Unit *, unsigned type);
/* v = the canonical form of a stored scalar, which goes between the two. */
void load(const Unit *, unsigned j, unsigned type);
void loaded(const Unit *, unsigned type);
/* The conversion that narrows a canonical scalar for storage. */
void stored(const Unit *, unsigned type, unsigned from);
/* Whether a trap of the current function names its module: only the root's, in
   a program of one file or several, goes without. */
static inline bool foreign(const Unit *u) {
  return u->module + 1 < u->modules;
}
/* scalar.c */
const char *infix(unsigned op);
void integer(const Unit *, const Inst *, unsigned j);
void conversion(const Unit *, const Inst *, unsigned j);
/* storage.c */
bool memory(const Unit *, const Inst *, unsigned j);
void aggregate(const Unit *, const Inst *, unsigned j);
void call(const Unit *, const Inst *, unsigned j);
void give_back(const Unit *, const Function *, unsigned value);
/* runtime.c */
void handle_type(const Unit *);
void runtime(const Unit *);
void owned(const Unit *);
void allocators(const Unit *, bool words, bool typed);
void helpers(FILE *);
void bulk(FILE *);
void bulk_read_helpers(FILE *, unsigned wanted);
/* What reaches the operating system beyond the C library. */
void streams(FILE *, bool reads, bool writes);
/* access.c */
typedef struct {
  bool arguments, reads, creates;
} Reach;
void access_functions(FILE *, Reach);
void access_operation(const Unit *, const Inst *, unsigned j);
/* network.c */
void socket_places(FILE *);
void network_functions(const Unit *);
void network_operation(const Unit *, const Inst *, unsigned j);
/* ready.c */
void queue_choice(FILE *);
void queue_functions(FILE *);
/* netx.c, netx_tls.c and netx_sup.c */
void netx_headers(FILE *);
void netx_tls_runtime(FILE *);
void netx_supervisor_headers(FILE *);
void netx_supervisor_runtime(FILE *);
void netx_functions(FILE *);
void netx_operation(const Unit *, const Inst *, unsigned j);
/* part.c. Whether C can call all that the root module makes public, which is at
   least one function, then which functions that needs, and those for C. */
bool part_allowed(const Program *);
void part_reach(const Program *, bool used[PROGRAM_FUNCS]);
void part_functions(const Unit *, const Source *root);
#endif
