#ifndef MACHINE_H
#define MACHINE_H
/* The interpreter's state, shared by its parts. eval.c owns it: it makes
   the frame, runs the dispatch loop and frees everything. owning.c carries out
   the instructions on owning structs, host.c those on the standard streams,
   access.c those on arguments and files and network.c those on sockets.
   None keeps anything between runs. */
#include "ir/internal.h"
#include <stdlib.h>
#include <string.h>

/* Elements are stored at their own width. */
typedef struct {
  void *cells;
  uint64_t n;
} Ref;
/* A place for a socket: the byte of a buffer that it belongs to, or NULL, and
   whether a connection was begun that nobody has seen the end of. */
typedef struct {
  const void *cell;
  bool begun;
} Socket;
typedef struct {
  const IR *p;
  Error *e;
  Run *run;
  uint64_t fuel, live;
  /* One zeroed frame sized to the program, laid out after this struct. */
  uint64_t *v, *s, *array;
  Ref *r;
  /* First word of each fixed array, and first member of each struct register.
   */
  uint32_t *offset;
  /* What the dispatch loop does with each instruction: its opcode where the
     loop handles it, otherwise RARE. Deciding once keeps type tests out of the
     loop. */
  unsigned char *code;
  /* Struct registers and slots, as 64-bit scalar members. */
  uint64_t *members;
  uint32_t *slot_offset;
  const Layout *layout;
  Ref *held; /* live allocations; only a program with a region has any */
  uint64_t empty[1]; /* storage for every zero-length buffer */
  unsigned top, mark[REGIONS + 1];
  unsigned owned;  /* buffers that registers own */
  unsigned source; /* of the function that is running */
  /* The buffers of owning struct registers, and the first of each register.
     Only a program that declares an owning struct has any. */
  Ref *part;
  uint32_t *first;
  unsigned parts;
  bool networked; /* only then can a buffer have sockets */
  Socket socket[SOCKETS];
} Machine;
/* network.c: what every buffer goes through that is released. */
void close_sockets(Machine *, const Ref *);
static inline bool stop(Machine *m, unsigned code, Span at,
                        const char *message) {
  *m->e = (Error){code, at, message, m->source};
  return false;
}
static inline bool exhausted(Machine *m, Span at) {
  return stop(m, 3, at, "interpreter fuel budget exhausted");
}
static inline bool spend(Machine *m, uint64_t units, Span at) {
  if (m->fuel < units)
    return exhausted(m, at);
  m->fuel -= units;
  return true;
}
static inline void released(Machine *m, uint64_t n) {
  m->run->releases++;
  m->run->order = m->run->order * 31 + n;
}
/* A register that owns a buffer holds its cells. One that has given it up holds
   none, so the registers are the only record there is. */
static inline Ref give(Ref *from) {
  Ref taken = *from;
  *from = (Ref){0};
  return taken;
}
static inline void discard(Machine *m, Ref *from) {
  Ref gone = give(from);
  m->owned--;
  m->live -= gone.n;
  if (gone.n) {
    if (m->networked)
      close_sockets(m, &gone);
    free(gone.cells);
    released(m, gone.n);
  }
}
/* One element, widened to its canonical 64-bit form. */
static inline uint64_t read_element(const void *cells, uint64_t x,
                                    unsigned type) {
  uint64_t sign = type_sign(type), v;
  switch (type_bytes(type)) {
  case 1:
    v = ((const uint8_t *)cells)[x];
    break;
  case 2:
    v = ((const uint16_t *)cells)[x];
    break;
  case 4:
    v = ((const uint32_t *)cells)[x];
    break;
  default:
    return ((const uint64_t *)cells)[x];
  }
  return (v ^ sign) - sign;
}
static inline void write_element(void *cells, uint64_t x, unsigned type,
                                 uint64_t v) {
  switch (type_bytes(type)) {
  case 1:
    ((uint8_t *)cells)[x] = (uint8_t)v;
    break;
  case 2:
    ((uint16_t *)cells)[x] = (uint16_t)v;
    break;
  case 4:
    ((uint32_t *)cells)[x] = (uint32_t)v;
    break;
  default:
    ((uint64_t *)cells)[x] = v;
    break;
  }
}
static inline unsigned members_of(const Machine *m, unsigned type) {
  return is_struct(m->p, type) ? m->layout->type[type - TYPE_FIRST].leaves : 0;
}
/* Copies a struct, charging one unit per scalar member. */
static inline bool move(Machine *m, uint64_t *to, const uint64_t *from,
                        unsigned n, Span at) {
  if (!spend(m, n, at))
    return false;
  memcpy(to, from, n * sizeof *to);
  return true;
}
/* host.c */
bool host_transfer(Machine *, const Inst *, unsigned at);
/* access.c */
bool host_access(Machine *, const Inst *, unsigned at);
/* network.c */
bool host_network(Machine *, const Inst *, unsigned at);
/* netx.c */
bool host_netx(Machine *, const Inst *, unsigned at);
/* owning.c */
bool owning(Machine *, const Inst *, unsigned at);
bool carry(Machine *, unsigned to, unsigned from, unsigned type, Span);
unsigned owning_places(const IR *, const Layout *, unsigned char *code,
                       unsigned char mark, uint32_t *first);
#endif
