/* Platform TLS runtime for std::netx (shared by interpreter host and native
   macOS runtime).
   - macOS: public Security.framework (SSLContext + SecTrustEvaluateWithError +
     SecPKCS12Import) and CoreFoundation.framework. Strictly verifies server
     certificates and hostnames by default (TLS 1.2 minimum).
   - Linux/POSIX with -DERY_USE_OPENSSL: OpenSSL SSL_CTX + strict X509
     peer/hostname verification.
   - Other targets without TLS provider: fails closed with NET_FAILED. */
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
#include <dlfcn.h>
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
        kCFAllocatorDefault, 2, &kCFTypeDictionaryKeyCallBacks,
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
    /* Refuse to persist private keys into the user's login keychain. Require
       in-memory PKCS#12 import (available on macOS 15+); fail explicitly on
       older macOS instead of silently writing key material to disk. */
    const CFStringRef *memory = dlsym(RTLD_DEFAULT, "kSecImportToMemoryOnly");
    if (!memory) {
      CFRelease(opts);
      CFRelease(p12);
      return (NetAnswer){NET_FAILED, 0};
    }
    CFDictionarySetValue(opts, *memory, kCFBooleanTrue);
    CFArrayRef items = NULL;
    OSStatus st = SecPKCS12Import(p12, opts, &items);
    CFRelease(opts);
    CFRelease(p12);
    if (st != errSecSuccess || !items || CFArrayGetCount(items) < 1) {
      if (items)
        CFRelease(items);
      return (NetAnswer){NET_INVALID, 0};
    }
    CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(items, 0);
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
  s->tls_blocked = 0;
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
    s->tls_blocked = 0;
    return (NetAnswer){NET_OK, put};
  }
  if (st == errSSLWouldBlock) {
    s->tls_blocked = 1;
    if (!s->tls_dir)
      s->tls_dir = 2;
    return (NetAnswer){NET_AGAIN, s->tls_dir};
  }
  s->tls_blocked = 0;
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
  s->tls_blocked = 0;
}
#pragma clang diagnostic pop
#elif defined(ERY_USE_OPENSSL)
#include <limits.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
static SSL_CTX *nx_cli_ctx, *nx_srv_ctx;
void nx_tls_free_globals(void) {
  if (nx_cli_ctx) {
    SSL_CTX_free(nx_cli_ctx);
    nx_cli_ctx = NULL;
  }
  if (nx_srv_ctx) {
    SSL_CTX_free(nx_srv_ctx);
    nx_srv_ctx = NULL;
  }
}
int nx_srv_ok(void) { return nx_srv_ctx != NULL; }
static SSL_CTX *nx_ensure_cli(void) {
  if (!nx_cli_ctx) {
    nx_cli_ctx = SSL_CTX_new(TLS_client_method());
    if (nx_cli_ctx) {
      SSL_CTX_set_min_proto_version(nx_cli_ctx, TLS1_2_VERSION);
      SSL_CTX_set_default_verify_paths(nx_cli_ctx);
      SSL_CTX_set_verify(nx_cli_ctx, SSL_VERIFY_PEER, NULL);
    }
  }
  return nx_cli_ctx;
}
NetAnswer nx_tls_cfg(void *ctx, uint64_t mode, const unsigned char *data,
                     size_t dn, const unsigned char *pass, size_t pn) {
  (void)ctx;
  if (mode == 2) {
    if (nx_cli_ctx) {
      SSL_CTX_free(nx_cli_ctx);
      nx_cli_ctx = NULL;
    }
    return (NetAnswer){NET_OK, 0};
  }
  if (mode == 0) {
    SSL_CTX *c = nx_ensure_cli();
    if (!c || !dn)
      return (NetAnswer){NET_FAILED, 0};
    BIO *bio = BIO_new_mem_buf(data, (int)dn);
    if (!bio)
      return (NetAnswer){NET_FAILED, 0};
    X509 *cert = PEM_read_bio_X509(bio, NULL, NULL, NULL);
    if (!cert) {
      BIO_reset(bio);
      cert = d2i_X509_bio(bio, NULL);
    }
    BIO_free(bio);
    if (!cert)
      return (NetAnswer){NET_INVALID, 0};
    X509_STORE_add_cert(SSL_CTX_get_cert_store(c), cert);
    X509_free(cert);
    return (NetAnswer){NET_OK, 0};
  }
  if (mode == 1) {
    char pw[256];
    if (!dn || pn >= sizeof pw)
      return (NetAnswer){NET_INVALID, 0};
    memcpy(pw, pass, pn);
    pw[pn] = 0;
    BIO *bio = BIO_new_mem_buf(data, (int)dn);
    if (!bio)
      return (NetAnswer){NET_FAILED, 0};
    PKCS12 *p12 = d2i_PKCS12_bio(bio, NULL);
    BIO_free(bio);
    if (!p12)
      return (NetAnswer){NET_INVALID, 0};
    EVP_PKEY *pkey = NULL;
    X509 *cert = NULL;
    STACK_OF(X509) *ca = NULL;
    if (!PKCS12_parse(p12, pw, &pkey, &cert, &ca)) {
      OPENSSL_cleanse(pw, sizeof pw);
      PKCS12_free(p12);
      return (NetAnswer){NET_INVALID, 0};
    }
    OPENSSL_cleanse(pw, sizeof pw);
    PKCS12_free(p12);
    SSL_CTX *c = SSL_CTX_new(TLS_server_method());
    if (!c || !SSL_CTX_set_min_proto_version(c, TLS1_2_VERSION) ||
        SSL_CTX_use_certificate(c, cert) != 1 ||
        SSL_CTX_use_PrivateKey(c, pkey) != 1) {
      if (c)
        SSL_CTX_free(c);
      EVP_PKEY_free(pkey);
      X509_free(cert);
      if (ca)
        sk_X509_pop_free(ca, X509_free);
      return (NetAnswer){NET_FAILED, 0};
    }
    EVP_PKEY_free(pkey);
    X509_free(cert);
    if (ca) {
      for (int i = 0; i < sk_X509_num(ca); i++)
        SSL_CTX_add_extra_chain_cert(c, X509_dup(sk_X509_value(ca, i)));
      sk_X509_pop_free(ca, X509_free);
    }
    if (nx_srv_ctx)
      SSL_CTX_free(nx_srv_ctx);
    nx_srv_ctx = c;
    return (NetAnswer){NET_OK, 0};
  }
  return (NetAnswer){NET_INVALID, 0};
}
int nx_tls_attach(NxSock *s, int is_server, const char *host, int insecure) {
  SSL_CTX *c = is_server ? nx_srv_ctx : nx_ensure_cli();
  if (!c)
    return -1;
  SSL *ssl = SSL_new(c);
  if (!ssl)
    return -1;
  SSL_set_fd(ssl, s->fd);
  if (!is_server) {
    SSL_set_verify(ssl, insecure ? SSL_VERIFY_NONE : SSL_VERIFY_PEER, NULL);
    if (host && host[0]) {
      SSL_set_tlsext_host_name(ssl, host);
      if (!insecure)
        SSL_set1_host(ssl, host);
    }
  }
  s->ssl = ssl;
  s->tls_server = (unsigned char)(is_server != 0);
  s->tls_insecure = (unsigned char)(insecure != 0);
  s->tls_done = 0;
  s->tls_dir = 0;
  s->tls_blocked = 0;
  return 0;
}
NetAnswer nx_tls_handshake(NxSock *s) {
  SSL *ssl = (SSL *)s->ssl;
  if (!ssl || s->tls_done)
    return (NetAnswer){NET_OK, 0};
  int r = s->tls_server ? SSL_accept(ssl) : SSL_connect(ssl);
  if (r == 1) {
    s->tls_done = 1;
    s->tls_dir = 0;
    return (NetAnswer){NET_OK, 0};
  }
  int e = SSL_get_error(ssl, r);
  if (e == SSL_ERROR_WANT_READ) {
    s->tls_dir = 1;
    return (NetAnswer){NET_AGAIN, 1};
  }
  if (e == SSL_ERROR_WANT_WRITE) {
    s->tls_dir = 2;
    return (NetAnswer){NET_AGAIN, 2};
  }
  return (NetAnswer){NET_REFUSED, 0};
}
NetAnswer nx_tls_recv(NxSock *s, unsigned char *p, size_t n) {
  SSL *ssl = (SSL *)s->ssl;
  if (!s->tls_done) {
    NetAnswer h = nx_tls_handshake(s);
    if (h.outcome != NET_OK)
      return h;
  }
  int r = SSL_read(ssl, p, (int)(n > INT_MAX ? INT_MAX : n));
  if (r > 0) {
    s->tls_dir = 0;
    return (NetAnswer){NET_OK, (uint64_t)r};
  }
  int e = SSL_get_error(ssl, r);
  if (e == SSL_ERROR_ZERO_RETURN)
    return (NetAnswer){NET_OK, 0};
  if (e == SSL_ERROR_WANT_READ) {
    s->tls_dir = 1;
    return (NetAnswer){NET_AGAIN, 1};
  }
  if (e == SSL_ERROR_WANT_WRITE) {
    s->tls_dir = 2;
    return (NetAnswer){NET_AGAIN, 2};
  }
  return (NetAnswer){NET_CLOSED, 0};
}
NetAnswer nx_tls_send(NxSock *s, const unsigned char *p, size_t n) {
  SSL *ssl = (SSL *)s->ssl;
  if (!s->tls_done) {
    NetAnswer h = nx_tls_handshake(s);
    if (h.outcome != NET_OK)
      return h;
  }
  int r = SSL_write(ssl, p, (int)(n > INT_MAX ? INT_MAX : n));
  if (r > 0) {
    s->tls_dir = 0;
    s->tls_blocked = 0;
    return (NetAnswer){NET_OK, (uint64_t)r};
  }
  int e = SSL_get_error(ssl, r);
  if (e == SSL_ERROR_WANT_READ) {
    s->tls_blocked = 1;
    s->tls_dir = 1;
    return (NetAnswer){NET_AGAIN, 1};
  }
  if (e == SSL_ERROR_WANT_WRITE) {
    s->tls_blocked = 1;
    s->tls_dir = 2;
    return (NetAnswer){NET_AGAIN, 2};
  }
  s->tls_blocked = 0;
  return (NetAnswer){NET_CLOSED, 0};
}
void nx_tls_shutdown(NxSock *s) {
  if (s->ssl)
    SSL_shutdown((SSL *)s->ssl);
}
void nx_tls_close(NxSock *s) {
  if (s->ssl) {
    SSL_free((SSL *)s->ssl);
    s->ssl = NULL;
  }
  s->tls_done = 0;
  s->tls_dir = 0;
  s->tls_blocked = 0;
}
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
