/* Driver host adapter for std::netx, delegating to the shared runtime in
   runtime/netx/ so interpreter and native x86_64-macos share one
   implementation. */
#include "netx.h"
#include "../runtime/netx/netx_internal.h"

const Netx host_netx_access = {.bind = nx_bind,
                               .connect = nx_connect,
                               .accept = nx_accept,
                               .recv = nx_recv,
                               .send = nx_send,
                               .wait = nx_wait,
                               .ctl = nx_ctl,
                               .tls_config = nx_tls_cfg,
                               .resolve = nx_resolve,
                               .cleanup = nx_cleanup};
