// Equivalent optimized C++17 server for macOS x86_64 comparison against
// examples/backend/api.ery: persistent kqueue, dual-stack IPv4/IPv6,
// incremental HTTP/1.1 parser, GET /health, GET /users, GET /users/:id,
// POST /users with JSON validation/encoding, X-Request-Id middleware,
// graceful shutdown on SIGINT/SIGTERM, and optional Security.framework HTTPS.
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string>
#include <string_view>
#include <sys/event.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <vector>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif

static uint64_t now_ns() {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return uint64_t(t.tv_sec) * 1000000000ULL + uint64_t(t.tv_nsec);
}

struct User {
  uint64_t id;
  std::string name, email;
};

struct Parser {
  int stage = 0, method = 0, minor = 0, major = 0, hosts = 0, lengths = 0,
      codings = 0, count = 0;
  size_t cursor = 0, mark = 0, ns = 0, ne = 0, target = 0, target_end = 0,
         head = 0, body = 0;
  bool close = false, keep = false, valid = true;
  int status = 1; // 0=ok,1=partial,2=invalid,3=large,4=coding,5=version
  void reset() { *this = Parser{}; }
};

static bool is_tok(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
         c == '!' || (c >= '#' && c <= '\'') || c == '*' || c == '+' ||
         c == '^' || c == '`' || c == '|' || c == '~';
}
static bool ci_eq(std::string_view a, std::string_view b) {
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); i++) {
    char x = (a[i] >= 'A' && a[i] <= 'Z') ? char(a[i] + 32) : a[i];
    if (x != b[i])
      return false;
  }
  return true;
}
static void parse_step(Parser &p, const char *b, size_t n) {
  static constexpr char form[] = "HTTP/d.d\r\n";
  if (p.status != 1)
    return;
  size_t lim = n < 8192 ? n : 8192;
  while (p.cursor < lim) {
    unsigned char c = static_cast<unsigned char>(b[p.cursor]);
    switch (p.stage) {
    case 0:
      if (c == ' ' && p.cursor > 0) {
        std::string_view m(b, p.cursor);
        p.method = m == "GET"    ? 1
                   : m == "HEAD" ? 2
                   : m == "POST" ? 3
                                 : 0;
        p.target = p.cursor + 1;
        p.stage = 1;
      } else if (!is_tok(c) || p.cursor == 32) {
        p.status = 2;
        return;
      }
      break;
    case 1:
      if (c != '/') {
        p.status = 2;
        return;
      }
      p.stage = 3;
      break;
    case 3:
      if (c == ' ') {
        p.target_end = p.cursor;
        p.mark = p.cursor + 1;
        p.stage = 4;
      } else if (c < 33 || c > 126 || c == '#') {
        p.status = 2;
        return;
      }
      break;
    case 4: {
      size_t off = p.cursor - p.mark;
      char w = form[off];
      if (w == 'd' ? (c < '0' || c > '9') : c != w) {
        p.status = 2;
        return;
      }
      if (off == 5)
        p.major = c - '0';
      if (off == 7)
        p.minor = c - '0';
      if (c == '\n') {
        if (p.major != 1 || p.minor > 1) {
          p.status = 5;
          return;
        }
        p.stage = 5;
      }
      break;
    }
    case 5:
      if (c == '\r')
        p.stage = 10;
      else {
        if (++p.count > 64) {
          p.status = 3;
          return;
        }
        if (!is_tok(c)) {
          p.status = 2;
          return;
        }
        p.ns = p.cursor;
        p.stage = 6;
      }
      break;
    case 6:
      p.ne = p.cursor;
      if (c == ':')
        p.stage = 7;
      else if (!is_tok(c)) {
        p.status = 2;
        return;
      }
      break;
    case 7:
      p.mark = p.cursor;
      if (c != ' ' && c != '\t')
        p.stage = (c == '\r') ? 9 : 8;
      break;
    case 8:
      if (c == '\r')
        p.stage = 9;
      else if ((c < 32 && c != '\t') || c == 127) {
        p.status = 2;
        return;
      }
      break;
    case 9: {
      if (c != '\n') {
        p.status = 2;
        return;
      }
      size_t hi = p.cursor - 1;
      while (hi > p.mark && (b[hi - 1] == ' ' || b[hi - 1] == '\t'))
        hi--;
      std::string_view name(b + p.ns, p.ne - p.ns);
      std::string_view val(b + p.mark, hi - p.mark);
      if (ci_eq(name, "host"))
        p.hosts++;
      else if (ci_eq(name, "content-length")) {
        if (val.empty() || val.size() > 18 || p.lengths++) {
          p.status = 2;
          return;
        }
        size_t tot = 0;
        for (char ch : val) {
          if (ch < '0' || ch > '9') {
            p.status = 2;
            return;
          }
          tot = tot * 10 + size_t(ch - '0');
        }
        p.body = tot;
      } else if (ci_eq(name, "transfer-encoding"))
        p.codings++;
      else if (ci_eq(name, "connection")) {
        if (ci_eq(val, "close"))
          p.close = true;
        if (ci_eq(val, "keep-alive"))
          p.keep = true;
      }
      p.stage = 5;
      break;
    }
    case 10:
      if (c != '\n' || p.hosts > 1 || (p.minor == 1 && !p.hosts)) {
        p.status = 2;
        return;
      }
      if (p.codings) {
        p.status = (p.lengths || !p.minor) ? 2 : 4;
        return;
      }
      p.head = p.cursor + 1;
      p.cursor++;
      p.close = p.close || (!p.minor && !p.keep);
      p.status = 0;
      return;
    }
    p.cursor++;
  }
  if (p.cursor >= 8192)
    p.status = 3;
}

static size_t respond_json(char *out, size_t cap, int code, const char *reason,
                           uint64_t req_id, std::string_view body, bool head,
                           bool close) {
  int n = std::snprintf(
      out, cap,
      "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\nX-Request-Id: "
      "%llu\r\nX-Content-Type-Options: nosniff\r\nContent-Length: %zu\r\n%s\r\n",
      code, reason, (unsigned long long)req_id, body.size(),
      close ? "Connection: close\r\n" : "");
  if (n < 0 || size_t(n) > cap)
    return 0;
  size_t at = size_t(n);
  if (!head) {
    if (at + body.size() > cap)
      return 0;
    std::memcpy(out + at, body.data(), body.size());
    at += body.size();
  }
  return at;
}

static void json_escape(std::string &dst, std::string_view s) {
  dst.push_back('"');
  for (unsigned char c : s) {
    if (c == '"')
      dst += "\\\"";
    else if (c == '\\')
      dst += "\\\\";
    else if (c == '\n')
      dst += "\\n";
    else
      dst.push_back(char(c));
  }
  dst.push_back('"');
}

struct Conn {
  int fd = -1;
  uint32_t watch = 0;
  size_t have = 0, olen = 0, osent = 0;
  bool active = false, ending = false, tls_done = false;
  uint64_t until = 0;
  Parser p;
#ifdef __APPLE__
  SSLContextRef ssl = nullptr;
  int tls_dir = 0;
#endif
  std::string in, out;
};

#ifdef __APPLE__
static CFArrayRef srv_certs = nullptr;
static OSStatus ssl_r(SSLConnectionRef c, void *d, size_t *l) {
  auto *s = static_cast<Conn *>(const_cast<void *>(c));
  size_t want = *l;
  ssize_t r;
  do
    r = read(s->fd, d, want);
  while (r < 0 && errno == EINTR);
  if (r > 0) {
    *l = size_t(r);
    return size_t(r) < want ? errSSLWouldBlock : errSecSuccess;
  }
  *l = 0;
  if (r == 0)
    return errSSLClosedGraceful;
  if (errno == EAGAIN || errno == EWOULDBLOCK) {
    s->tls_dir = 1;
    return errSSLWouldBlock;
  }
  return errSSLClosedAbort;
}
static OSStatus ssl_w(SSLConnectionRef c, const void *d, size_t *l) {
  auto *s = static_cast<Conn *>(const_cast<void *>(c));
  size_t want = *l;
  ssize_t r;
  do
    r = write(s->fd, d, want);
  while (r < 0 && errno == EINTR);
  if (r > 0) {
    *l = size_t(r);
    return size_t(r) < want ? errSSLWouldBlock : errSecSuccess;
  }
  *l = 0;
  if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
    s->tls_dir = 2;
    return errSSLWouldBlock;
  }
  return errSSLClosedAbort;
}
#endif

static void sync_w(int kq, Conn &c, uint32_t idx, uint32_t want) {
  if (c.watch == want)
    return;
  struct kevent ch[2];
  int m = 0;
  uint32_t d = c.watch ^ want;
  if (d & 1)
    EV_SET(&ch[m++], uintptr_t(c.fd), EVFILT_READ,
           (want & 1) ? (EV_ADD | EV_ENABLE) : EV_DELETE, 0, 0,
           reinterpret_cast<void *>(uintptr_t(idx + 1)));
  if (d & 2)
    EV_SET(&ch[m++], uintptr_t(c.fd), EVFILT_WRITE,
           (want & 2) ? (EV_ADD | EV_ENABLE) : EV_DELETE, 0, 0,
           reinterpret_cast<void *>(uintptr_t(idx + 1)));
  if (m) {
    timespec z{0, 0};
    kevent(kq, ch, m, nullptr, 0, &z);
  }
  c.watch = want;
}

static bool parse_user_json(std::string_view raw, std::string &name,
                            std::string &email) {
  auto ws = [&](size_t &i) {
    while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t' ||
                              raw[i] == '\r' || raw[i] == '\n'))
      i++;
  };
  auto str = [&](size_t &i, std::string &out) -> bool {
    if (i >= raw.size() || raw[i] != '"')
      return false;
    i++;
    out.clear();
    while (i < raw.size() && raw[i] != '"') {
      if (raw[i] == '\\' && i + 1 < raw.size()) {
        i++;
        out.push_back(raw[i++]);
      } else
        out.push_back(raw[i++]);
    }
    if (i >= raw.size())
      return false;
    i++;
    return true;
  };
  size_t i = 0;
  ws(i);
  if (i >= raw.size() || raw[i++] != '{')
    return false;
  bool hn = false, he = false, first = true;
  while (true) {
    ws(i);
    if (i >= raw.size())
      return false;
    if (raw[i] == '}') {
      i++;
      ws(i);
      return i == raw.size() && hn && he && !name.empty() &&
             email.find('@') != std::string::npos;
    }
    if (!first && raw[i++] != ',')
      return false;
    first = false;
    ws(i);
    std::string k, v;
    if (!str(i, k))
      return false;
    ws(i);
    if (i >= raw.size() || raw[i++] != ':')
      return false;
    ws(i);
    if (!str(i, v))
      return false;
    if (k == "name") {
      name = v;
      hn = true;
    } else if (k == "email") {
      email = v;
      he = true;
    } else
      return false;
  }
}

int main(int argc, char **argv) {
  int port = argc > 1 ? std::atoi(argv[1]) : 8080;
  const char *host = argc > 2 ? argv[2] : "::";
  size_t places = argc > 3 ? size_t(std::strtoull(argv[3], nullptr, 10)) : 128;
  uint64_t limit_conns =
      argc > 4 ? std::strtoull(argv[4], nullptr, 10) : UINT64_MAX;
  bool use_tls = argc > 5 && argv[5][0];
#ifdef __APPLE__
  if (use_tls) {
    FILE *f = std::fopen(argv[5], "rb");
    if (!f)
      return 3;
    std::vector<unsigned char> p12(65536);
    size_t n = std::fread(p12.data(), 1, p12.size(), f);
    std::fclose(f);
    const char *pw_s = argc > 6 ? argv[6] : "";
    CFDataRef cd = CFDataCreate(nullptr, p12.data(), CFIndex(n));
    CFStringRef pw = CFStringCreateWithCString(nullptr, pw_s, kCFStringEncodingUTF8);
    CFMutableDictionaryRef opts = CFDictionaryCreateMutable(
        nullptr, 1, &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(opts, kSecImportExportPassphrase, pw);
    CFArrayRef items = nullptr;
    OSStatus st = SecPKCS12Import(cd, opts, &items);
    CFRelease(opts);
    CFRelease(pw);
    CFRelease(cd);
    if (st != errSecSuccess || !items || CFArrayGetCount(items) < 1)
      return 3;
    auto d = (CFDictionaryRef)CFArrayGetValueAtIndex(items, 0);
    auto id = (SecIdentityRef)CFDictionaryGetValue(d, kSecImportItemIdentity);
    const void *cv[1] = {id};
    srv_certs = CFArrayCreate(nullptr, cv, 1, &kCFTypeArrayCallBacks);
    CFRelease(items);
  }
#else
  if (use_tls)
    return 3;
#endif
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGINT, SIG_IGN);
  std::signal(SIGTERM, SIG_IGN);
  int lfd = -1, yes = 1, no = 0;
  sockaddr_in6 a6{};
  sockaddr_in a4{};
  if (std::strcmp(host, "::") == 0 || std::strcmp(host, "::1") == 0) {
    a6.sin6_family = AF_INET6;
    a6.sin6_port = htons(uint16_t(port));
    if (std::strcmp(host, "::") == 0)
      a6.sin6_addr = in6addr_any;
    else
      inet_pton(AF_INET6, host, &a6.sin6_addr);
    lfd = socket(AF_INET6, SOCK_STREAM, 0);
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (std::strcmp(host, "::") == 0)
      setsockopt(lfd, IPPROTO_IPV6, IPV6_V6ONLY, &no, sizeof no);
    if (bind(lfd, (sockaddr *)&a6, sizeof a6) || listen(lfd, 512))
      return 3;
  } else {
    a4.sin_family = AF_INET;
    a4.sin_port = htons(uint16_t(port));
    inet_pton(AF_INET, host, &a4.sin_addr);
    lfd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (bind(lfd, (sockaddr *)&a4, sizeof a4) || listen(lfd, 512))
      return 3;
  }
  fcntl(lfd, F_SETFD, FD_CLOEXEC);
  fcntl(lfd, F_SETFL, O_NONBLOCK);
  sockaddr_storage ss{};
  socklen_t sl = sizeof ss;
  getsockname(lfd, (sockaddr *)&ss, &sl);
  unsigned bound_port =
      ss.ss_family == AF_INET6 ? ntohs(((sockaddr_in6 *)&ss)->sin6_port)
                               : ntohs(((sockaddr_in *)&ss)->sin_port);
  std::printf("listening on %s://%s:%u\n", use_tls ? "https" : "http", host,
              bound_port);
  std::fflush(stdout);

  int kq = kqueue();
  struct kevent init_ev[3];
  EV_SET(&init_ev[0], uintptr_t(lfd), EVFILT_READ, EV_ADD | EV_ENABLE, 0, 0,
         nullptr);
  EV_SET(&init_ev[1], SIGINT, EVFILT_SIGNAL, EV_ADD | EV_CLEAR, 0, 0, nullptr);
  EV_SET(&init_ev[2], SIGTERM, EVFILT_SIGNAL, EV_ADD | EV_CLEAR, 0, 0, nullptr);
  kevent(kq, init_ev, 3, nullptr, 0, nullptr);

  std::vector<Conn> conns(places);
  std::vector<uint32_t> free_q;
  for (size_t i = 0; i < places; i++) {
    conns[i].in.resize(places > 256 ? 512 : 4096);
    conns[i].out.resize(places > 256 ? 512 : 1536);
    free_q.push_back(uint32_t(places - 1 - i));
  }
  std::vector<User> users;
  uint64_t next_id = 1, req_id = 1, accepted = 0;
  size_t open = 0;
  bool draining = false;

  auto close_conn = [&](uint32_t idx) {
    Conn &c = conns[idx];
    if (!c.active)
      return;
#ifdef __APPLE__
    if (c.ssl) {
      SSLClose(c.ssl);
      CFRelease(c.ssl);
      c.ssl = nullptr;
    }
#endif
    close(c.fd);
    c.fd = -1;
    c.active = false;
    c.watch = 0;
    c.have = c.olen = c.osent = 0;
    c.ending = c.tls_done = false;
    c.p.reset();
    free_q.push_back(idx);
    open--;
  };

  auto drive = [&](uint32_t idx) {
    Conn &c = conns[idx];
#ifdef __APPLE__
    if (use_tls && !c.tls_done) {
      c.tls_dir = 0;
      OSStatus st = SSLHandshake(c.ssl);
      if (st == errSSLWouldBlock) {
        sync_w(kq, c, idx, uint32_t(c.tls_dir ? c.tls_dir : 1));
        return true;
      }
      if (st != errSecSuccess)
        return false;
      c.tls_done = true;
    }
#endif
    for (;;) {
      if (c.olen > 0) {
        while (c.osent < c.olen) {
          ssize_t r = 0;
#ifdef __APPLE__
          if (use_tls) {
            size_t put = 0;
            c.tls_dir = 0;
            OSStatus st =
                SSLWrite(c.ssl, c.out.data() + c.osent, c.olen - c.osent, &put);
            if (put > 0)
              r = ssize_t(put);
            else if (st == errSSLWouldBlock) {
              sync_w(kq, c, idx, uint32_t(c.tls_dir ? c.tls_dir : 2));
              return true;
            } else
              return false;
          } else
#endif
          {
            r = write(c.fd, c.out.data() + c.osent, c.olen - c.osent);
            if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
              sync_w(kq, c, idx, 2);
              return true;
            }
            if (r <= 0)
              return false;
          }
          c.osent += size_t(r);
        }
        c.olen = c.osent = 0;
        if (c.ending || draining)
          return false;
      }
      if (!c.have) {
        sync_w(kq, c, idx, 1);
        return true;
      }
      parse_step(c.p, c.in.data(), c.have);
      if (c.p.status == 1) {
        sync_w(kq, c, idx, 1);
        return true;
      }
      if (c.p.status != 0) {
        c.olen = respond_json(c.out.data(), c.out.size(), 400, "Bad Request",
                              req_id++, "{\"error\":\"bad request\"}", false,
                              true);
        c.ending = true;
        c.p.reset();
        continue;
      }
      if (c.have < c.p.head + c.p.body) {
        sync_w(kq, c, idx, 1);
        return true;
      }
      std::string_view tgt(c.in.data() + c.p.target,
                           c.p.target_end - c.p.target);
      bool head = c.p.method == 2;
      if (tgt == "/health") {
        c.olen = respond_json(c.out.data(), c.out.size(), 200, "OK", req_id++,
                              "{\"status\":\"ok\"}", head, c.p.close);
      } else if (tgt == "/users" && (c.p.method == 1 || head)) {
        std::string b = "{\"users\":[";
        for (size_t i = 0; i < users.size(); i++) {
          if (i)
            b.push_back(',');
          b += "{\"id\":" + std::to_string(users[i].id) + ",\"name\":";
          json_escape(b, users[i].name);
          b += ",\"email\":";
          json_escape(b, users[i].email);
          b.push_back('}');
        }
        b += "]}";
        c.olen = respond_json(c.out.data(), c.out.size(), 200, "OK", req_id++,
                              b, head, c.p.close);
      } else if (tgt == "/users" && c.p.method == 3) {
        std::string name, email;
        std::string_view raw(c.in.data() + c.p.head, c.p.body);
        if (!parse_user_json(raw, name, email)) {
          c.olen = respond_json(c.out.data(), c.out.size(), 422,
                                "Unprocessable Content", req_id++,
                                "{\"error\":\"invalid user\",\"status\":422}",
                                false, c.p.close);
        } else {
          User u{next_id++, name, email};
          users.push_back(u);
          std::string b = "{\"id\":" + std::to_string(u.id) + ",\"name\":";
          json_escape(b, u.name);
          b += ",\"email\":";
          json_escape(b, u.email);
          b.push_back('}');
          c.olen = respond_json(c.out.data(), c.out.size(), 201, "Created",
                                req_id++, b, false, c.p.close);
        }
      } else {
        c.olen = respond_json(c.out.data(), c.out.size(), 404, "Not Found",
                              req_id++,
                              "{\"error\":\"not found\",\"status\":404}", head,
                              c.p.close);
      }
      size_t used = c.p.head + c.p.body;
      c.have -= used;
      if (c.have)
        std::memmove(c.in.data(), c.in.data() + used, c.have);
      c.ending = c.p.close;
      c.p.reset();
    }
  };

  struct kevent evs[128];
  while ((!draining && accepted < limit_conns) || open > 0) {
    timespec ts{0, 200000000};
    int n = kevent(kq, nullptr, 0, evs, 128, &ts);
    for (int i = 0; i < n; i++) {
      if (evs[i].filter == EVFILT_SIGNAL) {
        draining = true;
        struct kevent d;
        EV_SET(&d, uintptr_t(lfd), EVFILT_READ, EV_DELETE, 0, 0, nullptr);
        kevent(kq, &d, 1, nullptr, 0, nullptr);
      } else if (!evs[i].udata) {
        while (!draining && open < places && accepted < limit_conns &&
               !free_q.empty()) {
          int fd = accept(lfd, nullptr, nullptr);
          if (fd < 0)
            break;
          fcntl(fd, F_SETFD, FD_CLOEXEC);
          fcntl(fd, F_SETFL, O_NONBLOCK);
          setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
          setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
          uint32_t idx = free_q.back();
          free_q.pop_back();
          Conn &c = conns[idx];
          c.fd = fd;
          c.active = true;
          c.watch = 0;
          c.until = now_ns() + 5000000000ULL;
          c.p.reset();
#ifdef __APPLE__
          if (use_tls) {
            c.ssl = SSLCreateContext(nullptr, kSSLServerSide, kSSLStreamType);
            SSLSetIOFuncs(c.ssl, ssl_r, ssl_w);
            SSLSetConnection(c.ssl, &c);
            SSLSetProtocolVersionMin(c.ssl, kTLSProtocol12);
            SSLSetCertificate(c.ssl, srv_certs);
            c.tls_done = false;
          }
#endif
          accepted++;
          open++;
          sync_w(kq, c, idx, 1);
          if (use_tls && !drive(idx))
            close_conn(idx);
        }
      } else {
        uint32_t idx = uint32_t(reinterpret_cast<uintptr_t>(evs[i].udata)) - 1;
        Conn &c = conns[idx];
        if (!c.active)
          continue;
        bool stays = true;
        if (!c.olen && (!use_tls || c.tls_done)) {
          if (c.have >= c.in.size())
            stays = false;
          else {
#ifdef __APPLE__
            if (use_tls) {
              size_t got = 0;
              c.tls_dir = 0;
              OSStatus st = SSLRead(c.ssl, c.in.data() + c.have,
                                    c.in.size() - c.have, &got);
              if (got > 0)
                c.have += got;
              else if (st == errSSLWouldBlock) {
                sync_w(kq, c, idx, uint32_t(c.tls_dir ? c.tls_dir : 1));
                continue;
              } else
                stays = false;
            } else
#endif
            {
              ssize_t r = read(c.fd, c.in.data() + c.have, c.in.size() - c.have);
              if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                continue;
              if (r <= 0)
                stays = false;
              else
                c.have += size_t(r);
            }
          }
        }
        if (stays)
          stays = drive(idx);
        if (!stays)
          close_conn(idx);
      }
    }
  }
  close(lfd);
  close(kq);
#ifdef __APPLE__
  if (srv_certs)
    CFRelease(srv_certs);
#pragma clang diagnostic pop
#endif
  return 0;
}
