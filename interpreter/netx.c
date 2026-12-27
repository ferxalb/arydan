/* Interpreter dispatcher for EryIR 13 scalable networking, DNS, readiness and
   TLS operations (std::netx). Answers from the host Netx callback table are
   validated like all other host input before becoming EryIR values. */
#include "machine.h"
static uint64_t netx_pack(NetOutcome what, uint64_t value) {
  return (uint64_t)what << OUTCOME_SHIFT | value;
}
static bool netx_valid_failure(NetOutcome o) {
  return o == NET_AGAIN || o == NET_CLOSED || o == NET_EXPIRED ||
         o == NET_REFUSED || o == NET_IN_USE || o == NET_EXHAUSTED ||
         o == NET_FAILED || o == NET_MISSING || o == NET_BUSY ||
         o == NET_INVALID;
}
static uint64_t netx_check_handle(NetAnswer said) {
  if (said.outcome == NET_OK)
    return said.count && said.count <= UINT32_MAX ? netx_pack(NET_OK, said.count)
                                                  : netx_pack(NET_FAILED, 0);
  return netx_valid_failure(said.outcome) && !said.count
             ? netx_pack(said.outcome, 0)
             : netx_pack(NET_FAILED, 0);
}
static uint64_t netx_check_count(NetAnswer said, uint64_t limit) {
  if (said.outcome == NET_OK)
    return said.count <= limit ? netx_pack(NET_OK, said.count)
                               : netx_pack(NET_FAILED, 0);
  if (said.outcome == NET_EXPIRED)
    return !said.count ? netx_pack(NET_EXPIRED, 0) : netx_pack(NET_FAILED, 0);
  if (said.outcome == NET_AGAIN)
    return said.count <= 3 ? netx_pack(NET_AGAIN, said.count)
                           : netx_pack(NET_FAILED, 0);
  return netx_valid_failure(said.outcome) && !said.count
             ? netx_pack(said.outcome, 0)
             : netx_pack(NET_FAILED, 0);
}
static uint64_t netx_check_ctl(NetAnswer said) {
  if (said.outcome == NET_OK)
    return said.count <= UINT32_MAX ? netx_pack(NET_OK, said.count)
                                    : netx_pack(NET_FAILED, 0);
  if (said.outcome == NET_AGAIN)
    return said.count <= 3 ? netx_pack(NET_AGAIN, said.count)
                           : netx_pack(NET_FAILED, 0);
  return netx_valid_failure(said.outcome) && !said.count
             ? netx_pack(said.outcome, 0)
             : netx_pack(NET_FAILED, 0);
}
bool host_netx(Machine *m, const Inst *i, unsigned at) {
  const Netx *nx = m->run->grants->netx;
  if (!nx)
    return stop(m, 17, i->at, "program needs permission for the network");
  switch (i->op) {
  case NETX_BIND: {
    const Ref *h = &m->r[i->arg[0]];
    if (!spend(m, h->n / 8 + (h->n % 8 != 0), i->at))
      return false;
    m->v[at] = netx_check_handle(
        nx->bind(nx->context, h->cells, (size_t)h->n, m->v[i->arg[1]],
                 m->v[i->arg[2]]));
    return true;
  }
  case NETX_CONNECT: {
    const Ref *h = &m->r[i->arg[0]];
    if (!spend(m, h->n / 8 + (h->n % 8 != 0), i->at))
      return false;
    m->v[at] = netx_check_handle(
        nx->connect(nx->context, h->cells, (size_t)h->n, m->v[i->arg[1]],
                    m->v[i->arg[2]]));
    return true;
  }
  case NETX_ACCEPT:
    m->v[at] = netx_check_handle(
        nx->accept(nx->context, m->v[i->arg[0]], m->v[i->arg[1]]));
    return true;
  case NETX_RECV: {
    const Ref *buf = &m->r[i->arg[1]];
    if (!spend(m, buf->n / 8 + (buf->n % 8 != 0), i->at))
      return false;
    m->v[at] = buf->n ? netx_check_count(
                            nx->recv(nx->context, m->v[i->arg[0]], buf->cells,
                                     (size_t)buf->n),
                            buf->n)
                      : 0;
    return true;
  }
  case NETX_SEND: {
    const Ref *buf = &m->r[i->arg[1]];
    if (!spend(m, buf->n / 8 + (buf->n % 8 != 0), i->at))
      return false;
    m->v[at] = buf->n ? netx_check_count(
                            nx->send(nx->context, m->v[i->arg[0]], buf->cells,
                                     (size_t)buf->n),
                            buf->n)
                      : 0;
    return true;
  }
  case NETX_WAIT: {
    const Ref *ev = &m->r[i->arg[1]];
    if (!spend(m, ev->n / 8 + (ev->n % 8 != 0), i->at))
      return false;
    m->v[at] = netx_check_count(
        nx->wait(nx->context, m->v[i->arg[0]], ev->cells, (size_t)ev->n),
        ev->n / 8);
    return true;
  }
  case NETX_CTL:
    m->v[at] = netx_check_ctl(
        nx->ctl(nx->context, m->v[i->arg[0]], m->v[i->arg[1]], m->v[i->arg[2]]));
    return true;
  case NETX_TLS_CONFIG: {
    const Ref *d = &m->r[i->arg[1]], *p = &m->r[i->arg[2]];
    if (!spend(m, (d->n + p->n) / 8 + ((d->n + p->n) % 8 != 0), i->at))
      return false;
    m->v[at] = netx_check_ctl(nx->tls_config(nx->context, m->v[i->arg[0]],
                                             d->cells, (size_t)d->n, p->cells,
                                             (size_t)p->n));
    return true;
  }
  case NETX_RESOLVE: {
    const Ref *h = &m->r[i->arg[0]], *o = &m->r[i->arg[1]];
    if (!spend(m, (h->n + o->n) / 8 + ((h->n + o->n) % 8 != 0), i->at))
      return false;
    m->v[at] = netx_check_count(
        nx->resolve(nx->context, h->cells, (size_t)h->n, o->cells,
                    (size_t)o->n),
        o->n);
    return true;
  }
  default:
    return false;
  }
}
