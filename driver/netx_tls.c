#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "netx_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

#if defined(__APPLE__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static int nx_b64v(unsigned char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  return c == '+' ? 62 : c == '/' ? 63 : -1;
}
static unsigned char *nx_pem_der(const unsigned char *in, size_t n,
                                 const char *hdr, const char *ftr,
                                 size_t *out_n) {
  if (n > 0 && in[0] == 0x30) {
    unsigned char *buf = malloc(n);
    if (!buf)
      return NULL;
    memcpy(buf, in, n);
    *out_n = n;
    return buf;
  }
  const char *s = (const char *)in, *p = NULL, *q = NULL;
  size_t hl = strlen(hdr), fl = strlen(ftr);
  for (size_t i = 0; i + hl <= n; i++)
    if (!memcmp(s + i, hdr, hl)) {
      p = s + i + hl;
      break;
    }
  if (!p)
    return NULL;
  for (size_t i = (size_t)(p - s); i + fl <= n; i++)
    if (!memcmp(s + i, ftr, fl)) {
      q = s + i;
      break;
    }
  if (!q || q <= p)
    return NULL;
  unsigned char *buf = malloc((size_t)(q - p) + 1);
  if (!buf)
    return NULL;
  size_t m = 0, bits = 0;
  int acc = 0;
  for (; p < q; p++) {
    unsigned char c = (unsigned char)*p;
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      continue;
    if (c == '=')
      break;
    int v = nx_b64v(c);
    if (v < 0) {
      free(buf);
      return NULL;
    }
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      buf[m++] = (unsigned char)((acc >> bits) & 0xff);
    }
  }
  if (!m) {
    free(buf);
    return NULL;
  }
  *out_n = m;
  return buf;
}
static CFArrayRef nx_ca_certs, nx_srv_certs;
void nx_tls_free_globals(void) {
  if (nx_ca_certs) {
    CFRelease(nx_ca_certs);
    nx_ca_certs = NULL;
  }
  if (nx_srv_certs) {
    CFRelease(nx_srv_certs);
    nx_srv_certs = NULL;
  }
}
int nx_srv_ok(void) { return nx_srv_certs != NULL; }
NetAnswer nx_tls_cfg(void *ctx, uint64_t mode, const unsigned char *data,
                     size_t dn, const unsigned char *pass, size_t pn) {
  (void)ctx;
  if (mode == 2) {
    if (nx_ca_certs) {
      CFRelease(nx_ca_certs);
      nx_ca_certs = NULL;
    }
    return (NetAnswer){NET_OK, 0};
  }
  if (mode == 0) {
    size_t der_n = 0;
    unsigned char *der =
        nx_pem_der(data, dn, "-----BEGIN CERTIFICATE-----",
                   "-----END CERTIFICATE-----", &der_n);
    if (!der)
      return (NetAnswer){NET_INVALID, 0};
    CFDataRef cd = CFDataCreate(kCFAllocatorDefault, der, (CFIndex)der_n);
    free(der);
    if (!cd)
      return (NetAnswer){NET_FAILED, 0};
    SecCertificateRef cert =
        SecCertificateCreateWithData(kCFAllocatorDefault, cd);
    CFRelease(cd);
    if (!cert)
      return (NetAnswer){NET_INVALID, 0};
    CFArrayRef arr = CFArrayCreate(kCFAllocatorDefault, (const void **)&cert, 1,
                                   &kCFTypeArrayCallBacks);
    CFRelease(cert);
    if (!arr)
      return (NetAnswer){NET_FAILED, 0};
    if (nx_ca_certs)
      CFRelease(nx_ca_certs);
    nx_ca_certs = arr;
    return (NetAnswer){NET_OK, 0};
  }
  if (mode == 1) {
    if (!dn)
      return (NetAnswer){NET_INVALID, 0};
    CFDataRef p12 = CFDataCreate(kCFAllocatorDefault, data, (CFIndex)dn);
    if (!p12)
      return (NetAnswer){NET_FAILED, 0};
    CFStringRef pw = CFStringCreateWithBytes(
        kCFAllocatorDefault, pass, (CFIndex)pn, kCFStringEncodingUTF8, false);
    CFMutableDictionaryRef opts = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 1, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    if (!pw || !opts) {
      if (pw)
        CFRelease(pw);
      if (opts)
        CFRelease(opts);
      CFRelease(p12);
      return (NetAnswer){NET_FAILED, 0};
    }
    CFDictionarySetValue(opts, kSecImportExportPassphrase, pw);
    CFRelease(pw);
    CFArrayRef items = NULL;
    OSStatus st = SecPKCS12Import(p12, opts, &items);
    CFRelease(opts);
    CFRelease(p12);
    if (st != errSecSuccess || !items || CFArrayGetCount(items) < 1) {
      if (items)
        CFRelease(items);
      return (NetAnswer){NET_INVALID, 0};
    }
    CFDictionaryRef d =
        (CFDictionaryRef)CFArrayGetValueAtIndex(items, 0);
    SecIdentityRef id =
        (SecIdentityRef)CFDictionaryGetValue(d, kSecImportItemIdentity);
    if (!id) {
      CFRelease(items);
      return (NetAnswer){NET_INVALID, 0};
    }
    const void *cv[1] = {id};
    CFArrayRef certs =
        CFArrayCreate(kCFAllocatorDefault, cv, 1, &kCFTypeArrayCallBacks);
    CFRelease(items);
    if (!certs)
      return (NetAnswer){NET_FAILED, 0};
    if (nx_srv_certs)
      CFRelease(nx_srv_certs);
    nx_srv_certs = certs;
    return (NetAnswer){NET_OK, 0};
  }
  return (NetAnswer){NET_INVALID, 0};
}
static OSStatus nx_ssl_r(SSLConnectionRef conn, void *data, size_t *len) {
  NxSock *s = (NxSock *)(uintptr_t)conn;
  size_t want = *len;
  if (!want)
    return errSecSuccess;
  ssize_t n;
  do
    n = read(s->fd, data, want);
  while (n < 0 && errno == EINTR);
  if (n > 0) {
    *len = (size_t)n;
    return (size_t)n < want ? errSSLWouldBlock : errSecSuccess;
  }
  *len = 0;
  if (n == 0)
    return errSSLClosedGraceful;
  if (errno == EAGAIN || errno == EWOULDBLOCK) {
    s->tls_dir = 1;
    return errSSLWouldBlock;
  }
  return errSSLClosedAbort;
}
static OSStatus nx_ssl_w(SSLConnectionRef conn, const void *data, size_t *len) {
  NxSock *s = (NxSock *)(uintptr_t)conn;
  size_t want = *len;
  if (!want)
    return errSecSuccess;
  ssize_t n;
  do
    n = write(s->fd, data, want);
  while (n < 0 && errno == EINTR);
  if (n > 0) {
    *len = (size_t)n;
    return (size_t)n < want ? errSSLWouldBlock : errSecSuccess;
  }
  *len = 0;
  if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    s->tls_dir = 2;
    return errSSLWouldBlock;
  }
  return errSSLClosedAbort;
}
int nx_tls_attach(NxSock *s, int is_server, const char *host, int insecure) {
  SSLContextRef ctx = SSLCreateContext(
      kCFAllocatorDefault, is_server ? kSSLServerSide : kSSLClientSide,
      kSSLStreamType);
  if (!ctx)
    return -1;
  s->ssl = ctx;
  s->tls_server = (unsigned char)(is_server != 0);
  s->tls_insecure = (unsigned char)(insecure != 0);
  s->tls_done = 0;
  s->tls_dir = 0;
  if (SSLSetIOFuncs(ctx, nx_ssl_r, nx_ssl_w) != errSecSuccess ||
      SSLSetConnection(ctx, s) != errSecSuccess ||
      SSLSetProtocolVersionMin(ctx, kTLSProtocol12) != errSecSuccess) {
    CFRelease(ctx);
    s->ssl = NULL;
    return -1;
  }
  if (is_server) {
    if (!nx_srv_certs ||
        SSLSetCertificate(ctx, nx_srv_certs) != errSecSuccess) {
      CFRelease(ctx);
      s->ssl = NULL;
      return -1;
    }
  } else {
    if (host && host[0]) {
      size_t hl = strlen(host);
      if (hl < sizeof s->host)
        memcpy(s->host, host, hl + 1);
      SSLSetPeerDomainName(ctx, host, hl);
    }
    if (SSLSetSessionOption(ctx, kSSLSessionOptionBreakOnServerAuth, true) !=
        errSecSuccess) {
      CFRelease(ctx);
      s->ssl = NULL;
      return -1;
    }
  }
  return 0;
}
static NetAnswer nx_tls_verify(NxSock *s) {
  if (s->tls_insecure)
    return (NetAnswer){NET_OK, 0};
  SecTrustRef trust = NULL;
  if (SSLCopyPeerTrust((SSLContextRef)s->ssl, &trust) != errSecSuccess ||
      !trust)
    return (NetAnswer){NET_REFUSED, 0};
  CFStringRef hn = s->host[0]
                       ? CFStringCreateWithCString(kCFAllocatorDefault, s->host,
                                                   kCFStringEncodingUTF8)
                       : NULL;
  SecPolicyRef pol = SecPolicyCreateSSL(true, hn);
  if (hn)
    CFRelease(hn);
  if (!pol) {
    CFRelease(trust);
    return (NetAnswer){NET_FAILED, 0};
  }
  SecTrustSetPolicies(trust, pol);
  CFRelease(pol);
  if (nx_ca_certs) {
    SecTrustSetAnchorCertificates(trust, nx_ca_certs);
    SecTrustSetAnchorCertificatesOnly(trust, true);
  }
  CFErrorRef err = NULL;
  Boolean ok = SecTrustEvaluateWithError(trust, &err);
  if (err)
    CFRelease(err);
  CFRelease(trust);
  return (NetAnswer){ok ? NET_OK : NET_REFUSED, 0};
}
NetAnswer nx_tls_handshake(NxSock *s) {
  if (!s->ssl || s->tls_done)
    return (NetAnswer){NET_OK, 0};
  for (;;) {
    OSStatus st = SSLHandshake((SSLContextRef)s->ssl);
    if (st == errSecSuccess) {
      s->tls_done = 1;
      s->tls_dir = 0;
      return (NetAnswer){NET_OK, 0};
    }
    if (st == errSSLServerAuthCompleted) {
      NetAnswer vr = nx_tls_verify(s);
      if (vr.outcome != NET_OK)
        return vr;
      continue;
    }
    if (st == errSSLWouldBlock) {
      if (!s->tls_dir)
        s->tls_dir = 1;
      return (NetAnswer){NET_AGAIN, s->tls_dir};
    }
    if (st == errSSLClosedGraceful || st == errSSLClosedAbort)
      return (NetAnswer){NET_CLOSED, 0};
    if (st == errSSLXCertChainInvalid || st == errSSLCertExpired ||
        st == errSSLCertNotYetValid || st == errSSLHostNameMismatch ||
        st == errSSLBadCert || st == errSSLUnknownRootCert ||
        st == errSSLNoRootCert)
      return (NetAnswer){NET_REFUSED, 0};
    return (NetAnswer){NET_FAILED, 0};
  }
}
NetAnswer nx_tls_recv(NxSock *s, unsigned char *p, size_t n) {
  if (!s->tls_done) {
    NetAnswer h = nx_tls_handshake(s);
    if (h.outcome != NET_OK)
      return h;
  }
  size_t got = 0;
  OSStatus st = SSLRead((SSLContextRef)s->ssl, p, n, &got);
  if (got > 0) {
    s->tls_dir = 0;
    return (NetAnswer){NET_OK, got};
  }
  if (st == errSSLWouldBlock) {
    if (!s->tls_dir)
      s->tls_dir = 1;
    return (NetAnswer){NET_AGAIN, s->tls_dir};
  }
  if (st == errSSLClosedGraceful)
    return (NetAnswer){NET_OK, 0};
  if (st == errSSLClosedAbort)
    return (NetAnswer){NET_CLOSED, 0};
  return (NetAnswer){NET_FAILED, 0};
}
NetAnswer nx_tls_send(NxSock *s, const unsigned char *p, size_t n) {
  if (!s->tls_done) {
    NetAnswer h = nx_tls_handshake(s);
    if (h.outcome != NET_OK)
      return h;
  }
  size_t put = 0;
  OSStatus st = SSLWrite((SSLContextRef)s->ssl, p, n, &put);
  if (put > 0) {
    s->tls_dir = 0;
    return (NetAnswer){NET_OK, put};
  }
  if (st == errSSLWouldBlock) {
    if (!s->tls_dir)
      s->tls_dir = 2;
    return (NetAnswer){NET_AGAIN, s->tls_dir};
  }
  if (st == errSSLClosedGraceful || st == errSSLClosedAbort)
    return (NetAnswer){NET_CLOSED, 0};
  return (NetAnswer){NET_FAILED, 0};
}
void nx_tls_shutdown(NxSock *s) {
  if (s->ssl)
    SSLClose((SSLContextRef)s->ssl);
}
void nx_tls_close(NxSock *s) {
  if (s->ssl) {
    CFRelease((SSLContextRef)s->ssl);
    s->ssl = NULL;
  }
  s->tls_done = 0;
  s->tls_dir = 0;
}
#pragma clang diagnostic pop
#else
void nx_tls_free_globals(void) {}
int nx_srv_ok(void) { return 0; }
NetAnswer nx_tls_cfg(void *ctx, uint64_t m, const unsigned char *d, size_t dn,
                     const unsigned char *p, size_t pn) {
  (void)ctx, (void)m, (void)d, (void)dn, (void)p, (void)pn;
  return (NetAnswer){NET_FAILED, 0};
}
int nx_tls_attach(NxSock *s, int srv, const char *h, int ins) {
  (void)s, (void)srv, (void)h, (void)ins;
  return -1;
}
NetAnswer nx_tls_handshake(NxSock *s) {
  (void)s;
  return (NetAnswer){NET_FAILED, 0};
}
NetAnswer nx_tls_recv(NxSock *s, unsigned char *p, size_t n) {
  (void)s, (void)p, (void)n;
  return (NetAnswer){NET_FAILED, 0};
}
NetAnswer nx_tls_send(NxSock *s, const unsigned char *p, size_t n) {
  (void)s, (void)p, (void)n;
  return (NetAnswer){NET_FAILED, 0};
}
void nx_tls_shutdown(NxSock *s) { (void)s; }
void nx_tls_close(NxSock *s) { (void)s; }
#endif
