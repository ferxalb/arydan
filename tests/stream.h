/* Standard streams for tests: an input that is given, a record of all that was
   asked for and moved, and answers that a number decides. Interpreted and
   native programs use the same one, so their records can be compared byte for
   byte. */
#ifndef STREAM_H
#define STREAM_H
#include "erydan/ery.h"
#include "ir/internal.h"
#include <string.h>
enum { STREAM_LOG = 1 << 16 };
typedef struct {
  const unsigned char *input;
  size_t bytes, at;
  uint64_t seed; /* of the answers, or 0 if every transfer is whole */
  unsigned calls;
  size_t logged;
  bool full; /* the record has no room for something */
  unsigned char log[STREAM_LOG];
} Script;
static inline uint64_t stream_mixed(uint64_t x) {
  x += UINT64_C(0x9e3779b97f4a7c15);
  x = (x ^ x >> 30) * UINT64_C(0xbf58476d1ce4e5b9);
  x = (x ^ x >> 27) * UINT64_C(0x94d049bb133111eb);
  return x ^ x >> 31;
}
/* What the host says to a transfer of n bytes, which is its `call`-th, if so
   many are `left` of the input. A write has room for all. */
static inline uint64_t stream_answer(uint64_t seed, unsigned call, uint64_t n,
                                     uint64_t left) {
  uint64_t x = seed ? stream_mixed(seed + call) : 15, most = n;
  if (x % 16 < 2)
    return x % 16 ? HOST_CLOSED : HOST_FAILED;
  if (x % 16 < 8)
    most = 1 + (x >> 8) % n;
  return most < left ? most : left;
}
static inline void stream_note(Script *s, const void *bytes, size_t n) {
  if (n > sizeof s->log - s->logged) {
    s->full = true;
    return;
  }
  if (n)
    memcpy(s->log + s->logged, bytes, n);
  s->logged += n;
}
static inline void stream_head(Script *s, unsigned char stream, size_t n) {
  const unsigned char head[] = {stream, (unsigned char)n,
                                (unsigned char)(n >> 8),
                                (unsigned char)(n >> 16)};
  stream_note(s, head, sizeof head);
}
static inline uint64_t stream_read(void *context, unsigned char *to, size_t n) {
  Script *s = context;
  stream_head(s, 0, n);
  uint64_t moved = stream_answer(s->seed, s->calls++, n, s->bytes - s->at);
  if (moved < HOST_FAILED && moved) {
    memcpy(to, s->input + s->at, (size_t)moved);
    s->at += (size_t)moved;
  }
  return moved;
}
static inline uint64_t stream_write(void *context, Stream stream,
                                    const unsigned char *from, size_t n) {
  Script *s = context;
  stream_head(s, (unsigned char)stream, n);
  uint64_t moved = stream_answer(s->seed, s->calls++, n, UINT64_MAX);
  if (moved < HOST_FAILED)
    stream_note(s, from, (size_t)moved);
  return moved;
}
static inline void stream_begin(Script *s) {
  s->at = s->logged = 0;
  s->calls = 0;
  s->full = false;
}
static inline Host stream_host(Script *s) {
  return (Host){s, stream_read, stream_write};
}
static inline bool stream_same(const Script *a, const Script *b) {
  return !a->full && !b->full && a->calls == b->calls && a->at == b->at &&
         a->logged == b->logged && !memcmp(a->log, b->log, a->logged);
}
/* Only the library may name a host operation. A test that needs one among other
   operations writes len(x) for it, and this makes the n-th length in a function
   the n-th operation of a list, READ_IN to WRITE_ERR, or leaves it where the
   list has 0. A slice without an end has a length of its own. The program still
   has to pass the validator. */
static inline bool stream_place(Program *p, unsigned function,
                                const unsigned char *op, unsigned n) {
  const Function *f = &p->ir.f[function];
  unsigned k = 0;
  for (unsigned r = f->first; r < f->end; r++)
    if (p->ir.ins[r].op == LEN && k < n && op[k++])
      p->ir.ins[r].op = op[k - 1];
  return k == n && check_ir(&p->ir) == IR_VALID;
}
#endif
