/* System V AMD64 / C ABI entry points for the precompiled std::netx native
   runtime library (libery_netx.a). Each function matches the exact register
   signature emitted by compiler/backend/native/x64/storage.c and checked by
   compiler/backend/check/storage.c. */
#include "netx_internal.h"
#include <stdlib.h>

/* A program for macOS ends by exit. One for Linux leaves by the kernel, which
   closes what it had, so nothing would run there. */
#ifdef __APPLE__
static int nx_atexit_armed;

static void nx_atexit_handler(void) { nx_cleanup(NULL); }

static void nx_arm_cleanup(void) {
  if (!nx_atexit_armed) {
    nx_atexit_armed = 1;
    atexit(nx_atexit_handler);
  }
}
#else
static void nx_arm_cleanup(void) {}
#endif

static uint64_t nx_pack(NetAnswer a) {
  return ((uint64_t)a.outcome << OUTCOME_SHIFT) | (a.count & 0xffffffffu);
}

uint64_t ery_netx_bind(const unsigned char *host, uint64_t len, uint64_t port,
                       uint64_t flags) {
  nx_arm_cleanup();
  return nx_pack(nx_bind(NULL, host, (size_t)len, port, flags));
}

uint64_t ery_netx_connect(const unsigned char *host, uint64_t len,
                          uint64_t port, uint64_t flags) {
  nx_arm_cleanup();
  return nx_pack(nx_connect(NULL, host, (size_t)len, port, flags));
}

uint64_t ery_netx_accept(uint64_t listener, uint64_t flags) {
  nx_arm_cleanup();
  return nx_pack(nx_accept(NULL, listener, flags));
}

uint64_t ery_netx_recv(uint64_t handle, unsigned char *buf, uint64_t len) {
  nx_arm_cleanup();
  return nx_pack(nx_recv(NULL, handle, buf, (size_t)len));
}

uint64_t ery_netx_send(uint64_t handle, const unsigned char *buf,
                       uint64_t len) {
  nx_arm_cleanup();
  return nx_pack(nx_send(NULL, handle, buf, (size_t)len));
}

uint64_t ery_netx_wait(uint64_t deadline, unsigned char *events, uint64_t len) {
  nx_arm_cleanup();
  return nx_pack(nx_wait(NULL, deadline, events, (size_t)len));
}

uint64_t ery_netx_ctl(uint64_t cmd, uint64_t handle, uint64_t arg) {
  nx_arm_cleanup();
  return nx_pack(nx_ctl(NULL, cmd, handle, arg));
}

uint64_t ery_netx_tls_config(uint64_t mode, const unsigned char *data,
                             uint64_t data_len, const unsigned char *pass,
                             uint64_t pass_len) {
  nx_arm_cleanup();
  return nx_pack(
      nx_tls_cfg(NULL, mode, data, (size_t)data_len, pass, (size_t)pass_len));
}

uint64_t ery_netx_resolve(const unsigned char *host, uint64_t host_len,
                          unsigned char *out, uint64_t out_len) {
  nx_arm_cleanup();
  return nx_pack(nx_resolve(NULL, host, (size_t)host_len, out, (size_t)out_len));
}
