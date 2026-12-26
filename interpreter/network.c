/* The interpreter's sockets. A socket belongs to a byte of a buffer, the first
   of its cell, and has a place here that the host knows by number. It ends with
   the buffer, however that ends. What a host answers is checked like other
   input. */
#include "machine.h"
static uint64_t outcome(NetOutcome what, uint64_t count) {
  return (uint64_t)what << OUTCOME_SHIFT | count;
}
/* How far a byte is from the first of a buffer. It is one of the buffer, whose
   elements are bytes, if that is less than its length. */
static uintptr_t within(const Ref *buffer, const void *byte) {
  return (uintptr_t)byte - (uintptr_t)buffer->cells;
}
/* The length of the live buffer that has a byte, or 0. Only the registers and
   the open regions know what lives. */
static uint64_t buffer_of(const Machine *m, const void *byte) {
  const IR *p = m->p;
  for (unsigned k = 0; k < m->top; k++)
    if (within(&m->held[k], byte) < m->held[k].n)
      return m->held[k].n;
  for (unsigned k = 0; k < m->parts; k++)
    if (within(&m->part[k], byte) < m->part[k].n)
      return m->part[k].n;
  for (unsigned j = 0; j < p->count; j++)
    if (p->ins[j].type == HEAP && within(&m->r[j], byte) < m->r[j].n)
      return m->r[j].n;
  return 0;
}
/* A cell is not empty, and in a buffer that is not larger than one with sockets
   may be. */
static bool is_cell(const Machine *m, const Ref *cell) {
  if (!cell->n)
    return false;
  const uint64_t n = buffer_of(m, cell->cells);
  return n && n <= SOCKET_BYTES;
}
/* The place of the socket of a cell, or of none, which is a free one. */
static unsigned place_of(const Machine *m, const void *cells) {
  unsigned k = 0;
  while (k < SOCKETS && m->socket[k].cell != cells)
    k++;
  return k;
}
static bool among(NetOutcome said, uint32_t these) {
  return (unsigned)said <= NET_FAILED && these >> said & 1;
}
#define ONE(what) (UINT32_C(1) << (what))
enum {
  ANY_FAILURE = ONE(NET_AGAIN) | ONE(NET_CLOSED) | ONE(NET_EXPIRED) |
                ONE(NET_REFUSED) | ONE(NET_IN_USE) | ONE(NET_EXHAUSTED) |
                ONE(NET_FAILED)
};
/* Opens into a free place, or asks after a connection that was begun. */
static uint64_t opened(Machine *m, const Net *net, unsigned op,
                       uint64_t endpoint, const Ref *cell) {
  enum { PORT_BITS = 16, ADDRESS_BITS = 32 };
  if (!is_cell(m, cell) || endpoint >> (PORT_BITS + ADDRESS_BITS))
    return outcome(NET_INVALID, 0);
  unsigned k = place_of(m, cell->cells);
  const bool there = k < SOCKETS;
  if (there && (op != NET_CONNECT || !m->socket[k].begun))
    return outcome(NET_BUSY, 0);
  if (!there && (k = place_of(m, NULL)) == SOCKETS)
    return outcome(NET_EXHAUSTED, 0);
  const NetAnswer said = op == NET_LISTEN
                             ? net->listen(net->context, k, endpoint)
                             : net->connect(net->context, k, endpoint, there);
  const bool listens = op == NET_LISTEN,
             sound = said.outcome == NET_OK
                         ? listens ? said.count - 1 < UINT16_MAX : !said.count
                         : !said.count && among(said.outcome, ANY_FAILURE),
             begun = !listens && said.outcome == NET_AGAIN;
  /* A host at fault may have left a socket there. */
  if (!sound && (said.outcome == NET_OK || begun))
    net->close(net->context, k);
  m->socket[k] = sound && (said.outcome == NET_OK || begun)
                     ? (Socket){cell->cells, begun}
                     : (Socket){NULL, false};
  return sound ? outcome(said.outcome, said.count) : outcome(NET_FAILED, 0);
}
static uint64_t accepted(Machine *m, const Net *net, unsigned listener,
                         const Ref *cell) {
  if (!is_cell(m, cell))
    return outcome(NET_INVALID, 0);
  if (place_of(m, cell->cells) < SOCKETS)
    return outcome(NET_BUSY, 0);
  const unsigned k = place_of(m, NULL);
  if (k == SOCKETS)
    return outcome(NET_EXHAUSTED, 0);
  const NetAnswer said = net->accept(net->context, listener, k);
  if (said.count ||
      (said.outcome != NET_OK && !among(said.outcome, ANY_FAILURE))) {
    if (said.outcome == NET_OK)
      net->close(net->context, k);
    return outcome(NET_FAILED, 0);
  }
  if (said.outcome == NET_OK)
    m->socket[k].cell = cell->cells;
  return outcome(said.outcome, 0);
}
static uint64_t moved(NetAnswer said, uint64_t n) {
  if (said.outcome == NET_OK ? said.count > n
                             : said.count || !among(said.outcome, ANY_FAILURE))
    return outcome(NET_FAILED, 0);
  return outcome(said.outcome, said.count);
}
/* Closes the socket of a place. The place is free after that, whatever the host
   says, which is not asked again. */
static uint64_t closed(Machine *m, const Net *net, unsigned k) {
  m->socket[k] = (Socket){NULL, false};
  const NetAnswer said = net->close(net->context, k);
  return outcome(said.outcome == NET_OK && !said.count ? NET_OK : NET_FAILED,
                 0);
}
/* What every buffer goes through that is released in a program with sockets. */
void close_sockets(Machine *m, const Ref *gone) {
  for (unsigned k = 0; k < SOCKETS; k++)
    if (m->socket[k].cell && within(gone, m->socket[k].cell) < gone->n)
      closed(m, m->run->grants->net, k);
}
/* Whether a wait ended as it may: nothing is ready that was not wanted, and as
   many are as it says. */
static NetAnswer waited(const Net *net, NetAsk *asked, unsigned n,
                        uint64_t deadline) {
  const NetAnswer said = net->wait(net->context, asked, n, deadline);
  uint64_t ready = 0;
  bool sound = true;
  for (unsigned k = 0; k < n; k++) {
    ready += asked[k].ready != 0;
    sound = sound && !(asked[k].ready & ~asked[k].wants);
  }
  if (said.outcome == NET_OK)
    sound = sound && ready && said.count == ready;
  else if (said.outcome == NET_EXPIRED)
    sound = !ready && !said.count;
  else
    sound = !said.count && among(said.outcome, ANY_FAILURE);
  return sound ? said : (NetAnswer){NET_FAILED, 0};
}
/* A wait for every socket whose byte is in the slice and asks for something. */
static uint64_t awaited(const Machine *m, const Net *net, const Ref *cells,
                        uint64_t deadline) {
  if (!is_cell(m, cells))
    return outcome(NET_INVALID, 0);
  NetAsk asked[SOCKETS];
  unsigned char *byte[SOCKETS];
  unsigned n = 0;
  for (unsigned k = 0; k < SOCKETS; k++) {
    const uintptr_t at = within(cells, m->socket[k].cell);
    if (!m->socket[k].cell || at >= cells->n)
      continue;
    byte[n] = (unsigned char *)cells->cells + at;
    const unsigned char wants =
        (unsigned char)(*byte[n] & (NET_TO_RECEIVE | NET_TO_SEND));
    if (wants)
      asked[n++] = (NetAsk){k, wants, 0};
  }
  if (!n)
    return outcome(NET_MISSING, 0);
  const NetAnswer said = waited(net, asked, n, deadline);
  if (said.outcome == NET_OK || said.outcome == NET_EXPIRED)
    for (unsigned k = 0; k < n; k++)
      *byte[k] = asked[k].ready;
  return outcome(said.outcome, said.count);
}
/* An operation on the socket that a cell has. */
static uint64_t reached(Machine *m, const Net *net, const Inst *i,
                        const Ref *cell, const Ref *bytes, uint64_t deadline) {
  if (!is_cell(m, cell))
    return outcome(NET_INVALID, 0);
  const unsigned k = place_of(m, cell->cells);
  if (k == SOCKETS)
    return outcome(NET_MISSING, 0);
  const size_t n = bytes ? (size_t)bytes->n : 0;
  switch (i->op) {
  case NET_ACCEPT:
    return accepted(m, net, k, bytes);
  case NET_RECEIVE:
    return n ? moved(net->receive(net->context, k, bytes->cells, n), n) : 0;
  case NET_SEND:
    return n ? moved(net->send(net->context, k, bytes->cells, n), n) : 0;
  case NET_CLOSE:
    return closed(m, net, k);
  default: {
    NetAsk one = {k, i->op == NET_WRITABLE ? NET_TO_SEND : NET_TO_RECEIVE, 0};
    return outcome(waited(net, &one, 1, deadline).outcome, 0);
  }
  }
}
bool host_network(Machine *m, const Inst *i, unsigned at) {
  const Net *net = m->run->grants->net;
  if (i->op == CLOCK) {
    m->v[at] = net->now(net->context);
    return true;
  }
  const Ref *last = i->n > 1 ? &m->r[i->arg[1]] : NULL;
  /* What is offered is paid for before the host is asked. */
  const bool pays =
      i->op == NET_WAIT || i->op == NET_RECEIVE || i->op == NET_SEND;
  if (pays && !spend(m, last->n / 8 + (last->n % 8 != 0), i->at))
    return false;
  if (i->op >= NET_LISTEN && i->op <= NET_WRITABLE) {
    const uint64_t with = m->v[i->arg[0]];
    m->v[at] = i->op == NET_WAIT      ? awaited(m, net, last, with)
               : i->op <= NET_CONNECT ? opened(m, net, i->op, with, last)
                                      : reached(m, net, i, last, NULL, with);
    return true;
  }
  m->v[at] = reached(m, net, i, &m->r[i->arg[0]], last, 0);
  return true;
}
