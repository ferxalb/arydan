/* DNS resolution for std::netx.
   - macOS: asynchronous DNSServiceGetAddrInfo driven by poll() against the
     caller's monotonic deadline and cooperative cancellation/shutdown flags,
     always freeing DNSServiceRef on every exit path.
   - Other POSIX platforms (and macOS without mDNSResponder when no deadline is
     set): getaddrinfo(). */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "netx_internal.h"
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#if defined(__APPLE__)
#include <dns_sd.h>
#endif

static void set_port(struct sockaddr_storage *ss, uint16_t port) {
  if (ss->ss_family == AF_INET)
    ((struct sockaddr_in *)ss)->sin_port = htons(port);
  else if (ss->ss_family == AF_INET6)
    ((struct sockaddr_in6 *)ss)->sin6_port = htons(port);
}

static NetOutcome resolve_gai(const char *host, uint16_t port, uint64_t flags,
                              uint64_t deadline,
                              struct sockaddr_storage addrs[NX_MAX_ADDRS],
                              socklen_t lens[NX_MAX_ADDRS], int *count) {
  *count = 0;
  if (deadline && nx_now() >= deadline)
    return NET_EXPIRED;
  if (nx_interrupted())
    return NET_CLOSED;
  char pstr[16];
  snprintf(pstr, sizeof pstr, "%u", (unsigned)port);
  struct addrinfo hints = {.ai_socktype = SOCK_STREAM,
                           .ai_family = (flags & 4)   ? AF_INET
                                        : (flags & 8) ? AF_INET6
                                                      : AF_UNSPEC},
                  *res = NULL;
  if (getaddrinfo(host, port ? pstr : NULL, &hints, &res) != 0 || !res)
    return NET_REFUSED;
  int n = 0;
  for (struct addrinfo *it = res; it && n < NX_MAX_ADDRS; it = it->ai_next) {
    if (it->ai_family != AF_INET && it->ai_family != AF_INET6)
      continue;
    if (it->ai_addrlen > sizeof addrs[0])
      continue;
    memset(&addrs[n], 0, sizeof addrs[n]);
    memcpy(&addrs[n], it->ai_addr, it->ai_addrlen);
    lens[n] = (socklen_t)it->ai_addrlen;
    if (port)
      set_port(&addrs[n], port);
    n++;
  }
  freeaddrinfo(res);
  *count = n;
  if (n == 0)
    return NET_REFUSED;
  if (deadline && nx_now() >= deadline) {
    *count = 0;
    return NET_EXPIRED;
  }
  return NET_OK;
}

#if defined(__APPLE__)
typedef struct {
  struct sockaddr_storage *addrs;
  socklen_t *lens;
  uint16_t port;
  int count;
  int done;
  int need_v4, need_v6;
  int err_v4, err_v6;
  DNSServiceErrorType err;
} NxDnsState;

static void DNSSD_API nx_dns_cb(DNSServiceRef sdRef, DNSServiceFlags flags,
                                uint32_t interfaceIndex,
                                DNSServiceErrorType errorCode,
                                const char *hostname,
                                const struct sockaddr *address, uint32_t ttl,
                                void *context) {
  (void)sdRef, (void)interfaceIndex, (void)hostname, (void)ttl;
  NxDnsState *st = (NxDnsState *)context;
  if (errorCode != kDNSServiceErr_NoError) {
    if (st->err == kDNSServiceErr_NoError)
      st->err = errorCode;
    if (address && address->sa_family == AF_INET)
      st->err_v4 = 1;
    else if (address && address->sa_family == AF_INET6)
      st->err_v6 = 1;
    else {
      st->err_v4 = 1;
      st->err_v6 = 1;
    }
    if (!(flags & kDNSServiceFlagsMoreComing) &&
        (st->count > 0 || ((!st->need_v4 || st->err_v4) &&
                           (!st->need_v6 || st->err_v6))))
      st->done = 1;
    return;
  }
  if ((flags & kDNSServiceFlagsAdd) && address && st->count < NX_MAX_ADDRS) {
    socklen_t al = 0;
    if (address->sa_family == AF_INET)
      al = sizeof(struct sockaddr_in);
    else if (address->sa_family == AF_INET6)
      al = sizeof(struct sockaddr_in6);
    if (al > 0) {
      memset(&st->addrs[st->count], 0, sizeof st->addrs[st->count]);
      memcpy(&st->addrs[st->count], address, al);
      st->lens[st->count] = al;
      if (st->port)
        set_port(&st->addrs[st->count], st->port);
      st->count++;
    }
  }
  if (!(flags & kDNSServiceFlagsMoreComing))
    st->done = 1;
}

NetOutcome nx_resolve_addrs(const char *host, uint16_t port, uint64_t flags,
                            uint64_t deadline,
                            struct sockaddr_storage addrs[NX_MAX_ADDRS],
                            socklen_t lens[NX_MAX_ADDRS], int *count) {
  const uint64_t dns_default_ns = UINT64_C(5000000000);
  *count = 0;
  if (deadline && nx_now() >= deadline)
    return NET_EXPIRED;
  if (nx_interrupted())
    return NET_CLOSED;
  const int caller_dl = deadline != 0;
  const uint64_t limit = caller_dl ? deadline : (nx_now() + dns_default_ns);
  DNSServiceProtocol proto = (flags & 4)   ? kDNSServiceProtocol_IPv4
                             : (flags & 8) ? kDNSServiceProtocol_IPv6
                                           : (kDNSServiceProtocol_IPv4 |
                                              kDNSServiceProtocol_IPv6);
  NxDnsState st = {.addrs = addrs,
                   .lens = lens,
                   .port = port,
                   .need_v4 = (proto & kDNSServiceProtocol_IPv4) != 0,
                   .need_v6 = (proto & kDNSServiceProtocol_IPv6) != 0,
                   .err = kDNSServiceErr_NoError};
  DNSServiceRef sd = NULL;
  DNSServiceErrorType err = DNSServiceGetAddrInfo(
      &sd, kDNSServiceFlagsTimeout | kDNSServiceFlagsReturnIntermediates, 0,
      proto, host, nx_dns_cb, &st);
  if (err != kDNSServiceErr_NoError || !sd) {
    if (sd)
      DNSServiceRefDeallocate(sd);
    if (!caller_dl && err == kDNSServiceErr_ServiceNotRunning)
      return resolve_gai(host, port, flags, deadline, addrs, lens, count);
    return err == kDNSServiceErr_ServiceNotRunning ? NET_FAILED : NET_REFUSED;
  }
  int fd = DNSServiceRefSockFD(sd);
  if (fd < 0) {
    DNSServiceRefDeallocate(sd);
    return NET_FAILED;
  }
  NetOutcome outcome = NET_REFUSED;
  while (!st.done) {
    if (nx_interrupted()) {
      outcome = NET_CLOSED;
      goto cleanup;
    }
    int ms = 50;
    uint64_t at = nx_now();
    if (at >= limit) {
      if (st.count > 0)
        break;
      outcome = caller_dl ? NET_EXPIRED : NET_REFUSED;
      goto cleanup;
    }
    uint64_t left = limit - at;
    uint64_t left_ms = left / 1000000 + (left % 1000000 != 0);
    if (left_ms < (uint64_t)ms)
      ms = (int)left_ms;
    struct pollfd pf = {.fd = fd, .events = POLLIN, .revents = 0};
    int pr = poll(&pf, 1, ms);
    if (pr < 0) {
      if (errno == EINTR)
        continue;
      outcome = NET_FAILED;
      goto cleanup;
    }
    if (pr == 0)
      continue;
    if (pf.revents & (POLLIN | POLLERR | POLLHUP)) {
      err = DNSServiceProcessResult(sd);
      if (err != kDNSServiceErr_NoError) {
        if (st.count == 0)
          outcome = NET_FAILED;
        break;
      }
    }
  }
  if (st.count > 0) {
    *count = st.count;
    outcome = NET_OK;
  } else {
    outcome = NET_REFUSED;
  }
cleanup:
  DNSServiceRefDeallocate(sd);
  return outcome;
}
#else
NetOutcome nx_resolve_addrs(const char *host, uint16_t port, uint64_t flags,
                            uint64_t deadline,
                            struct sockaddr_storage addrs[NX_MAX_ADDRS],
                            socklen_t lens[NX_MAX_ADDRS], int *count) {
  return resolve_gai(host, port, flags, deadline, addrs, lens, count);
}
#endif
