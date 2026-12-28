#ifndef ERYDAN_RUNTIME_NETX_INTERNAL_H
#define ERYDAN_RUNTIME_NETX_INTERNAL_H
#include "erydan/ery.h"
#include <sys/socket.h>

typedef struct {
  int fd;
  uint32_t gen, handle, high_water;
  uint64_t unsettled; /* at most this much of what was written may be queued */
  unsigned char active, begun, is_v6, watch, cancelled, is_tls, tls_server,
      tls_insecure, tls_done, tls_dir, tls_blocked, listen_tls, hw_explicit,
      stream_bits;
  void *ssl;
  char host[256];
} NxSock;

/* Core runtime (netx_core.c) */
uint64_t nx_now(void);
int nx_interrupted(void);
uint64_t nx_pending_bytes(const NxSock *s);
extern int nx_ctrl_fd;
extern int nx_adopted_fd;
extern int nx_adopted_v6;
extern int nx_worker_id;
extern uint64_t nx_timeout_ms;
void nx_reset_after_fork(void);

/* Supervisor (netx_supervisor.c) */
NetAnswer nx_supervise(uint64_t workers, uint64_t packed);
int nx_supervisor_is_worker(void);
int nx_supervisor_worker_id(void);
void nx_supervisor_close_child(void);

/* Resolver (netx_dns.c) */
enum { NX_MAX_ADDRS = 16 };
NetOutcome nx_resolve_addrs(const char *host, uint16_t port, uint64_t flags,
                            uint64_t deadline,
                            struct sockaddr_storage addrs[NX_MAX_ADDRS],
                            socklen_t lens[NX_MAX_ADDRS], int *count);

/* TLS provider (netx_tls.c) */
void nx_tls_free_globals(void);
int nx_srv_ok(void);
NetAnswer nx_tls_cfg(void *ctx, uint64_t mode, const unsigned char *data,
                     size_t dn, const unsigned char *pass, size_t pn);
int nx_tls_attach(NxSock *s, int is_server, const char *host, int insecure);
NetAnswer nx_tls_handshake(NxSock *s);
NetAnswer nx_tls_recv(NxSock *s, unsigned char *p, size_t n);
NetAnswer nx_tls_send(NxSock *s, const unsigned char *p, size_t n);
void nx_tls_shutdown(NxSock *s);
void nx_tls_close(NxSock *s);

/* Shared host/native table operations (netx_core.c) */
NetAnswer nx_bind(void *ctx, const unsigned char *hb, size_t hn, uint64_t port,
                  uint64_t flags);
NetAnswer nx_connect(void *ctx, const unsigned char *hb, size_t hn,
                     uint64_t port, uint64_t flags);
NetAnswer nx_accept(void *ctx, uint64_t lh, uint64_t flags);
NetAnswer nx_recv(void *ctx, uint64_t h, unsigned char *p, size_t n);
NetAnswer nx_send(void *ctx, uint64_t h, const unsigned char *p, size_t n);
NetAnswer nx_wait(void *ctx, uint64_t deadline, unsigned char *ev, size_t n);
NetAnswer nx_ctl(void *ctx, uint64_t cmd, uint64_t h, uint64_t arg);
NetAnswer nx_resolve(void *ctx, const unsigned char *hb, size_t hn,
                     unsigned char *out, size_t out_n);
void nx_cleanup(void *ctx);

#endif
