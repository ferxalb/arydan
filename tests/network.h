/* Sockets for tests, next to the streams of stream.h and the files of access.h:
   a network that answers as a number decides and writes down in the same record
   what it was asked and what it gave. It also keeps account of which places
   have a socket and refuses to be asked anything that its contract rules out,
   so a socket that is used after its end, closed twice or left is seen. */
#ifndef TEST_NETWORK_H
#define TEST_NETWORK_H
#include "stream.h"
typedef struct {
  Script *s;
  bool open[SOCKETS], begun[SOCKETS];
  unsigned opened, closed;
  uint64_t time;
  const char *wrong; /* the first thing that no caller may do */
} Wire;
enum { /* the heads of the record. 0 to 4 are the streams and files */
       WIRE_NOW = 5,
       WIRE_LISTEN,
       WIRE_CONNECT,
       WIRE_ACCEPT,
       WIRE_RECEIVE,
       WIRE_SEND,
       WIRE_WAIT,
       WIRE_CLOSE
};
static inline void wire_must(Wire *w, bool holds, const char *what) {
  if (!holds && !w->wrong)
    w->wrong = what;
}
static inline void wire_head(Wire *w, unsigned char what, unsigned place,
                             uint64_t with) {
  stream_head(w->s, what, place);
  stream_note(w->s, &with, sizeof with);
}
static inline bool wire_has(const Wire *w, unsigned place) {
  return place < SOCKETS && w->open[place];
}
/* An outcome that is not NET_OK, or that, for most requests. */
static inline NetOutcome wire_outcome(uint64_t x, bool may_wait) {
  static const NetOutcome other[] = {NET_CLOSED, NET_EXPIRED,   NET_REFUSED,
                                     NET_IN_USE, NET_EXHAUSTED, NET_FAILED};
  if (x % 4)
    return NET_OK;
  return may_wait && x >> 2 & 1 ? NET_AGAIN : other[(x >> 3) % 6];
}
static inline uint64_t wire_now(void *context) {
  Wire *w = context;
  w->time += stream_mixed(w->s->seed * 5 + w->s->calls++) % 1000000;
  wire_head(w, WIRE_NOW, 0, w->time);
  return w->time;
}
static inline NetAnswer wire_listen(void *context, unsigned place,
                                    uint64_t endpoint) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  wire_must(w, place < SOCKETS && !w->open[place], "a place is taken twice");
  wire_must(w, !(endpoint >> 48), "a listener has no address");
  wire_head(w, WIRE_LISTEN, place, endpoint);
  const NetOutcome said = wire_outcome(x, false);
  if (said != NET_OK)
    return (NetAnswer){said, 0};
  w->open[place] = true;
  w->opened++;
  return (NetAnswer){NET_OK, (uint16_t)endpoint ? (uint16_t)endpoint
                                                : 1 + (x >> 8) % 65535};
}
static inline NetAnswer wire_connect(void *context, unsigned place,
                                     uint64_t endpoint, bool begun) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  wire_must(
      w, place < SOCKETS && w->open[place] == begun && w->begun[place] == begun,
      "a connection is asked after that nobody began");
  wire_must(w, !(endpoint >> 48), "a connection has no address");
  wire_head(w, WIRE_CONNECT, place, endpoint);
  const NetOutcome said = wire_outcome(x, true);
  const bool there = said == NET_OK || said == NET_AGAIN;
  w->opened += there && !begun;
  w->closed += !there && begun;
  w->open[place] = there;
  w->begun[place] = said == NET_AGAIN;
  return (NetAnswer){said, 0};
}
static inline NetAnswer wire_accept(void *context, unsigned listener,
                                    unsigned place) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  wire_must(w, wire_has(w, listener), "a place without a socket accepts");
  wire_must(w, place < SOCKETS && !w->open[place], "a place is taken twice");
  wire_head(w, WIRE_ACCEPT, listener, place);
  const NetOutcome said = wire_outcome(x, true);
  if (said == NET_OK) {
    w->open[place] = true;
    w->opened++;
  }
  return (NetAnswer){said, 0};
}
static inline unsigned char wire_byte(uint64_t seed, unsigned call,
                                      uint64_t at) {
  return (unsigned char)(stream_mixed(seed * 9 + call * 1000 + at) >> 5);
}
static inline NetAnswer wire_receive(void *context, unsigned place,
                                     unsigned char *to, size_t n) {
  Wire *w = context;
  const unsigned call = w->s->calls++;
  const uint64_t x = stream_mixed(w->s->seed * 5 + call);
  wire_must(w, wire_has(w, place), "a place without a socket receives");
  wire_must(w, n > 0, "nothing is asked for");
  wire_head(w, WIRE_RECEIVE, place, n);
  const NetOutcome said = wire_outcome(x, true);
  if (said != NET_OK)
    return (NetAnswer){said, 0};
  const uint64_t moved = x >> 8 & 1 ? n : (x >> 9) % (n + 1);
  for (uint64_t k = 0; k < moved; k++)
    to[k] = wire_byte(w->s->seed, call, k);
  return (NetAnswer){NET_OK, moved};
}
static inline NetAnswer wire_send(void *context, unsigned place,
                                  const unsigned char *from, size_t n) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  wire_must(w, wire_has(w, place), "a place without a socket sends");
  wire_must(w, n > 0, "nothing is offered");
  wire_head(w, WIRE_SEND, place, n);
  stream_note(w->s, from, n);
  const NetOutcome said = wire_outcome(x, true);
  return (NetAnswer){said, said != NET_OK ? 0
                           : x >> 8 & 1   ? n
                                          : 1 + (x >> 9) % n};
}
static inline NetAnswer wire_wait(void *context, NetAsk *asked, unsigned n,
                                  uint64_t deadline) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  uint64_t ready = 0;
  wire_must(w, n > 0 && n <= SOCKETS, "nothing is waited for");
  wire_head(w, WIRE_WAIT, n, deadline);
  for (unsigned k = 0; k < n; k++) {
    wire_must(w, wire_has(w, asked[k].place), "a place without a socket waits");
    wire_must(w, !k || asked[k].place > asked[k - 1].place,
              "a place waits twice");
    wire_must(w, asked[k].wants && asked[k].wants < 4 && !asked[k].ready,
              "a wait for nothing");
    const unsigned char one[] = {(unsigned char)asked[k].place, asked[k].wants};
    stream_note(w->s, one, sizeof one);
  }
  if (x % 3 == 0)
    return (NetAnswer){x >> 2 & 7 ? NET_EXPIRED : NET_FAILED, 0};
  for (unsigned k = 0; k < n; k++) {
    asked[k].ready = asked[k].wants & (unsigned char)(stream_mixed(x + k) >> 7);
    if (k == n - 1 && !ready)
      asked[k].ready = asked[k].wants;
    ready += asked[k].ready != 0;
  }
  return (NetAnswer){NET_OK, ready};
}
static inline NetAnswer wire_close(void *context, unsigned place) {
  Wire *w = context;
  const uint64_t x = stream_mixed(w->s->seed * 5 + w->s->calls++);
  wire_must(w, wire_has(w, place), "a socket is closed twice");
  wire_head(w, WIRE_CLOSE, place, 0);
  if (place < SOCKETS)
    w->open[place] = w->begun[place] = false;
  w->closed++;
  return (NetAnswer){x % 8 ? NET_OK : NET_FAILED, 0};
}
static inline Net wire_net(Wire *w) {
  return (Net){w,           wire_now,     wire_listen, wire_connect,
               wire_accept, wire_receive, wire_send,   wire_wait,
               wire_close};
}
#endif
