#ifndef ERYDAN_DRIVER_NETX_INTERNAL_H
#define ERYDAN_DRIVER_NETX_INTERNAL_H
#include "netx.h"

typedef struct {
  int fd;
  uint32_t gen, handle, high_water;
  unsigned char active, begun, is_v6, watch, cancelled, is_tls, tls_server,
      tls_insecure, tls_done, tls_dir, listen_tls;
  void *ssl;
  char host[256];
} NxSock;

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

#endif
