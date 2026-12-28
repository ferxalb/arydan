/* Driver host adapter for std::netx, delegating to the shared runtime in
   runtime/netx/ so interpreter and native x86_64-macos share one
   implementation. */
#include "netx.h"
#include "../runtime/netx/netx_internal.h"

static NetAnswer nx_host_ctl(void *ctx, uint64_t cmd, uint64_t h,
                             uint64_t arg) {
  /* Never fork the interpreter host process for multi-worker supervision. */
  if (cmd == 19 && h > 1)
    return (NetAnswer){NET_FAILED, 0};
  return nx_ctl(ctx, cmd, h, arg);
}

const Netx host_netx_access = {.bind = nx_bind,
                               .connect = nx_connect,
                               .accept = nx_accept,
                               .recv = nx_recv,
                               .send = nx_send,
                               .wait = nx_wait,
                               .ctl = nx_host_ctl,
                               .tls_config = nx_tls_cfg,
                               .resolve = nx_resolve,
                               .cleanup = nx_cleanup};
