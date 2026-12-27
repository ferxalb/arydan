/* std::http against a reader of its own: this file reads a request one byte at
   a time with a state for each place of the grammar, where the library looks
   ahead through a buffer. Written cases have their result beside them, then
   requests that are put together from good and bad pieces and damaged. The
   native code of the same program has to say the same. No request may trap. */
#include "../differential/run.h"
#include "../stream.h"
#include "backend/native/native.h"
#include "once.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
enum { OK, PARTIAL, INVALID, LARGE, CODING, VERSION };
enum { OTHER, GET, HEAD, POST, PUT, DELETE, OPTIONS, PATCH };
enum { LIMIT = 8192, LINES = 64 };
typedef struct {
  unsigned status, method, minor, close;
  uint64_t target, target_end, head, body;
} Request;
/* The reader of this file. */
static Request ends(unsigned status) {
  return (Request){.status = status, .close = 1};
}
static bool one_of(unsigned char c, const char *these) {
  return c && strchr(these, c);
}
static bool alphabetic(unsigned char c) {
  return (c | 32) >= 'a' && (c | 32) <= 'z';
}
static bool token(unsigned char c) {
  return alphabetic(c) || (c >= '0' && c <= '9') ||
         one_of(c, "!#$%&'*+-.^_`|~");
}
static bool alike(const unsigned char *a, size_t n, const char *b) {
  size_t k = 0;
  while (k < n && b[k] && (alphabetic(a[k]) ? a[k] | 32 : a[k]) == b[k])
    k++;
  return k == n && !b[k];
}
static bool listed(const unsigned char *v, size_t n, const char *word) {
  for (size_t from = 0; from <= n;) {
    size_t to = from;
    while (to < n && v[to] != ',')
      to++;
    size_t low = from, high = to;
    while (low < high && one_of(v[low], " \t"))
      low++;
    while (high > low && one_of(v[high - 1], " \t"))
      high--;
    if (alike(v + low, high - low, word))
      return true;
    from = to + 1;
  }
  return false;
}
static Request reads(const unsigned char *b, size_t whole) {
  static const char *const methods[] = {"",    "GET",    "HEAD",    "POST",
                                        "PUT", "DELETE", "OPTIONS", "PATCH"};
  static const char form[] = "HTTP/d.d\r\n";
  enum {
    METHOD,
    FIRST,
    STAR,
    TARGET,
    FORM,
    LINE,
    NAME,
    BEFORE,
    VALUE,
    FEED,
    LAST
  };
  const size_t n = whole < LIMIT ? whole : LIMIT;
  unsigned state = METHOD, count = 0, hosts = 0, codings = 0, lengths = 0,
           major = 0;
  bool shut = false, keep = false;
  size_t mark = 0, name = 0, named = 0;
  Request r = {0};
  for (size_t k = 0; k < n; k++) {
    const unsigned char c = b[k];
    switch (state) {
    case METHOD:
      if (c == ' ' && k) {
        for (unsigned m = 1; m < 8; m++)
          if (strlen(methods[m]) == k && !memcmp(b, methods[m], k))
            r.method = m;
        r.target = k + 1;
        state = FIRST;
      } else if (!token(c) || k == 32) {
        return ends(INVALID);
      }
      break;
    case FIRST:
      if (c != '/' && !(c == '*' && r.method == OPTIONS))
        return ends(INVALID);
      state = c == '/' ? TARGET : STAR;
      break;
    case STAR:
    case TARGET:
      if (c == ' ') {
        r.target_end = k;
        mark = k + 1;
        state = FORM;
      } else if (state == STAR || c < 33 || c > 126 || c == '#') {
        return ends(INVALID);
      }
      break;
    case FORM: {
      const char wants = form[k - mark];
      if (wants == 'd' ? c < '0' || c > '9' : c != wants)
        return ends(INVALID);
      if (k - mark == 5)
        major = c - '0';
      if (k - mark == 7)
        r.minor = c - '0';
      if (c == '\n') {
        if (major != 1 || r.minor > 1)
          return ends(VERSION);
        state = LINE;
      }
      break;
    }
    case LINE:
      if (c == '\r') {
        state = LAST;
        break;
      }
      if (count++ == LINES)
        return ends(LARGE);
      if (!token(c))
        return ends(INVALID);
      name = k;
      state = NAME;
      break;
    case NAME:
      named = k;
      if (c == ':')
        state = BEFORE;
      else if (!token(c))
        return ends(INVALID);
      break;
    case BEFORE:
      mark = k;
      if (one_of(c, " \t"))
        break;
      state = VALUE; /* fall through */
    case VALUE:
      if (c == '\r')
        state = FEED;
      else if ((c < 32 && c != '\t') || c == 127)
        return ends(INVALID);
      break;
    case FEED: {
      if (c != '\n')
        return ends(INVALID);
      const unsigned char *v = b + mark, *is = b + name;
      size_t size = k - 1 - mark;
      while (size && one_of(v[size - 1], " \t"))
        size--;
      named -= name;
      if (alike(is, named, "host")) {
        hosts++;
        for (size_t j = 0; j < size; j++)
          if (v[j] < 33 || v[j] > 126 || one_of(v[j], ",/"))
            return ends(INVALID);
      } else if (alike(is, named, "content-length")) {
        if (lengths++ || !size || size > 18)
          return ends(INVALID);
        for (size_t j = 0; j < size; j++) {
          if (v[j] < '0' || v[j] > '9')
            return ends(INVALID);
          r.body = r.body * 10 + (v[j] - '0');
        }
      } else if (alike(is, named, "transfer-encoding")) {
        codings++;
      } else if (alike(is, named, "connection")) {
        shut |= listed(v, size, "close");
        keep |= listed(v, size, "keep-alive");
      }
      state = LINE;
      break;
    }
    default: /* LAST */
      if (c != '\n' || hosts > 1 || (r.minor && !hosts))
        return ends(INVALID);
      if (codings)
        return ends(lengths || !r.minor ? INVALID : CODING);
      r.head = k + 1;
      r.close = shut || (!r.minor && !keep);
      return r;
    }
  }
  return ends(n == LIMIT ? LARGE : PARTIAL);
}
/* Everything that a request says as one number, here and in the program. */
static uint64_t digest(const Request *r) {
  const uint64_t part[] = {r->status, r->method,     r->minor, r->close,
                           r->target, r->target_end, r->head,  r->body};
  uint64_t all = 0;
  for (unsigned k = 0; k < 8; k++)
    all = all * UINT64_C(1000003) + part[k];
  return all;
}
static const char parser[] =
    "import std::args import std::http "
    "fn put(all:u64,part:u64){wrapping_add(wrapping_mul(all,1000003),part)} "
    "fn main(){let mut b=own(u8,10000) let n=args::get(0,b) "
    "let r=http::parse(b[..n.count]) "
    "let mut shut=0 if r.close{shut=1} "
    "let mut a=put(cast(u64,cast(u8,r.status)),cast(u64,cast(u8,r.method))) "
    "a=put(put(a,cast(u64,r.minor)),shut) "
    "put(put(put(put(a,r.target),r.target_end),r.head),r.body)}";
static Program *program;
#if RUNS_NATIVE
static Loaded native;
#endif
static Program *build(const char *text) {
  Error e = {0};
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  if (!p)
    fprintf(stderr, "E%u %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(p);
  return p;
}
static unsigned long tried, by_status[6];
static void check(const unsigned char *b, size_t n, const Request *is) {
  /* Exactly as long as it is, so that a sanitizer sees a read past it. */
  unsigned char *own = malloc(n ? n : 1);
  REQUIRE(own);
  memcpy(own, b, n);
  const Request read = reads(own, n), *want = is ? is : &read;
  const Argument argument = {own, n};
  const Grants grants = {NULL, NULL, &argument, 1, NULL, NULL};
  uint64_t v = 0;
  Error e;
  const bool ran = evaluate_granted(program, &grants, &v, &e);
  bool same = ran && v == digest(want) && digest(&read) == digest(want);
#if RUNS_NATIVE
  static const uint64_t none[8];
  run_grants = &grants;
  const Outcome o = run_call(&native, native.main, none);
  run_grants = NULL;
  same = same && !o.trapped && !o.broken && !o.kept && o.value == v;
#endif
  if (!same) {
    fprintf(stderr, "status %u here, %s, on\n%.*s\n", read.status,
            ran ? "another request there" : "a trap there", (int)n,
            (const char *)own);
    exit(1);
  }
  free(own);
  tried++;
  by_status[read.status]++;
}
static void says(const char *text, unsigned status) {
  const Request r = reads((const unsigned char *)text, strlen(text));
  if (r.status != status)
    fprintf(stderr, "status %u, not %u, of\n%s\n", r.status, status, text);
  REQUIRE(r.status == status);
  check((const unsigned char *)text, strlen(text), NULL);
}
#define ONE "GET / HTTP/1.1\r\n"
#define H "Host: a\r\n"
static void written(void) {
  static const struct {
    const char *text;
    Request is;
  } good[] = {
      {"GET /health HTTP/1.1\r\nHost: a\r\n\r\n",
       {OK, GET, 1, 0, 4, 11, 33, 0}},
      {"GET / HTTP/1.0\r\n\r\n", {OK, GET, 0, 1, 4, 5, 18, 0}},
      {"HEAD / HTTP/1.0\r\nConnection: Keep-Alive\r\n\r\n",
       {OK, HEAD, 0, 0, 5, 6, 43, 0}},
      {"POST /a?b=c HTTP/1.1\r\nhost:x:80\r\nCONTENT-LENGTH: \t 12 \t\r\n\r\n",
       {OK, POST, 1, 0, 5, 11, 59, 12}},
      {"OPTIONS * HTTP/1.1\r\nHost:\r\nConnection: x , CLOSE\r\n\r\n",
       {OK, OPTIONS, 1, 1, 8, 9, 52, 0}},
      {"PUT /~!$&'()*+,;=:@%20 HTTP/1.1\r\n" H "\r\n",
       {OK, PUT, 1, 0, 4, 22, 44, 0}},
      {"DELETE / HTTP/1.1\r\n" H "X: \x80\xff\ty\r\n\r\n",
       {OK, DELETE, 1, 0, 7, 8, 39, 0}},
      {"PATCH / HTTP/1.1\r\n" H "Content-Length: 999999999999999999\r\n\r\n",
       {OK, PATCH, 1, 0, 6, 7, 65, UINT64_C(999999999999999999)}},
      {"get / HTTP/1.1\r\n" H "\r\nrest", {OK, OTHER, 1, 0, 4, 5, 27, 0}},
      {"ABCDEFGHIJKLMNOPQRSTUVWXYZ012345 / HTTP/1.1\r\n" H "\r\n",
       {OK, OTHER, 1, 0, 33, 34, 56, 0}}};
  for (unsigned k = 0; k < sizeof good / sizeof *good; k++) {
    const size_t n = strlen(good[k].text);
    check((const unsigned char *)good[k].text, n, &good[k].is);
    /* Every part of one is the start of a request and no error. */
    for (size_t part = 0; part < good[k].is.head; part++) {
      const Request r = ends(PARTIAL);
      check((const unsigned char *)good[k].text, part, &r);
    }
  }
  static const struct {
    const char *text;
    unsigned status;
  } bad[] = {{" GET / HTTP/1.1\r\n", INVALID},
             {"\r\nGET / HTTP/1.1\r\n", INVALID},
             {"G(T / HTTP/1.1\r\n", INVALID},
             {"GET  / HTTP/1.1\r\n", INVALID},
             {"GET /  HTTP/1.1\r\n", INVALID},
             {"GET\t/ HTTP/1.1\r\n", INVALID},
             {"GET /a\x7f HTTP/1.1\r\n", INVALID},
             {"GET /a\x80 HTTP/1.1\r\n", INVALID},
             {"GET /#a HTTP/1.1\r\n", INVALID},
             {"GET * HTTP/1.1\r\n", INVALID},
             {"OPTIONS *a HTTP/1.1\r\n", INVALID},
             {"GET x://a/ HTTP/1.1\r\n", INVALID},
             {"CONNECT a:80 HTTP/1.1\r\n", INVALID},
             {"GET /\r\n", INVALID},
             {"GET / HTTP/1.1\n", INVALID},
             {"GET / HTTP/1.1 \r\n", INVALID},
             {"GET / http/1.1\r\n", INVALID},
             {"GET / HTTP/11\r\n", INVALID},
             {"GET / HTTP/1.x\r\n", INVALID},
             {"GET / HTTP/1.2\r\n", VERSION},
             {"GET / HTTP/0.9\r\n", VERSION},
             {"GET / HTTP/2.0\r\n", VERSION},
             {ONE "\r\n", INVALID}, /* no host */
             {ONE H H "\r\n", INVALID},
             {ONE "Host: a b\r\n\r\n", INVALID},
             {ONE "Host: a,b\r\n\r\n", INVALID},
             {ONE "Host: a/b\r\n\r\n", INVALID},
             {ONE "Host : a\r\n\r\n", INVALID},
             {ONE " Host: a\r\n\r\n", INVALID},
             {ONE H " folded\r\n\r\n", INVALID},
             {ONE H ": a\r\n\r\n", INVALID},
             {ONE H "A\r\n\r\n", INVALID},
             {ONE H "A: b\n\r\n", INVALID},
             {ONE H "A: b\rc\r\n\r\n", INVALID},
             {ONE H "A: \x01\r\n\r\n", INVALID},
             {ONE H "\rX", INVALID},
             {ONE H "Content-Length: \r\n\r\n", INVALID},
             {ONE H "Content-Length: +1\r\n\r\n", INVALID},
             {ONE H "Content-Length: -1\r\n\r\n", INVALID},
             {ONE H "Content-Length: 0x1\r\n\r\n", INVALID},
             {ONE H "Content-Length: 1 2\r\n\r\n", INVALID},
             {ONE H "Content-Length: 1,1\r\n\r\n", INVALID},
             {ONE H "Content-Length: 1\r\nContent-Length: 1\r\n\r\n", INVALID},
             {ONE H "Content-Length: 1000000000000000000\r\n\r\n", INVALID},
             {ONE H "Content-Length: 0000000000000000001\r\n\r\n", INVALID},
             {ONE H "Transfer-Encoding: chunked\r\n\r\n", CODING},
             {ONE H "Transfer-Encoding:\r\n\r\n", CODING},
             {ONE H "Transfer-Encoding: chunked\r\nContent-Length: 1\r\n\r\n",
              INVALID},
             {ONE H "Content-Length: 1\r\nTransfer-Encoding: chunked\r\n\r\n",
              INVALID},
             {"GET / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n", INVALID},
             {"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456 / HTTP/1.1\r\n", INVALID}};
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++)
    says(bad[k].text, bad[k].status);
  const unsigned char zero[] = "GET /\0 HTTP/1.1\r\n";
  const Request r = ends(INVALID);
  check(zero, sizeof zero - 1, &r);
}
/* Heads and numbers of fields at the limits, one below and one above. */
static void limits(void) {
  static unsigned char b[LIMIT + 200];
  static const char tail[] = " HTTP/1.1\r\n" H "\r\n";
  const size_t t = sizeof tail - 1;
  for (int by = -2; by <= 2; by++) {
    const size_t n = (size_t)(LIMIT + by);
    memset(b, 'a', sizeof b);
    memcpy(b, "GET /", 5);
    memcpy(b + n - t, tail, t);
    Request r = ends(LARGE);
    if (by <= 0)
      r = (Request){OK, GET, 1, 0, 4, n - t, n, 0};
    check(b, n, &r);
    /* What follows a head does not make it larger. */
    check(b, n + 100, &r);
    r = ends(n - 1 >= LIMIT ? LARGE : PARTIAL);
    check(b, n - 1, &r);
  }
  for (unsigned fields = LINES - 1; fields <= LINES + 1; fields++) {
    size_t n = (size_t)snprintf((char *)b, sizeof b, ONE H);
    for (unsigned k = 1; k < fields; k++)
      n += (size_t)snprintf((char *)b + n, sizeof b - n, "F%u: v\r\n", k);
    n += (size_t)snprintf((char *)b + n, sizeof b - n, "\r\n");
    Request r = ends(LARGE);
    if (fields <= LINES)
      r = (Request){OK, GET, 1, 0, 4, 5, n, 0};
    check(b, n, &r);
  }
}
static uint64_t seed = 5;
static unsigned pick(unsigned n) {
  seed = seed * UINT64_C(6364136223846793005) + 1;
  return (unsigned)(seed >> 33) % n;
}
#define PICK(list) list[pick(sizeof list / sizeof *list)]
/* Requests from pieces, most of them good, with some bytes changed, taken away
   or put in. */
static void random_requests(unsigned long count) {
  static const char *const method[] = {"GET",     "HEAD",  "POST", "PUT",
                                       "OPTIONS", "PATCH", "Get",  "X-Y"},
                           *const target[] = {"/", "/health", "/a/b?c=d&e",
                                              "*", "/%00",    "",
                                              "a", "/\"<>"},
                           *const form[] = {"HTTP/1.1\r\n", "HTTP/1.1\r\n",
                                            "HTTP/1.1\r\n", "HTTP/1.0\r\n",
                                            "HTTP/1.0\r\n", "HTTP/1.3\r\n",
                                            "HTTP/3.1\r\n", "HTTP/1.1\n"},
                           *const field[] = {
                               "Host: a.example\r\n",
                               "hOST:\t127.0.0.1:80 \t\r\n",
                               "Content-Length: 5\r\n",
                               "content-length:000000000000000017\r\n",
                               "Content-Length: 5, 5\r\n",
                               "Connection: close\r\n",
                               "Connection: keep-alive, x\r\n",
                               "Connection:,, closed ,\tkeep-alive\r\n",
                               "Transfer-Encoding: gzip, chunked\r\n",
                               "Accept: */*\r\n",
                               "X-Empty:\r\n",
                               "X-Space: a  b\t c\r\n",
                               "X_y!#$%&'*+-.^`|~9: \"(),/:;<=>?@[\\]{}\r\n",
                               "Bad Name: 1\r\n",
                               "Hos: a\r\n",
                               "Hostt: a\r\n"};
  static const unsigned char odd[] = "\r\n\t :,/*#%\0\x1f\x7f\x80\xff"
                                     "09AZaz";
  unsigned char b[2000];
  for (unsigned long k = 0; k < count; k++) {
    size_t n =
        (size_t)snprintf((char *)b, sizeof b, "%s %s %s", PICK(method),
                         target[pick(3) ? pick(3) : pick(8)], PICK(form));
    if (pick(8))
      n += (size_t)snprintf((char *)b + n, sizeof b - n, "%s", field[pick(2)]);
    for (unsigned f = pick(5); f > 0; f--)
      n += (size_t)snprintf((char *)b + n, sizeof b - n, "%s",
                            field[2 + pick(pick(2) ? 11 : 14)]);
    n += (size_t)snprintf((char *)b + n, sizeof b - n, "\r\n");
    for (unsigned changes = pick(2) ? 0 : 1 + pick(3); changes > 0; changes--) {
      const size_t at = pick((unsigned)n);
      const unsigned way = pick(4);
      if (!way) {
        memmove(b + at, b + at + 1, --n - at);
      } else if (way == 1) {
        memmove(b + at + 1, b + at, n++ - at);
        b[at] = odd[pick(sizeof odd - 1)];
      } else {
        b[at] = way == 2 ? odd[pick(sizeof odd - 1)] : (unsigned char)pick(256);
      }
    }
    check(b, pick(4) ? n : pick((unsigned)n + 1), NULL);
  }
}
/* The other half: what is written, and that it fits or is not there at all. */
static char given[600];
static size_t gave;
static uint64_t no_read(void *context, unsigned char *to, size_t n) {
  (void)context, (void)to, (void)n;
  exit(1);
}
static uint64_t take(void *context, Stream to, const unsigned char *from,
                     size_t n) {
  (void)context;
  REQUIRE(to == STREAM_OUT && n <= sizeof given - gave);
  memcpy(given + gave, from, n);
  gave += n;
  return n;
}
/* What a program answered, beside what is written here for it. */
static void answered(uint64_t v, size_t room, const char *text) {
  const size_t n = text ? strlen(text) : 0;
  if (!text)
    REQUIRE(v == INVALID && !gave);
  else if (room < n)
    REQUIRE(v == LARGE && !gave);
  else
    REQUIRE(v == n * 10 + OK && gave == n && !memcmp(given, text, n));
}
static void responses(void) {
  static const struct {
    const char *code, *extra, *body, *head, *close, *text;
  } cases[] = {
      {"200", "A: b\\r\\n", "hello", "false", "false",
       "HTTP/1.1 200 OK\r\nA: b\r\nContent-Length: 5\r\n\r\nhello"},
      {"200", "", "hello", "true", "true",
       "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\n"},
      {"204", "", "", "false", "false", "HTTP/1.1 204 No Content\r\n\r\n"},
      {"304", "", "", "false", "false", "HTTP/1.1 304 \r\n\r\n"},
      /* These two have no body, whatever the caller hands over: a client would
         take it for the start of the next answer. */
      {"204", "A: b\\r\\n", "hello", "false", "false",
       "HTTP/1.1 204 No Content\r\nA: b\r\n\r\n"},
      {"204", "", "hello", "true", "true",
       "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n"},
      {"304", "", "hello", "false", "false", "HTTP/1.1 304 \r\n\r\n"},
      {"304", "", "hello", "false", "true",
       "HTTP/1.1 304 \r\nConnection: close\r\n\r\n"},
      {"400", "", "", "false", "true",
       "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: "
       "close\r\n\r\n"},
      {"404", "", "0123456789", "false", "false",
       "HTTP/1.1 404 Not Found\r\nContent-Length: 10\r\n\r\n0123456789"},
      {"405", "", "", "false", "false",
       "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\n\r\n"},
      {"408", "", "", "false", "false",
       "HTTP/1.1 408 Request Timeout\r\nContent-Length: 0\r\n\r\n"},
      {"413", "", "", "false", "false",
       "HTTP/1.1 413 Content Too Large\r\nContent-Length: 0\r\n\r\n"},
      {"431", "", "", "false", "false",
       "HTTP/1.1 431 Request Header Fields Too Large\r\nContent-Length: "
       "0\r\n\r\n"},
      {"500", "", "", "false", "false",
       "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\n\r\n"},
      {"501", "", "", "false", "false",
       "HTTP/1.1 501 Not Implemented\r\nContent-Length: 0\r\n\r\n"},
      {"505", "", "", "false", "false",
       "HTTP/1.1 505 HTTP Version Not Supported\r\nContent-Length: "
       "0\r\n\r\n"},
      {"999", "", "", "false", "false",
       "HTTP/1.1 999 \r\nContent-Length: 0\r\n\r\n"},
      {"199", "", "", "false", "false", NULL},
      {"1000", "", "", "false", "false", NULL},
      {"18446744073709551615", "", "", "false", "false", NULL}};
  const Host streams = {NULL, no_read, take};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    const size_t n = cases[k].text ? strlen(cases[k].text) : 0;
    for (size_t room = n > 2 ? n - 2 : 0; room <= n + 1; room++) {
      char text[900];
      snprintf(text, sizeof text,
               "import std::http import std::io fn main(){"
               "let mut b=own(u8,%zu) "
               "let r=http::respond(b,%s,b\"%s\",b\"%s\",%s,%s) "
               "io::write_all(b[..r.count]).count*10"
               "+cast(u64,cast(u8,r.status))}",
               room, cases[k].code, cases[k].extra, cases[k].body,
               cases[k].head, cases[k].close);
      Program *p = build(text);
      uint64_t v = 0;
      Error e;
      gave = 0;
      REQUIRE(evaluate_with(p, &streams, &v, &e));
      answered(v, room, cases[k].text);
      Object o;
      REQUIRE(emit_native(p, find_target("x86_64-linux"), &o, &e));
#if RUNS_NATIVE
      static Loaded loaded;
      static const uint64_t none[8];
      REQUIRE(run_load(&loaded, &o, NULL, 0));
      gave = 0;
      run_host = &streams;
      const Outcome r = run_call(&loaded, loaded.main, none);
      run_host = NULL;
      REQUIRE(!r.trapped && !r.broken && !r.held && !r.kept);
      answered(r.value, room, cases[k].text);
#endif
      free_object(&o);
      release(p);
    }
  }
  static const unsigned code[] = {200, 400, 400, 431, 501, 505};
  for (unsigned k = 0; k < 6; k++) {
    char text[120];
    snprintf(text, sizeof text,
             "import std::http fn main(){http::code_of(cast(http::Status,%uu8))"
             "}",
             k);
    Program *p = build(text);
    uint64_t v = 0;
    Error e;
    REQUIRE(evaluate(p, &v, &e) && v == code[k]);
    release(p);
  }
}
int main(int argc, char **argv) {
  program = build(parser);
#if RUNS_NATIVE
  Object o;
  Error e;
  Observer once = {0};
  REQUIRE(emit_observed(program, find_target("x86_64-linux"), &o, &e, &once) &&
          !once.repeated && run_load(&native, &o, NULL, 0));
  free_object(&o);
#endif
  written();
  limits();
  random_requests(argc > 1 ? strtoul(argv[1], NULL, 10) : 20000);
  responses();
  release(program);
  printf("requests: %lu", tried);
  for (unsigned k = 0; k < 6; k++) {
    printf(", %lu", by_status[k]);
    REQUIRE(by_status[k] > 5 || argc > 1);
  }
  puts("");
  return 0;
}
