/* The routines of the native runtime for sockets and the clock, followed one
   instruction at a time against a system that answers in every way it may and
   a model written from the contract in backend/native/x64/network.c. Then each
   instruction is taken away or gets another constant, offset or condition, and
   that has to be noticed, but for the changes in excused_network.c with
   the reason why they make no difference. The rest of the runtime is shown to
   be that without sockets, which the suite `runtime` follows. */
#include "backend/native/x64/x64.h"
#include "emulate.h"
#include "excused_network.h"
#include "unkept.h"
#include <inttypes.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TOP UINT64_C(0x7ffd12340000)
#define STATE_AT UINT64_C(0x7ffd12350000)
#define BASE UINT64_C(0x600000000000)
#define DATA UINT64_C(0x7e0000000123)
#define BACK (UINT64_C(1) << 40)
enum {
  STACK_ROOM = 2048,
  MOST = 640, /* of the stack, for one routine */
  POOL = 96,  /* bytes of cells that a wait may read and change */
  STATE = 0x330,
  PLACES = 0x130,
  TABLE = 65536,
  BLOCK = 1024,
  OLD_DROP = 0x307,
  DESCRIPTORS = 1024,
  RECORDS = 8,
  CODE = 4096
};
#define BEGUN UINT32_C(0x80000000)
enum {
  FINE,
  AGAIN,
  CLOSED,
  EXPIRED,
  REFUSED,
  IN_USE,
  EXHAUSTED,
  FAILED,
  MISSING,
  BUSY,
  INVALID
};
static struct {
  Emulated m;
  jmp_buf out;
  const char *bad;
  unsigned char code[CODE], stack[STACK_ROOM], state[STATE], before[STATE],
      records[RECORDS * 16], pool[POOL], pool_before[POOL];
  uint64_t pool_at, pool_n;     /* what is lent to a wait, or nothing */
  unsigned char found[SOCKETS]; /* what it says of each place, by place */
  unsigned count;               /* and of how many */
  uint64_t random;
  /* The system. */
  bool open[DESCRIPTORS];
  uint64_t time;
  unsigned step;  /* how many calls this routine has made */
  int64_t last;   /* what the last one said, */
  int64_t cause;  /* and the first that failed, or 0 */
  bool there;     /* a connection is there or under way */
  uint32_t fresh; /* the descriptor that this routine was given */
  bool closes;    /* the next call has to close that */
  unsigned kind;  /* the routine */
  uint64_t endpoint, until, at, n; /* what it was asked */
  uint32_t of;                     /* the descriptor that it should use */
  unsigned given_port;
  unsigned failing; /* the call that fails, from 1, or 0 for any */
  int64_t error;
  uint32_t shut; /* the last descriptor closed */
  unsigned shuts, released;
  uint64_t release[RECORDS];
} w;
/* The model: a place has a cell and a descriptor. */
typedef struct {
  uint32_t number,
      fd; /* how far the byte is from the first block, and 1 more */
  bool begun;
} Held;
static Held model[SOCKETS];
static uint32_t routine[ROUTINES];
static unsigned long steps;
static bool seen[CODE];
static void demand(bool holds, const char *why) {
  if (!holds) {
    w.bad = why;
    longjmp(w.out, 1);
  }
}
static uint64_t any(void) {
  uint64_t x = w.random += UINT64_C(0x9e3779b97f4a7c15);
  x = (x ^ x >> 30) * UINT64_C(0xbf58476d1ce4e5b9);
  x = (x ^ x >> 27) * UINT64_C(0x94d049bb133111eb);
  return x ^ x >> 31;
}
static unsigned pick(unsigned n) { return (unsigned)(any() % n); }
/* Memory: the stack, the state, and for leave the records of buffers. What the
   slices hold is the business of the system alone. */
static unsigned char *reach(void *context, uint64_t at, bool write) {
  (void)context;
  if (at - (TOP - STACK_ROOM) < STACK_ROOM)
    return at >= w.m.reg[SP] ? &w.stack[at - (TOP - STACK_ROOM)] : NULL;
  if (at - STATE_AT < STATE)
    return &w.state[at - STATE_AT];
  if (!write && at - BASE < sizeof w.records)
    return &w.records[at - BASE];
  if (at - w.pool_at < w.pool_n)
    return &w.pool[at - w.pool_at];
  return NULL;
}
static uint64_t load(uint64_t at, unsigned bytes) {
  uint64_t v = 0;
  for (unsigned k = 0; k < bytes; k++) {
    const unsigned char *p = reach(NULL, at + k, false);
    demand(p, "the system cannot read what it is given");
    v |= (uint64_t)*p << 8 * k;
  }
  return v;
}
static void store(uint64_t at, unsigned bytes, uint64_t v) {
  for (unsigned k = 0; k < bytes; k++) {
    unsigned char *p = reach(NULL, at + k, true);
    demand(p, "the system cannot write where it is told to");
    *p = (unsigned char)(v >> 8 * k);
  }
}
static uint32_t half(unsigned at) {
  return (uint32_t)w.state[at] | (uint32_t)w.state[at + 1] << 8 |
         (uint32_t)w.state[at + 2] << 16 | (uint32_t)w.state[at + 3] << 24;
}
static void set_half(unsigned char *p, uint32_t v) {
  for (unsigned k = 0; k < 4; k++)
    p[k] = (unsigned char)(v >> 8 * k);
}
/* The errors that Linux gives, and some that only other calls have. */
static const int errors[] = {
    -11, -115, -114, -103, -32,  -104, -110, -111, -98,  -12,   -23, -24, -105,
    -1,  -13,  -99,  -101, -113, -9,   -22,  -97,  -100, -4095, -5,  -14};
enum { ERRORS = sizeof errors / sizeof *errors };
static unsigned outcome_of(int64_t error, bool lost) {
  switch (error) {
  case -11:
  case -115:
  case -114:
  case -103:
    return lost ? FAILED : AGAIN;
  case -32:
  case -104:
    return CLOSED;
  case -110:
    return EXPIRED;
  case -111:
    return REFUSED;
  case -98:
    return IN_USE;
  case -12:
  case -23:
  case -24:
  case -105:
    return EXHAUSTED;
  default:
    return FAILED;
  }
}
static bool fails(unsigned odds) {
  if (w.failing) {
    if (w.failing != w.step)
      return false;
    return true;
  }
  w.error = errors[pick(ERRORS)];
  return !pick(odds);
}
static uint32_t descriptor(void) {
  uint32_t fd = pick(3) ? pick(DESCRIPTORS) : 0;
  while (w.open[fd])
    fd = (fd + 1) % DESCRIPTORS;
  w.open[fd] = true;
  return w.fresh = fd;
}
/* An address as the system wants it: the family, then the port and the address
   with their highest byte first, then nothing. */
static void addressed(uint64_t at) {
  demand(load(at, 2) == 2, "another family");
  demand(load(at + 2, 1) == (w.endpoint >> 8 & 0xff) &&
             load(at + 3, 1) == (w.endpoint & 0xff),
         "another port");
  for (unsigned k = 0; k < 4; k++)
    demand(load(at + 4 + k, 1) == (w.endpoint >> (40 - 8 * k) & 0xff),
           "another address");
  demand(!load(at + 8, 8), "an address with more");
}
/* The place whose byte is lent to a wait and asks for something. */
static unsigned asks_for(unsigned k) {
  const uint64_t at = BASE + TABLE + model[k].number - 1 - w.pool_at;
  return model[k].number && at < w.pool_n ? w.pool_before[at] & 3 : 0;
}
/* Every place that asks is there once, for what it asks, and others are left
   out as the system wants it. */
static void polled(uint64_t at, uint32_t n) {
  unsigned wanted = 0, there = 0;
  demand(n && n <= SOCKETS, "it waits for another number");
  for (unsigned k = 0; k < SOCKETS; k++)
    wanted += asks_for(k) != 0;
  for (unsigned k = 0; k < n; k++) {
    const uint32_t fd = (uint32_t)load(at + 8 * k, 4);
    if (fd >> 31)
      continue;
    unsigned j = 0;
    while (j < SOCKETS && (!asks_for(j) || model[j].fd != fd))
      j++;
    demand(j < SOCKETS, "it waits for something else");
    const unsigned bits = asks_for(j);
    demand(load(at + 8 * k + 4, 4) == ((bits & 1) | (bits & 2) << 1),
           "it waits for something else of it");
    there++;
  }
  demand(there == wanted && there, "it does not wait for all");
}
static int64_t answered(uint64_t at, uint32_t n) {
  static const unsigned char more[] = {0, 0, 8, 16, 32, 24};
  memset(w.found, 0, sizeof w.found);
  w.count = 0;
  for (unsigned k = 0; k < n; k++) {
    const uint32_t fd = (uint32_t)load(at + 8 * k, 4);
    unsigned j = 0;
    while (j < SOCKETS && (!asks_for(j) || model[j].fd != fd))
      j++;
    if (fd >> 31 || j == SOCKETS)
      continue;
    const unsigned wants = (unsigned)load(at + 8 * k + 4, 2),
                   is = (wants & pick(8)) | more[pick(6)];
    store(at + 8 * k + 6, 2, is);
    w.found[j] =
        (unsigned char)(is & 0x38 ? asks_for(j) : (is & 1) | (is >> 1 & 2));
    w.count += is != 0;
  }
  return w.count;
}
static int64_t called(void) {
  const uint64_t *r = w.m.reg;
  const uint32_t di = (uint32_t)r[DI], si = (uint32_t)r[SI],
                 dx = (uint32_t)r[DX];
  w.step++;
  if (r[AX] == 3) {
    demand(di < DESCRIPTORS && w.open[di], "what is not open is closed");
    demand(!w.closes || di == w.fresh, "another descriptor is closed");
    w.closes = w.open[di] = false;
    w.shut = di;
    w.shuts++;
    return fails(4) ? w.error : 0;
  }
  demand(!w.closes, "a descriptor is not closed after a failure");
  const uint32_t uses = w.kind == ROUTINE_LISTEN ? w.fresh : w.of;
  switch (r[AX]) {
  case 41:
    demand(w.step == 1 &&
               (w.kind == ROUTINE_LISTEN || w.kind == ROUTINE_CONNECT),
           "a socket is made here");
    demand(di == 2 && si == 0x80801 && !dx, "another kind of socket");
    if (fails(9))
      return w.error;
    return w.of = descriptor();
  case 54:
    demand(w.kind == ROUTINE_LISTEN && w.step == 2 && di == uses && si == 1 &&
               dx == 2 && (uint32_t)r[8] == 4 && load(r[10], 4) == 1,
           "another option");
    return w.closes = fails(12), w.closes ? w.error : 0;
  case 49:
    demand(w.kind == ROUTINE_LISTEN && w.step == 3 && di == uses && dx == 16,
           "another address is taken");
    addressed(r[SI]);
    return w.closes = fails(9), w.closes ? w.error : 0;
  case 50:
    demand(w.kind == ROUTINE_LISTEN && w.step == 4 && di == uses && si == 128,
           "another listener");
    return w.closes = fails(12), w.closes ? w.error : 0;
  case 51:
    demand(w.kind == ROUTINE_LISTEN && w.step == 5 && di == uses &&
               load(r[DX], 4) == 16,
           "another name is asked for");
    if (fails(12))
      return w.closes = true, w.error;
    w.given_port =
        w.endpoint & 0xffff ? (unsigned)(w.endpoint & 0xffff) : 1 + pick(65535);
    addressed(r[SI]);
    store(r[SI] + 2, 1, w.given_port >> 8);
    store(r[SI] + 3, 1, w.given_port & 0xff);
    return 0;
  case 42: {
    static const int64_t ways[] = {0, 0, -106, -115, -114, -4};
    demand(w.kind == ROUTINE_CONNECT && di == w.of && dx == 16,
           "another connection");
    addressed(r[SI]);
    if (!fails(3))
      w.error = w.failing ? 0 : ways[pick(6)];
    for (unsigned k = 0; k < 6; k++) /* which are no failure */
      if (w.error == ways[k])
        return w.there = true, w.error;
    w.fresh = w.of;
    return w.closes = true, w.error;
  }
  case 288:
    demand(w.kind == ROUTINE_ACCEPT && di == w.of && !r[SI] && !r[DX] &&
               (uint32_t)r[10] == 0x80800,
           "another connection is accepted");
    demand(w.step == 1 || w.last == -4, "a connection is accepted twice");
    return !pick(5) ? -4 : fails(3) ? w.error : (int64_t)descriptor();
  case 0:
  case 1:
    demand(w.kind == (r[AX] ? ROUTINE_SEND : ROUTINE_RECEIVE) && di == w.of &&
               r[SI] == w.at && r[DX] == w.n,
           "other bytes");
    demand(w.step == 1 || w.last == -4, "bytes go twice");
    return !pick(5)   ? -4
           : fails(3) ? w.error
           : pick(3)  ? (int64_t)w.n
           : r[AX]    ? 1
                      : 0;
  case 228:
    demand((w.kind == ROUTINE_CLOCK
                ? w.step == 1
                : w.kind == ROUTINE_READABLE || w.kind == ROUTINE_WRITABLE ||
                      w.kind == ROUTINE_WAIT) &&
               di == 1 && (w.step == 1 || w.last == -4),
           "another clock");
    w.time += pick(4) ? pick(2000) : any() >> 5;
    if (w.time >> 62)
      w.time = pick(1000);
    store(r[SI], 8, w.time / 1000000000);
    store(r[SI] + 8, 8, w.time % 1000000000);
    return 0;
  case 271: {
    if (w.kind == ROUTINE_WAIT) {
      polled(r[DI], si);
    } else {
      demand((w.kind == ROUTINE_READABLE || w.kind == ROUTINE_WRITABLE) &&
                 si == 1,
             "another wait");
      demand(load(r[DI], 4) == w.of &&
                 load(r[DI] + 4, 2) == (w.kind == ROUTINE_READABLE ? 1 : 4),
             "it waits for something else");
    }
    demand(w.step % 2 == 0 && !r[10], "a wait without its time");
    const uint64_t left = w.until > w.time ? w.until - w.time : 0;
    demand(load(r[DX], 8) == left / 1000000000 &&
               load(r[DX] + 8, 8) == left % 1000000000,
           "it waits for another time");
    if (!pick(4))
      return -4;
    if (fails(3))
      return w.error;
    return w.kind == ROUTINE_WAIT ? answered(r[DI], si) : pick(2);
  }
  default:
    demand(false, "another system call");
    return 0;
  }
}
/* From a call to its return, with these in the first registers. */
static uint64_t runs(uint32_t at, const uint64_t with[4]) {
  uint64_t kept[16];
  for (unsigned k = 0; k < 16; k++)
    w.m.reg[k] = any();
  const uint64_t sp = TOP - 64 - 16 * pick(4) - 8;
  w.m.reg[SP] = sp;
  w.m.reg[15] = STATE_AT;
  w.m.reg[DI] = with[0];
  w.m.reg[SI] = with[1];
  w.m.reg[DX] = with[2];
  w.m.reg[CX] = with[3];
  for (unsigned k = 0; k < STACK_ROOM; k++)
    w.stack[k] = (unsigned char)any();
  store(sp, 8, BACK);
  memcpy(kept, w.m.reg, sizeof kept);
  unsigned char above[64];
  memcpy(above, w.stack + STACK_ROOM - 64, sizeof above);
  w.m.rip = at;
  w.m.valid = 0;
  w.step = w.shuts = w.released = 0;
  w.closes = false;
  w.last = w.cause = 0;
  w.there = false;
  for (unsigned count = 0; w.m.rip != BACK; count++) {
    demand(count < 20000, "it does not end");
    demand(w.m.reg[SP] >= sp - MOST, "it takes more of the stack");
    if (w.m.rip == OLD_DROP) { /* which another suite follows */
      demand(w.released < RECORDS, "more buffers are released");
      w.release[w.released++] = w.m.reg[DI];
      w.m.rip = load(w.m.reg[SP], 8);
      w.m.reg[SP] += 8;
      for (unsigned k = 0; k < 12; k++)
        if (k != BX && k != SP && k != BP)
          w.m.reg[k] = any();
      w.m.valid = 0;
      continue;
    }
    if (w.m.rip < CODE)
      seen[w.m.rip] = true;
    steps++;
    const Ran ran = emulate(&w.m);
    if (ran == STOP_SYSTEM) {
      w.last = called();
      if (w.last < 0 && !w.cause)
        w.cause = w.last;
      w.m.reg[AX] = (uint64_t)w.last;
      w.m.reg[CX] = any();
      w.m.reg[11] = any();
      w.m.valid = 0;
      continue;
    }
    demand(ran != BAD_MEMORY, "it reaches other memory");
    demand(ran != BAD_FLAGS, "it asks for a flag without a value");
    demand(ran == RAN, "it stops");
  }
  demand(w.m.reg[SP] == sp + 8, "the stack is not where it was");
  demand(!w.closes, "a descriptor is left after a failure");
  static const unsigned char keeps[] = {BX, BP, 12, 13, 14, 15};
  for (unsigned k = 0; k < sizeof keeps; k++)
    demand(w.m.reg[keeps[k]] == kept[keeps[k]], "a register is not kept");
  demand(!memcmp(above, w.stack + STACK_ROOM - 64, sizeof above),
         "the caller's stack is changed");
  return w.m.reg[AX];
}
/* The places are those of the model, whose descriptors are all that is open,
   and nothing else of the state is different. */
static void agrees(void) {
  unsigned there = 0, open = 0;
  for (unsigned k = 0; k < SOCKETS; k++) {
    const Held *p = &model[k];
    demand(half(PLACES + 8 * k + 4) == p->number, "another buffer has a place");
    if (!p->number)
      continue;
    demand(half(PLACES + 8 * k) == (p->fd | (p->begun ? BEGUN : 0)),
           "a place has another descriptor");
    demand(p->fd < DESCRIPTORS && w.open[p->fd],
           "a place has a descriptor that is not open");
    there++;
  }
  for (unsigned k = 0; k < DESCRIPTORS; k++)
    open += w.open[k];
  demand(open == there, "a descriptor is lost");
  demand(!memcmp(w.state, w.before, PLACES), "the state is changed");
}
static unsigned find(uint32_t number) {
  unsigned k = 0;
  while (k < SOCKETS && model[k].number != number)
    k++;
  return k;
}
typedef struct {
  uint64_t at, n;
  uint32_t number; /* 0 for what cannot be a cell */
} Cell;
/* One of a few bytes of a block, the first more often. */
static Cell cell_of(unsigned block) {
  static const unsigned in[] = {0, 0, 0, 0, 1, 2, 63, 1023};
  const unsigned at = in[pick(8)];
  return (Cell){BASE + TABLE + (uint64_t)block * BLOCK + at,
                1 + pick(BLOCK - at), block * BLOCK + at + 1};
}
static Cell first_of(unsigned block) {
  return (Cell){BASE + TABLE + (uint64_t)block * BLOCK, 1, block * BLOCK + 1};
}
/* Mostly one of a few, so that they meet. */
static Cell some_cell(void) {
  static const unsigned few[] = {0, 1, 2, 255, 256, 4094, 4095};
  Cell c = cell_of(few[pick(7)]);
  if (pick(8))
    return c;
  static const uint64_t beside[] = {BLOCK * (uint64_t)ALLOCS, UINT64_C(1) << 32,
                                    UINT64_MAX << 40,
                                    (uint64_t)0 - BLOCK * (uint64_t)ALLOCS};
  c.number = 0;
  if (pick(3))
    c.at += beside[pick(4)];
  else
    c.n = 0;
  return c;
}
/* The cell of a socket, if the place that is picked has one. */
static Cell with_socket(void) {
  const uint32_t number = model[pick(SOCKETS)].number;
  return number ? (Cell){BASE + TABLE + number - 1, 1, number} : some_cell();
}
static uint64_t said(unsigned outcome, uint64_t count) {
  return (uint64_t)outcome << 32 | count;
}
static uint64_t asks(unsigned what, uint64_t a, uint64_t b, uint64_t c,
                     uint64_t d) {
  w.kind = what;
  return runs(routine[what], (const uint64_t[4]){a, b, c, d});
}
static void clocks(void) {
  const uint64_t is = asks(ROUTINE_CLOCK, any(), any(), any(), any());
  demand(is == w.time && w.step == 1, "another time");
}
static void opens(bool listens) {
  const Cell c = some_cell();
  static const uint64_t some[] = {0, UINT64_C(0x7f0000010000), 0xffff,
                                  UINT64_C(0xffffffff0000), 0x1234};
  w.endpoint = pick(3) ? any() >> 16 : some[pick(5)];
  const bool named = pick(12);
  if (!named)
    w.endpoint |= UINT64_C(1) << (48 + pick(16));
  unsigned k = c.number ? find(c.number) : SOCKETS;
  const bool there = k < SOCKETS, begun = there && model[k].begun;
  if (!there)
    k = find(0);
  w.of = begun ? model[k].fd : UINT32_MAX;
  /* The first call of a second attempt is not that for a socket. */
  const uint64_t is = asks(listens ? ROUTINE_LISTEN : ROUTINE_CONNECT,
                           w.endpoint, c.at, c.n, any());
  const unsigned refused = !named || !c.number                     ? INVALID
                           : there && (listens || !model[k].begun) ? BUSY
                           : k == SOCKETS                          ? EXHAUSTED
                                                                   : 0;
  if (refused) {
    demand(is == said(refused, 0) && !w.step, "a refusal is another one");
  } else if (w.shuts || (w.step == 1 && !begun)) {
    /* What failed before the end, or the socket was not to be had. */
    demand(w.shuts == (w.step > 1 || begun) && w.cause && !w.there &&
               is == said(outcome_of(w.cause, true), 0),
           "a failure says something else");
    model[k] = (Held){0};
  } else if (listens) {
    demand(w.step == 5 && is == w.given_port, "a listener has another port");
    model[k] = (Held){c.number, w.fresh, false};
  } else {
    const bool waits = w.last == -115 || w.last == -114 || w.last == -4;
    demand(w.step == (begun ? 1 : 2) && is == said(waits ? AGAIN : FINE, 0),
           "a connection says something else");
    model[k] = (Held){c.number, w.of, waits};
  }
}
/* The error that a call of the way through listen or connect gives. */
static void failures(void) {
  for (unsigned what = 0; what < 2; what++)
    for (unsigned call = 1; call <= (what ? 2 : 5); call++)
      for (unsigned e = 0; e < ERRORS; e++) {
        const Cell c = first_of(7);
        w.failing = call;
        w.error = errors[e];
        w.endpoint = UINT64_C(0x01020304a1b2);
        const uint64_t is = asks(what ? ROUTINE_CONNECT : ROUTINE_LISTEN,
                                 w.endpoint, c.at, c.n, 0);
        w.failing = 0;
        if (what && call == 2 && (errors[e] == -115 || errors[e] == -114)) {
          demand(is == said(AGAIN, 0), "a beginning is a failure");
          const uint32_t fd = half(PLACES + 8 * find(0)) & ~BEGUN;
          demand(fd < DESCRIPTORS && w.open[fd], "it has no descriptor");
          w.open[fd] = false;
          memset(w.state + PLACES + 8 * find(0), 0, 8);
          continue;
        }
        demand(is == said(outcome_of(errors[e], true), 0) &&
                   w.shuts == (call > 1),
               "a failure says something else");
        agrees();
      }
}
static void accepts(void) {
  const Cell from = pick(3) ? with_socket() : some_cell(), c = some_cell();
  const unsigned k = from.number ? find(from.number) : SOCKETS, to = find(0);
  w.of = k < SOCKETS ? model[k].fd : UINT32_MAX;
  const uint64_t is = asks(ROUTINE_ACCEPT, from.at, from.n, c.at, c.n);
  const unsigned refused = !from.number               ? INVALID
                           : k == SOCKETS             ? MISSING
                           : !c.number                ? INVALID
                           : find(c.number) < SOCKETS ? BUSY
                           : to == SOCKETS            ? EXHAUSTED
                                                      : 0;
  if (refused) {
    demand(is == said(refused, 0) && !w.step, "a refusal is another one");
  } else if (w.last < 0) {
    demand(w.last != -4 && is == said(outcome_of(w.last, false), 0),
           "another failure");
  } else {
    demand(!is, "a connection says something else");
    model[to] = (Held){c.number, w.fresh, false};
  }
}
static void moves(bool sends) {
  const Cell c = pick(3) ? with_socket() : some_cell();
  static const uint64_t sizes[] = {
      0, 1, 7, 1024, UINT32_C(1) << 30, UINT64_C(1) << 31, UINT32_MAX - 1};
  const unsigned k = c.number ? find(c.number) : SOCKETS;
  w.of = k < SOCKETS ? model[k].fd : UINT32_MAX;
  w.at = DATA + pick(99);
  w.n = sizes[pick(7)];
  const uint64_t is =
      asks(sends ? ROUTINE_SEND : ROUTINE_RECEIVE, c.at, c.n, w.at, w.n);
  if (!c.number || k == SOCKETS || !w.n)
    demand(!w.step && is == said(!c.number      ? INVALID
                                 : k == SOCKETS ? MISSING
                                                : FINE,
                                 0),
           "a refusal is another one");
  else
    demand(w.step && w.last != -4 &&
               is == (w.last < 0 ? said(outcome_of(w.last, false), 0)
                                 : (uint64_t)w.last),
           "another number of bytes");
}
static void waits(bool sends) {
  const Cell c = pick(3) ? with_socket() : some_cell();
  static const uint64_t later[] = {
      0, 1, 999999999, 1000000000, 1000000001, UINT64_C(5000000000)};
  const unsigned k = c.number ? find(c.number) : SOCKETS;
  w.of = k < SOCKETS ? model[k].fd : UINT32_MAX;
  w.until = pick(4)   ? w.time + later[pick(6)] + pick(3000)
            : pick(2) ? UINT64_MAX - pick(2)
                      : pick(2);
  const uint64_t is = asks(sends ? ROUTINE_WRITABLE : ROUTINE_READABLE, w.until,
                           c.at, c.n, any());
  if (!c.number || k == SOCKETS)
    demand(!w.step && is == said(c.number ? MISSING : INVALID, 0),
           "a refusal is another one");
  else
    demand(w.step && w.step % 2 == 0 && w.last != -4 &&
               is == said(w.last < 0 ? outcome_of(w.last, false)
                          : w.last   ? FINE
                                     : EXPIRED,
                          0),
           "a wait ends in something else");
}
/* A wait for all in one slice of cells. */
static void awaits(void) {
  static const uint64_t later[] = {0, 1, 999999999, 1000000001};
  Cell c = some_cell();
  c.n = c.n ? 1 + pick(POOL) : 0;
  if (c.number && (c.number - 1) % BLOCK + c.n > BLOCK)
    c.n = 1;
  for (unsigned k = 0; k < POOL; k++)
    w.pool_before[k] = (unsigned char)(pick(4) ? pick(4) : any());
  memcpy(w.pool, w.pool_before, POOL);
  w.pool_at = c.at;
  w.pool_n = c.number ? c.n : 0;
  unsigned wanted = 0;
  for (unsigned k = 0; k < SOCKETS; k++)
    wanted += asks_for(k) != 0;
  w.until = pick(4) ? w.time + later[pick(4)] + pick(3000) : UINT64_MAX;
  const uint64_t is = asks(ROUTINE_WAIT, w.until, c.at, c.n, any());
  if (!c.number || !wanted) {
    demand(!w.step && is == said(c.number ? MISSING : INVALID, 0),
           "a refusal is another one");
  } else {
    demand(w.step && w.step % 2 == 0 && w.last != -4 &&
               is == (w.last < 0 ? said(outcome_of(w.last, false), 0)
                      : w.last   ? w.count
                                 : said(EXPIRED, 0)),
           "a wait ends in something else");
    /* However the time is said to have passed. */
    const bool told = w.last >= 0 || outcome_of(w.last, false) == EXPIRED;
    for (unsigned k = 0; k < SOCKETS && told; k++) {
      const uint64_t at = BASE + TABLE + model[k].number - 1 - w.pool_at;
      if (asks_for(k))
        demand(w.pool[at] == (w.last > 0 ? w.found[k] : 0),
               "a cell is told something else"),
            w.pool_before[at] = w.pool[at];
    }
  }
  demand(!memcmp(w.pool, w.pool_before, POOL), "another cell is changed");
  w.pool_n = 0;
}
static void shuts(void) {
  const Cell c = some_cell();
  const unsigned k = c.number ? find(c.number) : SOCKETS;
  const uint64_t is = asks(ROUTINE_CLOSE, c.at, c.n, any(), any());
  if (!c.number || k == SOCKETS) {
    demand(!w.step && is == said(c.number ? MISSING : INVALID, 0),
           "a refusal is another one");
    return;
  }
  demand(w.step == 1 && w.shuts == 1 && w.shut == model[k].fd &&
             is == said(w.last ? FAILED : FINE, 0),
         "another socket is closed");
  model[k] = (Held){0};
}
/* The sockets of the block that a cell begins. */
static unsigned held_by(const Cell *c, bool ends) {
  unsigned n = 0;
  for (unsigned k = 0; k < SOCKETS; k++)
    if (c->number && model[k].number &&
        (model[k].number - 1) / BLOCK == (c->number - 1) / BLOCK) {
      n++;
      if (ends)
        model[k] = (Held){0};
    }
  return n;
}
static void ends_buffer(const Cell *c, unsigned calls) {
  demand(w.shuts == calls, "sockets are closed in another number");
  held_by(c, true);
}
/* The length of a buffer that is released is not known there, and one that has
   no block of its own can have no socket. */
static void drops(void) {
  static const unsigned few[] = {0, 1, 2, 255, 256, 4094, 4095};
  Cell real = first_of(few[pick(7)]);
  if (!pick(6)) { /* one with a mapping of its own */
    real.at += 8 * BLOCK * (uint64_t)ALLOCS;
    real.number = 0;
  }
  const unsigned count = held_by(&real, false);
  asks(ROUTINE_DROP, real.at, any(), any(), any());
  demand(w.released == 1 && w.release[0] == real.at,
         "another buffer is released");
  ends_buffer(&real, count);
}
/* A region with some buffers ends, within one with others. */
static void ends_region(void) {
  enum { TOP_RECORD = 0x1c, DEPTH = 0x20, MARKS = 0x28 };
  const unsigned outer = pick(3), count = pick(RECORDS - 3),
                 depth = 1 + pick(3);
  Cell cells[RECORDS];
  uint32_t top = 0;
  memcpy(w.before, w.state, STATE);
  for (unsigned k = 0; k < outer + count; k++) {
    if (k == outer)
      set_half(w.state + MARKS + 4 * (depth - 1), top);
    cells[k] = first_of(k * 3 % 8);
    unsigned char *r = w.records + 16 * (size_t)(k * 5 % RECORDS);
    set_half(r, (uint32_t)cells[k].at);
    set_half(r + 4, (uint32_t)(cells[k].at >> 32));
    set_half(r + 12, top);
    top = k * 5 % RECORDS + 1;
  }
  if (!count)
    set_half(w.state + MARKS + 4 * (depth - 1), top);
  set_half(w.state + TOP_RECORD, top);
  set_half(w.state + DEPTH, depth);
  unsigned calls = 0;
  for (unsigned k = outer; k < outer + count; k++)
    calls += held_by(&cells[k], false);
  asks(ROUTINE_LEAVE, any(), any(), any(), any());
  demand(w.released == count, "other buffers are released");
  for (unsigned k = 0; k < count; k++)
    demand(w.release[k] == cells[outer + count - 1 - k].at,
           "the last buffer is not released first");
  demand(half(DEPTH) == depth - 1 &&
             half(TOP_RECORD) == half(MARKS + 4 * (depth - 1)),
         "a region is open after its end");
  for (unsigned k = 0; k < count; k++) {
    demand(w.shuts == calls, "sockets are closed in another number");
    ends_buffer(&cells[outer + k], calls);
  }
  memcpy(w.state, w.before, PLACES);
}
/* The end of a region that nobody opened stops the process. */
static void misuse(void) {
  enum { DEPTH = 0x20 };
  for (unsigned k = 0; k < 16; k++)
    w.m.reg[k] = any();
  w.m.reg[SP] = TOP - 64;
  w.m.reg[15] = STATE_AT;
  set_half(w.state + DEPTH, 0);
  w.m.rip = routine[ROUTINE_LEAVE];
  Ran ran = RAN;
  for (unsigned k = 0; ran == RAN && k < 3; k++) {
    seen[w.m.rip] = true;
    ran = emulate(&w.m);
  }
  demand(ran == STOP_TRAP, "a region ends that is not open");
}
static void begin(void) {
  memset(&w.state, 0xb7, sizeof w.state);
  memset(w.state + PLACES, 0, STATE - PLACES);
  set_half(w.state, (uint32_t)BASE);
  set_half(w.state + 4, (uint32_t)(BASE >> 32));
  memcpy(w.before, w.state, STATE);
  memset(model, 0, sizeof model);
  memset(w.open, 0, sizeof w.open);
  w.time = 12345678901;
  w.failing = 0;
}
/* All of it. NULL, or what was wrong. */
static const char *all(unsigned rounds) {
  w.bad = NULL;
  w.random = 3;
  if (setjmp(w.out))
    return w.bad;
  begin();
  failures();
  misuse();
  for (unsigned k = 0; k < rounds; k++) {
    if (k % 400 == 0) { /* every place but one or two is taken */
      begin();
      for (unsigned j = 0; k % 800 && j < SOCKETS - 1 - k / 800 % 2; j++) {
        const uint32_t fd = descriptor();
        /* As one buffer for a wait, or where nothing else looks. */
        const uint32_t number = (k / 400 % 4 == 1 ? 1u : 7u) * BLOCK + 1 + j;
        model[j] = (Held){number, fd, false};
        set_half(w.state + PLACES + 8 * j, fd);
        set_half(w.state + PLACES + 8 * j + 4, number);
      }
    }
    memcpy(w.before, w.state, STATE);
    switch (pick(15)) {
    case 0:
      clocks();
      break;
    case 1:
    case 2:
      opens(true);
      break;
    case 3:
    case 4:
    case 5:
      opens(false);
      break;
    case 6:
      accepts();
      break;
    case 7:
      moves(false);
      break;
    case 8:
      moves(true);
      break;
    case 9:
      waits(pick(2));
      break;
    case 10:
      shuts();
      break;
    case 11:
      drops();
      break;
    case 12:
    case 13:
      awaits();
      break;
    default:
      ends_region();
    }
    agrees();
  }
  return NULL;
}
static unsigned char bytes[CODE];
static size_t size;
static unsigned failed;
static unsigned long changes, unnoticed;
static void attempt(size_t at, unsigned length, char what, unsigned which) {
  if (!memcmp(w.code + at, bytes + at, length))
    return;
  changes++;
  if (!same_instruction(w.code + at, bytes + at, length)) {
    char name[8];
    snprintf(name, sizeof name, "%c%u", what, which);
    const char *wrong = all(12000);
    const bool known = is_excused(at, name);
    unnoticed += !wrong;
    if (!wrong != known) {
      fprintf(stderr, "%03zx %s: %s\n", at, name,
              wrong ? wrong : "nothing notices it");
      failed++;
    }
  }
  memcpy(w.code + at, bytes + at, length);
}
static void adjust(size_t at, unsigned n, unsigned by) {
  for (unsigned k = 0; k < n; k++) {
    by += w.code[at + k];
    w.code[at + k] = (unsigned char)by;
    by >>= 8;
  }
}
/* n: nothing is left, c and o: a constant or an offset is one less or more, q:
   another condition, which is the opposite for 1. */
static void change_all(size_t from, size_t to) {
  for (size_t at = from; at < to;) {
    const Form s = form_at(bytes, size, at);
    if (!s.length) {
      fprintf(stderr, "no instruction at %zx\n", at);
      exit(1);
    }
    memset(w.code + at, 0x90, s.length);
    attempt(at, s.length, 'n', 0);
    for (unsigned k = 0; k < 2; k++) {
      const unsigned by = k ? 1 : UINT32_MAX;
      adjust(at + s.immediate, s.immediates, by);
      attempt(at, s.length, 'c', k);
      adjust(at + s.displacement, s.displacements, by);
      attempt(at, s.length, 'o', k);
    }
    for (unsigned k = 1; k < 16 && s.conditional; k++) {
      w.code[at + s.opcode] ^= (unsigned char)k;
      attempt(at, s.length, 'q', k);
    }
    at += s.length;
  }
}
static size_t runtime_of(bool network, bool files, Mode mode,
                         unsigned char to[CODE], uint32_t found[ROUTINES]) {
  Code c = {0};
  uint32_t entry = 0;
  const Needs needs = {true, true, mode, true, files, network, false};
  if (!x64_runtime(&c, needs, OS_LINUX, 0, &entry, found) || entry ||
      c.size > CODE) {
    fprintf(stderr, "the runtime has another form\n");
    exit(1);
  }
  memcpy(to, c.text, c.size);
  size_t n = c.size;
  Kept kept;
  if (!unkept(to, &n, &kept)) {
    fprintf(stderr, "the runtime does not keep its mappings\n");
    exit(1);
  }
  free(c.text);
  free(c.links);
  return n;
}
/* The start of a process and what follows the part of sockets are those of the
   runtime without them, but for two constants: how much of the stack the state
   takes and how many times eight bytes are cleared. */
static bool nested(bool files, Mode mode, size_t *from, size_t *to) {
  enum { ENTRY = 84, OLD = 0x40, ROOM_AT = 12, TIMES_AT = 23 };
  static unsigned char with[CODE], without[CODE];
  uint32_t a[ROUTINES] = {0}, b[ROUTINES] = {0};
  const size_t n = runtime_of(true, files, mode, with, a),
               m = runtime_of(false, files, mode, without, b);
  *from = a[ROUTINE_LEAVE];
  *to = *from + (n - m);
  if (n <= m || with[ROOM_AT] != 0x30 || with[ROOM_AT + 1] != 3 ||
      without[ROOM_AT] != 0x30 || without[ROOM_AT + 1] != 1 ||
      with[TIMES_AT] != STATE / 8 || without[TIMES_AT] != PLACES / 8)
    return false;
  with[ROOM_AT + 1] = without[ROOM_AT + 1];
  with[TIMES_AT] = without[TIMES_AT];
  if (memcmp(with, without, *from) ||
      memcmp(with + *to, without + *from, m - *from))
    return false;
  for (unsigned k = 0; k < ROUTINES; k++) {
    if (k == ROUTINE_RETURN) {
      if (a[k] || b[k]) /* only a library has one */
        return false;
    } else if (k == ROUTINE_LEAVE || k == ROUTINE_DROP) {
      if (a[k] < *from || a[k] >= *to || b[k] >= *from)
        return false;
    } else if (k >= ROUTINE_CLOCK) {
      if (a[k] < *from || a[k] >= *to || b[k])
        return false;
    } else if (a[k] != b[k] + (b[k] >= *from ? *to - *from : 0)) {
      return false;
    }
  }
  return b[ROUTINE_DROP] == OLD_DROP;
}
/* Its arguments say which of how many parts of the instructions to change. */
int main(int argc, char **argv) {
  const unsigned part = argc == 3 ? (unsigned)strtoul(argv[1], NULL, 10) : 0,
                 parts = argc == 3 ? (unsigned)strtoul(argv[2], NULL, 10) : 1;
  size_t from = 0, to = 0;
  if (part >= parts)
    return 2;
  for (unsigned k = 0; k < 4; k++)
    if (!nested(k & 1, k & 2 ? MODE_APPLICATION : MODE_RESULT, &from, &to)) {
      fprintf(stderr, "a runtime is not the other one with sockets\n");
      return 1;
    }
  size = runtime_of(true, true, MODE_RESULT, bytes, routine);
  memcpy(w.code, bytes, size);
  w.m = (Emulated){.code = w.code, .size = size, .reach = reach};
  const char *wrong = all(60000);
  if (wrong) {
    fprintf(stderr, "%s at %" PRIx64 " in routine %u after %u calls\n", wrong,
            w.m.rip, w.kind, w.step);
    return 1;
  }
  unsigned instructions = 0;
  for (size_t at = from; at < to; instructions++) {
    if (!seen[at])
      printf("never run: %zx\n", at);
    at += form_at(bytes, size, at).length;
  }
  printf("%zu bytes, %u instructions, %lu steps\n", to - from, instructions,
         steps);
  fflush(stdout);
  size_t first = 0, past = 0;
  unsigned number = 0;
  for (size_t at = from; at < to; number++) {
    if (number == instructions * part / parts)
      first = at;
    at += form_at(bytes, size, at).length;
    if (number + 1 == instructions * (part + 1) / parts)
      past = at;
  }
  change_all(first, past);
  failed += excuses_left(first, past);
  printf("changes: %lu, not noticed and excused: %lu\n", changes, unnoticed);
  return failed != 0;
}
