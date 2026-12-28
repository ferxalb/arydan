/* The layout of sources: cases that are written out, and every source given on
   the command line, which has to stay the same program, keep its lines and need
   no second layout. Files are made in a directory of its own. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "../../driver/format.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static char path[64];
static void put(const char *s, size_t n) {
  FILE *f = fopen(path, "wb");
  REQUIRE(f && fwrite(s, 1, n, f) == n);
  REQUIRE(!fclose(f));
}
static size_t get(const char *from, char *s, size_t room) {
  FILE *f = fopen(from, "rb");
  REQUIRE(f);
  const size_t n = fread(s, 1, room - 1, f);
  REQUIRE(!fclose(f) && n < room - 1);
  s[n] = 0;
  return n;
}
static void lays_out(int line, Edition e, const char *s, const char *want) {
  static char got[BYTES];
  put(s, strlen(s));
  const bool same = !strcmp(s, want);
  const Layout seen = format_file(path, e, true);
  REQUIRE(get(path, got, sizeof got) == strlen(s) && !strcmp(got, s));
  const Layout done = format_file(path, e, false);
  get(path, got, sizeof got);
  if (seen != (same ? LAID_OUT : CHANGED) || done != seen ||
      strcmp(got, want) != 0 || format_file(path, e, true) != LAID_OUT) {
    fprintf(stderr, "line %d: %d %d\n%s---\n%s", line, seen, done, got, want);
    exit(1);
  }
}
#define MODERN(s, want) lays_out(__LINE__, EDITION_2026, s, want)
#define CLASSIC(s, want) lays_out(__LINE__, EDITION_CLASSIC, s, want)
static void cases(void) {
  MODERN("", "");
  MODERN("x=1", "x = 1\n");
  MODERN("def f( a,b )\na+b*-1\nend", "def f(a, b)\n    a + b * -1\nend\n");
  MODERN("def f(a)\n  if a==1\n  2\n  else if a>2\n 3\n   else\n4\nend\nend\n",
         "def f(a)\n    if a == 1\n        2\n    else if a>2\n        3\n"
         "    else\n        4\n    end\nend\n");
  MODERN("x = \"a  {  b  }  # no\"   #  yes  \n",
         "x = \"a  {  b  }  # no\" #  yes\n");
  MODERN("a = [1,\n2,\n3]\nb = f(\nx: 1 ,\n)\n",
         "a = [1,\n    2,\n    3]\nb = f(\n    x: 1,\n)\n");
  MODERN("\n\n\ndef f()\n\n\n\n1\n\nend\n\n\n\n",
         "def f()\n\n    1\nend\n");
  MODERN("a = 1 +\n2\nb = 'x'\n", "a = 1 +\n    2\nb = 'x'\n");
  MODERN("test \"a\"\nassert a!=- 1\nend\n",
         "test \"a\"\n    assert a != -1\nend\n");
  MODERN("struct P\nx : Int\nend\npub enum E:u8\nA=1\nend\n",
         "struct P\n    x: Int\nend\npub enum E: u8\n    A = 1\nend\n");
  MODERN("for i in 0 .. n\ns[i .. ] = ( 1 )\nend\n",
         "for i in 0..n\n    s[i..] = (1)\nend\n");
  MODERN("x = a\n.f( )\ny = -a - -b\nreturn -1\n",
         "x = a\n    .f()\ny = -a - -b\nreturn -1\n");
  MODERN("x = \"in {f(\"a  b\")}  c\"\ny=2\n",
         "x = \"in {f(\"a  b\")}  c\"\ny = 2\n");
  CLASSIC("fn main(){\nlet x=1\nif x==1 {\nreturn 2\n}\nx\n}",
          "fn main(){\n    let x = 1\n    if x == 1 {\n        return 2\n    }\n"
          "    x\n}\n");
  CLASSIC("fn f(b:u8[]) -> u64 {\n// a  b\na\n|| b\n}\n",
          "fn f(b: u8[]) -> u64 {\n    // a  b\n    a\n        || b\n}\n");
  CLASSIC("fn f() { P { x:1,y:2 } }\n", "fn f() { P { x: 1, y: 2 } }\n");
  CLASSIC("fn f() { http :: g(b\"a  b\") }\n",
          "fn f() { http::g(b\"a  b\") }\n");
}
/* Refused files stay as they are. */
static void refusals(void) {
  static char big[BYTES + 2], got[BYTES + 8];
  memset(big, 'a', sizeof big - 1);
  put(big, BYTES + 1);
  REQUIRE(format_file(path, EDITION_2026, false) == NOT_FORMATTED);
  REQUIRE(get(path, got, sizeof got) == BYTES + 1);
  /* A layout that would pass the limit of a source is not written. */
  memset(big, '\n', sizeof big - 1);
  size_t n = 0;
  for (; n + 2 < BYTES; n += 2)
    memcpy(big + n, "(\n", 2);
  put(big, n);
  REQUIRE(format_file(path, EDITION_2026, false) == NOT_FORMATTED);
  REQUIRE(get(path, got, sizeof got) == n && !memcmp(got, big, n));
  char link_[80];
  snprintf(link_, sizeof link_, "%s.link", path);
  put("x=1\n", 4);
  REQUIRE(!symlink(path, link_));
  REQUIRE(format_file(link_, EDITION_2026, false) == NOT_FORMATTED);
  REQUIRE(!unlink(link_));
  REQUIRE(format_file("no/such/file", EDITION_2026, false) == NOT_FORMATTED);
  /* The mode of a file is its own. */
  REQUIRE(!chmod(path, 0640));
  REQUIRE(format_file(path, EDITION_2026, false) == CHANGED);
  struct stat st;
  REQUIRE(!stat(path, &st) && (st.st_mode & 0777) == 0640);
}
static Program *compiled(const char *s, size_t n, unsigned char edition,
                         Error *e) {
  const Source one = {NULL, (const unsigned char *)s, n};
  return compile_as(&one, 1, &(Dialect){&edition, 0}, e);
}
static void source(const char *file) {
  static char s[BYTES], t[2 * BYTES];
  const size_t n = get(file, s, sizeof s);
  const Edition edition = detect_edition((const unsigned char *)s, n);
  /* As it is, and with every indentation gone. */
  for (unsigned bare = 0; bare < 2; bare++) {
    size_t m = 0;
    for (size_t k = 0; k < n; k++)
      if (!bare || (s[k] != ' ' && s[k] != '\t') || (m && t[m - 1] != '\n'))
        t[m++] = s[k];
    put(t, m);
    if (format_file(path, edition, false) == NOT_FORMATTED ||
        format_file(path, edition, true) != LAID_OUT) {
      fprintf(stderr, "%s cannot be laid out\n", file);
      exit(1);
    }
    const size_t k = get(path, t, sizeof t);
    Error before = {0}, after = {0};
    Program *a = compiled(s, n, (unsigned char)edition, &before),
            *b = compiled(t, k, (unsigned char)edition, &after);
    REQUIRE(!a == !b && before.code == after.code);
    if (a) {
      uint64_t v = 0, w = 0;
      REQUIRE(terms(a) == terms(b) && functions(a) == functions(b));
      const bool x = evaluate(a, &v, &before), y = evaluate(b, &w, &after);
      REQUIRE(x == y && v == w && before.code == after.code);
    }
    release(a);
    release(b);
  }
}
int main(int argc, char **argv) {
  char directory[] = "/tmp/ery-format-XXXXXX";
  REQUIRE(mkdtemp(directory));
  snprintf(path, sizeof path, "%s/a.ery", directory);
  cases();
  refusals();
  for (int k = 1; k < argc; k++)
    source(argv[k]);
  unlink(path);
  rmdir(directory);
  return 0;
}
