/* What can be read of a source without a parser: its edition, and in the 2026
   edition its imports, its tests and the modules that it implies. */
#include "frontend/parser.h"
#include "std/library.h"
static bool letter(unsigned c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static bool part(unsigned c) { return letter(c) || (c >= '0' && c <= '9'); }
/* Past blanks and comments, and whether a line ends there. */
static unsigned gap(const unsigned char *s, unsigned n, unsigned a,
                    bool *line) {
  *line = false;
  for (; a < n; a++) {
    if (s[a] == '#')
      while (a + 1 < n && s[a + 1] != '\n')
        a++;
    else if (s[a] == '\n')
      *line = true;
    else if (s[a] != ' ' && s[a] != '\t' && s[a] != '\r' && s[a] != '\f')
      break;
  }
  return a;
}
static Span word_at(const unsigned char *s, unsigned n, unsigned a) {
  Span w = {a, a};
  if (a < n && letter(s[a]))
    while (w.end < n && part(s[w.end]))
      w.end++;
  return w;
}
static bool same(const unsigned char *s, Span w, const char *text) {
  return strlen(text) == w.end - w.start &&
         !memcmp(s + w.start, text, strlen(text));
}
bool edition_imports(const unsigned char *s, size_t bytes, Span names[MODULES],
                     unsigned char standard[MODULES], unsigned *count,
                     Error *error) {
  static const char *const edition[] = {"io",  "args", "fs",   "text", "net",
                                        "http", "json", "netx", "web"};
  *count = 0;
  if (!utf8_source(s, bytes, error))
    return false;
  const unsigned n = (unsigned)bytes;
  bool line;
  for (unsigned a = gap(s, n, 0, &line);;) {
    Span w = word_at(s, n, a);
    if (!same(s, w, "use"))
      return true;
    w = word_at(s, n, gap(s, n, w.end, &line));
    unsigned char how = 0;
    if (!line && same(s, w, "std") && w.end < n && s[w.end] == '.') {
      w = word_at(s, n, w.end + 1);
      how = LIBRARY_NAME;
    }
    if (line || w.start == w.end) {
      *error = (Error){103, w, "expected identifier", 0};
      return false;
    }
    for (unsigned k = 0; !how && k < sizeof edition / sizeof *edition; k++)
      if (same(s, w, edition[k])) {
        how = EDITION_NAME;
        break;
      }
    if (*count == MODULES) {
      *error = (Error){2, w, "module limit", 0};
      return false;
    }
    standard[*count] = how;
    names[(*count)++] = w;
    a = gap(s, n, w.end, &line);
    if (!line && a < n) {
      *error = (Error){102, {a, a + 1}, "expected the end of the line", 0};
      return false;
    }
  }
}
/* Too much is implied at worst, never too little. */
bool edition_implies(const unsigned char *s, size_t bytes, unsigned use) {
  const unsigned n = (unsigned)bytes;
  bool line, web = false, json_mod = false, reads = false;
  if (use >= USE_SITE) {
    Span names[MODULES];
    unsigned char standard[MODULES];
    unsigned count;
    Error e;
    if (!edition_imports(s, bytes, names, standard, &count, &e))
      return false;
    for (unsigned k = 0; k < count; k++) {
      web |= standard[k] == EDITION_NAME && same(s, names[k], "web");
      json_mod |= standard[k] == EDITION_NAME && same(s, names[k], "json");
    }
    if (use == USE_SITE)
      return web;
    if (use == USE_MODEL)
      return web || json_mod;
    if (!web)
      return false;
  }
  for (unsigned a = 0; (a = gap(s, n, a, &line)) < n;) {
    const Span w = word_at(s, n, a);
    if (w.end > w.start) {
      if (use == USE_CONSOLE ? same(s, w, "print") || same(s, w, "print_error")
          : use == USE_MODEL ? same(s, w, "json")
          : use == USE_SERVE ? same(s, w, "listen") ||
                                   same(s, w, "listen_tls") ||
                                   same(s, w, "put_stream") ||
                                   same(s, w, "post_stream") ||
                                   same(s, w, "get_stream")
                             : same(s, w, "Text") || same(s, w, "print") ||
                                   same(s, w, "copy"))
        return true;
      a = w.end;
      continue;
    }
    const unsigned next = a + 1 < n ? s[a + 1] : 0;
    reads = s[a] == '"' || (s[a] == '.' && letter(next)) ||
            ((s[a] == '=' || s[a] == '!') && next == '=');
    if (use == USE_CORE && reads)
      return true;
    if (s[a] == '"') /* a sign in it begins no comment */
      for (a++; a < n && s[a] != '"' && s[a] != '\n'; a++)
        a += s[a] == '\\';
    a++;
  }
  return false;
}
Edition detect_edition(const unsigned char *s, size_t bytes) {
  const unsigned n = bytes < BYTES ? (unsigned)bytes : BYTES;
  unsigned a = 0;
  while (a < n && (s[a] == ' ' || s[a] == '\n' || s[a] == '\t' ||
                   s[a] == '\r' || s[a] == '\f'))
    a++;
  if (a < n && s[a] == '#')
    return EDITION_2026;
  bool line;
  Span w = word_at(s, n, a);
  if (same(s, w, "pub"))
    w = word_at(s, n, gap(s, n, w.end, &line));
  if (same(s, w, "generic"))
    w = word_at(s, n, gap(s, n, w.end, &line));
  if (a == n || same(s, w, "import") || same(s, w, "fn"))
    return EDITION_CLASSIC;
  const bool enum_ = same(s, w, "enum");
  if (!enum_ && !same(s, w, "struct"))
    return EDITION_2026;
  w = word_at(s, n, gap(s, n, w.end, &line));
  a = gap(s, n, w.end, &line);
  if (enum_ && a < n && s[a] == ':') {
    w = word_at(s, n, gap(s, n, a + 1, &line));
    a = gap(s, n, w.end, &line);
  }
  return a < n && s[a] == '{' ? EDITION_CLASSIC : EDITION_2026;
}
bool find_test(const unsigned char *s, size_t bytes, unsigned k, Span *name_) {
  const unsigned n = bytes < BYTES ? (unsigned)bytes : BYTES;
  for (unsigned a = 0; a < n;) {
    unsigned b = a;
    while (b < n && (s[b] == ' ' || s[b] == '\t'))
      b++;
    if (n - b > 6 && !memcmp(s + b, "test \"", 6) && !--k) {
      name_->start = b + 5;
      for (b += 6; b < n && s[b] != '"' && s[b] != '\n'; b++)
        b += s[b] == '\\';
      name_->end = b < n ? b + 1 : n;
      return true;
    }
    while (a < n && s[a] != '\n')
      a++;
    a++;
  }
  return false;
}
