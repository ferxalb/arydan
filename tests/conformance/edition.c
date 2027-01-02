/* The 2026 edition through the library interface: values, diagnostics at both
   sides of each rule, traps with their spans, and programs of both editions. The
   expectations are written by hand and never come from the compiler. */
#include "erydan/ery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static unsigned failures;
static const unsigned char modern = EDITION_2026;
static Program *build(const char *s, Error *e) {
  const Source one = {NULL, (const unsigned char *)s, strlen(s)};
  return compile_as(&one, 1, &(Dialect){&modern, 0}, e);
}
/* The value of main. */
static void gives(int line, const char *s, uint64_t want) {
  Error e = {0};
  uint64_t v = 0;
  Program *p = build(s, &e);
  if (!p || !evaluate(p, &v, &e) || v != want) {
    fprintf(stderr, "line %d: E%u %s at %u..%u, value %llu for\n%s\n", line,
            e.code, e.message ? e.message : "", e.at.start, e.at.end,
            (unsigned long long)v, s);
    failures++;
  }
  release(p);
}
/* A diagnostic or a trap whose span is the one place of `at` that stands behind
   the first '~'... or anywhere if `at` is NULL. */
static void stops(int line, const char *s, unsigned code, const char *at) {
  Error e = {0};
  uint64_t v;
  Program *p = build(s, &e);
  if (p)
    evaluate(p, &v, &e);
  const size_t n = at ? strlen(at) : 0;
  if (e.code != code ||
      (at && (e.at.end - e.at.start != n || memcmp(s + e.at.start, at, n)))) {
    fprintf(stderr, "line %d: E%u %s at %u..%u, not E%u, for\n%s\n", line,
            e.code, e.message ? e.message : "", e.at.start, e.at.end, code, s);
    failures++;
  }
  release(p);
}
#define GIVES(want, s) gives(__LINE__, s, want)
#define STOPS(code, at, s) stops(__LINE__, s, code, at)
static void blocks(void) {
  GIVES(60, "def add(a, b)\n    a + b\nend\n"
            "def main()\n    values = [10, 20, 30]\n    total = 0\n"
            "    for value in values\n        total += value\n    end\n"
            "    total\nend\n");
  GIVES(0, "def main()\nend\n");
  GIVES(0, "def add(a, b)\n    a + b\nend\nx = 1\n");
  GIVES(7, "x = 7\nreturn x\n");
  GIVES(3, "def f(n)\n    if n == 0\n        1\n    else if n == 1\n        2\n"
           "    else\n        3\n    end\nend\ndef main()\n    f(9)\nend\n");
  GIVES(2, "def f(n)\n    if n == 0\n        return 1\n    end\n    2\nend\n"
           "def main()\n    f(1)\nend\n");
  GIVES(10, "def main()\n    t = 0\n    i = 0\n    while i < 5\n"
            "        t += i\n        i += 1\n    end\n    t\nend\n");
  GIVES(6, "def main()\n    t = 0\n    for i in 1..4\n        t += i\n"
           "    end\n    t\nend\n");
  GIVES(0, "def main()\n    t = 0\n    for i in 4..4\n        t += 1\n    end\n"
           "    for i in 5..1\n        t += 1\n    end\n    t\nend\n");
  /* The bounds are read once. */
  GIVES(3, "def main()\n    n = 3\n    t = 0\n    for i in 0..n\n"
           "        n = 100\n        t += 1\n    end\n    t\nend\n");
  /* No turn passes the greatest value of the type. */
  GIVES(255, "def main()\n    t = 0\n    for i in 0u8..255u8\n        t += 1\n"
             "    end\n    t\nend\n");
  GIVES(9, "def main()\n    t = 0\n    for i in 0..3\n        for j in 0..3\n"
           "            t += 1\n        end\n    end\n    t\nend\n");
  GIVES(5, "def main() # comments, and \" in one\n    # alone\n\n    5 # end\n"
           "end\n");
  GIVES(6, "def main()\n    a = 1 +\n        2 +\n        3\n    a\nend\n");
  GIVES(6, "def sum(a, b, c)\n    a + b + c\nend\n"
           "def main()\n    sum(\n        1,\n        2,\n        3,\n    )\n"
           "end\n");
  GIVES(1, "def main()\n    if not false and true\n        1\n    else\n"
           "        2\n    end\nend");
  GIVES(1, "def main()\n    x = 3\n    if not x == 4 or false\n        1\n"
           "    else\n        2\n    end\nend");
  STOPS(102, NULL, "def main()\n    if true\n        1\n    end\n");
  STOPS(102, "2", "def main()\n    1 2\nend\n");
  STOPS(241, "1", "def main()\n    1\n    2\nend\n");
  GIVES(2, "def main()\n    _ = 1\n    2\nend\n");
  STOPS(212, NULL, "def main()\n    return 1\n    2\nend\n");
  STOPS(204, "y", "def main()\n    y\nend\n");
  STOPS(204, "i", "def main()\n    for i in 0..2\n    end\n    i\nend\n");
  STOPS(204, "y", "def main()\n    if true\n        y = 1\n    end\n    y\n"
                  "end\n");
  STOPS(207, "main", "def main()\n    1\nend\ndef main()\n    1\nend\n");
}
static void names(void) {
  GIVES(5, "def main()\n    x: Byte = 5\n    UInt(x)\nend\n");
  GIVES(8, "def main()\n    x = 1\n    x <<= 3\n    x\nend\n");
  GIVES(1, "def main()\n    x = 100\n    x -= 1\n    x *= 2\n    x /= 3\n"
           "    x %= 5\n    x |= 4\n    x &= 5\n    x ^= 4\n    x >>= 0\n"
           "    x\nend\n");
  STOPS(209, "x", "def main()\n    const x = 1\n    x = 2\n    x\nend\n");
  STOPS(209, "x", "def main()\n    const x = 1\n    x += 2\n    x\nend\n");
  STOPS(208, NULL, "def main()\n    x = 1\n    x = true\n    0\nend\n");
  GIVES(12, "const A = 5\nconst B = 7\ndef main()\n    A + B\nend\n");
  STOPS(207, "A", "const A = 5\nconst A = 7\ndef main()\n    A\nend\n");
  STOPS(203, NULL, "const A = 300\ndef main()\n    x: Byte = A\n    UInt(x)\n"
                   "end\n");
  /* A compound assignment reads its place once, before the value, and the
     index once. */
  GIVES(21, "def next(c: mut UInt[])\n    c[0] += 1\n    c[0]\nend\n"
            "def main()\n    c = [0]\n    a = [10, 20, 30]\n"
            "    a[next(c)] += 1\n    a[1] * c[0]\nend\n");
  STOPS(210, "x", "def main()\n    x: UInt\n    x\nend\n");
  GIVES(4, "def main()\n    x: UInt\n    if true\n        x = 4\n    else\n"
           "        x = 5\n    end\n    x\nend\n");
}
static void numbers(void) {
  STOPS(203, "256", "def main()\n    x: Byte = 256\n    UInt(x)\nend\n");
  STOPS(203, "-129", "def main()\n    x: i8 = -129\n    0\nend\n");
  GIVES(1, "def main()\n    x: Int = -5\n    if x < 0\n        1\n    else\n"
           "        0\n    end\nend\n");
  GIVES(1, "def main()\n    x = -5\n    if x == 0 - 5i64\n        1\n    else\n"
           "        0\n    end\nend\n");
  STOPS(208, NULL, "def main()\n    a: Byte = 1\n    b: Int = 2\n    c = a + b\n"
                   "    0\nend\n");
  STOPS(401, "+", "def main()\n    a = 255u8\n    b = a + 1\n    0\nend\n");
  STOPS(401, "+", "def main()\n    a = 255u8\n    a += 1\n    0\nend\n");
  STOPS(401, "-", "def main()\n    a = 0\n    a - 1\nend\n");
  STOPS(402, "/", "def main()\n    a = 0\n    1 / a\nend\n");
  STOPS(407, NULL, "def main()\n    a = 300\n    b = Byte(a)\n    0\nend\n");
  GIVES(200, "def main()\n    a = 200\n    b = Byte(a)\n    UInt(b)\nend\n");
}
static void storage(void) {
  GIVES(4, "signature = bytes[137, 80, 78, 71]\nreturn signature.len\n");
  STOPS(203, "256", "s = bytes[1, 256]\n");
  STOPS(208, "true", "s = bytes[1, true]\n");
  GIVES(1, "def has(b: Bytes, x: Byte)\n    b.contains(x)\nend\n"
           "def main()\n    s = bytes[1, 2, 3]\n    if has(s, 2)\n        1\n"
           "    else\n        0\n    end\nend\n");
  GIVES(33, "def fill(b: mut Bytes, x: Byte)\n    for i in 0..b.len\n"
            "        b[i] = x\n    end\nend\n"
            "def main()\n    b = own(Byte, 3)\n    fill(b, 11)\n"
            "    UInt(b[0]) + UInt(b[1]) + UInt(b[2])\nend\n");
  STOPS(403, NULL, "def main()\n    a = [1, 2]\n    i = 2\n    a[i]\nend\n");
  STOPS(403, NULL, "def main()\n    a = [1, 2]\n    i = 2\n    a[i] = 1\n"
                   "    0\nend\n");
  STOPS(213, "a", "def main()\n    a = own(UInt, 2)\n    b = a\n    0\nend\n");
  STOPS(226, "a", "def eat(a: own UInt[])\n    a.len\nend\n"
                  "def main()\n    a = own(UInt, 2)\n    n = eat(move(a))\n"
                  "    a[0]\nend\n");
  GIVES(2, "def eat(a: own UInt[])\n    a.len\nend\n"
           "def main()\n    a = own(UInt, 2)\n    eat(move(a))\nend\n");
  STOPS(223, NULL, "def two(a: mut UInt[], b: UInt[])\n    a[0] = b[0]\nend\n"
                   "def main()\n    a = [1, 2]\n    two(a, a)\n    0\nend\n");
  /* What a loop goes over stays in place until its end. */
  STOPS(216, NULL, "def main()\n    a = [1, 2]\n    s = a[..]\n"
                   "    for x in s\n        a[0] = x\n    end\n    0\nend\n");
  STOPS(228, NULL,
        "def main()\n    a = own(UInt, 2)\n    s = a[..]\n"
        "    for x in s\n        b = move(a)\n    end\n    0\nend\n");
  GIVES(6, "def main()\n    t = 0\n    for x in [1, 2, 3]\n        t += x\n"
           "    end\n    t\nend\n");
}
static void text(void) {
  GIVES(5, "def main()\n    \"h\\u{e9}llo\".count()\nend\n");
  GIVES(6, "def main()\n    \"h\\u{e9}llo\".len\nend\n");
  GIVES(11, "def main()\n    n = 42\n    \"n = {n}, {true}\".len + 0 - 1\n"
            "end\n");
#define YES(e)                                                                 \
  GIVES(1, "def main()\n    a = 7\n    t = \"abc\"\n    if " e                 \
           "\n        1\n    else\n        0\n    end\nend\n")
  YES("\"{a}\" == \"7\"");
  YES("\"{a + 1}{t}\" == \"8abc\"");
  YES("\"{0 - 1i64}\" == \"-1\"");
  YES("\"{-9223372036854775808i64}\" == \"-9223372036854775808\"");
  YES("\"{18446744073709551615}\" == \"18446744073709551615\"");
  YES("\"{0}\" == \"0\"");
  YES("\"{a == 7} {a != 7}\" == \"true false\"");
  YES("\"\\{{a}\\}\" == \"\\{7\\}\"");
  YES("\"{\"in{t}\"}\" == \"inabc\"");
  YES("t.starts_with(\"ab\") and t.ends_with(\"bc\")");
  YES("not t.starts_with(\"abcd\") and not t.contains(\"ac\")");
  YES("t.contains('b') and t.contains(\"\") and not \"\".contains('b')");
  YES("t.find(\"c\").index == 2 and not t.find('z').ok");
  YES("t.bytes().count('a') == 1 and \"\".is_empty() and not t.is_empty()");
  YES("t != \"abd\" and t == t and \"\" == \"\"");
  YES("Text(t.bytes()) == t");
  YES("Text(bytes[195, 169]).count() == 1");
  YES("copy(t) == t");
  STOPS(407, NULL, "def main()\n    Text(bytes[195]).len\nend\n");
  STOPS(407, NULL, "def main()\n    Text(bytes[237, 160, 128]).len\nend\n");
  STOPS(407, NULL, "def main()\n    Text(bytes[192, 128]).len\nend\n");
  STOPS(407, NULL, "def main()\n    Text(bytes[244, 144, 128, 128]).len\nend\n");
  STOPS(242, "b", "def f(t: Text)\n    t.len\nend\n"
                  "def main()\n    b = bytes[65]\n    f(b)\nend\n");
  STOPS(242, NULL, "def main()\n    t = \"abc\"\n    t[0] = 1\n    0\nend\n");
  /* No name holds this one, and it is not lent for writing either. */
  STOPS(225, "\"abc\"",
        "def put(b: mut Bytes)\n    b[0] = 65\nend\n"
        "def main()\n    put(\"abc\")\n    0\nend\n");
  STOPS(239, NULL, "def main()\n    \"abc\n    0\nend\n");
  STOPS(239, "\\q", "def main()\n    \"a\\q\".len\nend\n");
  STOPS(239, "\\xff", "def main()\n    \"\\xff\".len\nend\n");
  STOPS(239, "\\u{d800}", "def main()\n    \"\\u{d800}\".len\nend\n");
  STOPS(243, NULL, "struct P\n    x: Int\nend\ndef main()\n    p = P(x: 1)\n"
                   "    \"{p}\".len\nend\n");
  /* Text is owned: replaced, given away and released, never aliased. */
  GIVES(4, "def main()\n    s = \"a\"\n    s = \"b{s}c\"\n    s = \"{s}!\"\n"
           "    s.len\nend\n");
  GIVES(3, "def make(n: UInt)\n    \"x{n}\"\nend\n"
           "def main()\n    make(10).len\nend\n");
  STOPS(224, "n", "def make(n)\n    \"x{n}\"\nend\n"
                  "def main()\n    make(10).len\nend\n");
  GIVES(2, "def pick(n)\n    if n == 0\n        \"none\"\n    else\n"
           "        \"{n}!\"\n    end\nend\n"
           "def main()\n    pick(5).len\nend\n");
  GIVES(6000, "def main()\n    t = 0\n    for i in 0..2000\n"
              "        s = \"{i % 10}ab\"\n        t += s.len\n    end\n    t\n"
              "end\n");
}
static void structs(void) {
  GIVES(25, "struct Point\n    x: Int\n    y: Int\nend\n"
            "def norm(p: Point)\n    p.x * p.x + p.y * p.y\nend\n"
            "def main()\n    p = Point(x: 3, y: -4)\n    UInt(p.norm())\n"
            "end\n");
  STOPS(220, NULL, "struct P\n    x: Int\n    y: Int\nend\ndef main()\n"
                   "    p = P(x: 3)\n    0\nend\n");
  GIVES(5, "struct P\n    x: UInt\nend\ndef main()\n    p = P(x: 3)\n"
           "    p.x += 2\n    p.x\nend\n");
  GIVES(1, "enum Color\n    Red\n    Green = 1\nend\n"
           "def main()\n    c = Color.Green\n    if c == Color.Green\n"
           "        1\n    else\n        0\n    end\nend\n");
  GIVES(7, "enum Level: u16\n    Low = 5\n    High\n    Top\nend\n"
           "def main()\n    UInt(Level.Top)\nend\n");
  STOPS(222, "B", "enum E\n    A = 1\n    C = 0\n    B\nend\n"
                  "def main()\n    0\nend\n");
  STOPS(203, "B", "enum E\n    A = 255\n    B\nend\ndef main()\n    0\nend\n");
  GIVES(8, "def sub(a, b)\n    a - b\nend\ndef main()\n    sub(b: 2, a: 10)\n"
           "end\n");
  /* Evaluated in written order. */
  STOPS(402, "/", "def sub(a, b)\n    a - b\nend\n"
                  "def main()\n    z = 0\n    sub(b: 1 / z, a: z - 1)\nend\n");
  STOPS(247, "c", "def sub(a, b)\n    a - b\nend\n"
                  "def main()\n    sub(a: 2, c: 1)\nend\n");
  STOPS(207, "a", "def sub(a, b)\n    a - b\nend\n"
                  "def main()\n    sub(a: 2, a: 1)\nend\n");
  STOPS(206, NULL, "def sub(a, b)\n    a - b\nend\n"
                   "def main()\n    sub(b: 2)\nend\n");
  GIVES(8, "struct User\n    name: Text\n    age: UInt\nend\n"
           "def size(u: User)\n    u.name.len + u.age\nend\n"
           "def main()\n    u = User(name: \"Ada\", age: 5)\n    size(move(u))\n"
           "end\n");
  STOPS(219, "nothing", "struct P\n    x: Int\nend\ndef main()\n"
                        "    p = P(x: 3)\n    p.nothing()\nend\n");
}
#define PARSE                                                                  \
  "struct Parsed\n    ok: Bool\n    value: UInt\nend\n"                        \
  "def parse(t: Text) -> Parsed\n    if t == \"7\"\n"                          \
  "        return Parsed(ok: true, value: 7)\n    end\n"                       \
  "    Parsed(ok: false, value: 0)\nend\n"
static void results(void) {
  GIVES(14, PARSE "def both(a: Text, b: Text) -> Parsed\n    x = try parse(a)\n"
                  "    y = try parse(b)\n    Parsed(ok: true, value: x + y)\n"
                  "end\ndef main()\n    both(\"7\", \"7\").value\nend\n");
  GIVES(0, PARSE "def both(a: Text, b: Text) -> Parsed\n    x = try parse(a)\n"
                 "    y = try parse(b)\n    Parsed(ok: true, value: x + y)\n"
                 "end\ndef main()\n    both(\"7\", \"8\").value\nend\n");
  GIVES(9, PARSE "def main()\n    x = try parse(\"8\") else 9\n    x\nend\n");
  GIVES(7, PARSE "def main()\n    x = try parse(\"7\") else 9\n    x\nend\n");
  /* A fallback that is not needed is not evaluated. */
  GIVES(7, PARSE "def main()\n    z = 0\n    x = try parse(\"7\") else 1 / z\n"
                 "    x\nend\n");
  STOPS(244, "try", PARSE "def main()\n    x = try parse(\"8\")\n    x\nend\n");
  STOPS(244, "try", PARSE "def main()\n    x = 1 + try parse(\"7\") else 0\n"
                          "    x\nend\n");
  STOPS(244, "try", "def main()\n    x = try 5 else 1\n    x\nend\n");
}
/* Tests of a source, chosen by their place. */
static void tests(void) {
  static const char s[] = "def two()\n    2\nend\n"
                          "test \"holds\"\n    assert two() == 2\nend\n"
                          "test \"fails\"\n    assert true\n"
                          "    assert two() == 3\n    assert true\nend\n";
  const Source one = {NULL, (const unsigned char *)s, sizeof s - 1};
  static const uint64_t want[] = {0, 2};
  Span name;
  for (unsigned k = 1; k <= 2; k++) {
    Error e;
    uint64_t v;
    Program *p = compile_as(&one, 1, &(Dialect){&modern, k}, &e);
    REQUIRE(p && evaluate(p, &v, &e) && v == want[k - 1]);
    REQUIRE(find_test(one.text, one.bytes, k, &name));
    REQUIRE(!memcmp(s + name.start, k == 1 ? "\"holds\"" : "\"fails\"", 7));
    release(p);
  }
  Error e;
  REQUIRE(!compile_as(&one, 1, &(Dialect){&modern, 3}, &e) && e.code == 201);
  REQUIRE(!find_test(one.text, one.bytes, 3, &name));
  REQUIRE(!build(s, &e) && e.code == 201);
  REQUIRE(!build("test \"a\"\nend\ntest \"a\"\nend\nx = 1\n", &e) &&
          e.code == 207);
  static char many[ASSERTIONS * 16 + 200];
  for (unsigned extra = 0; extra < 2; extra++) {
    size_t n = (size_t)snprintf(many, sizeof many, "test \"many\"\n");
    for (unsigned k = 0; k < ASSERTIONS + extra; k++)
      n += (size_t)snprintf(many + n, sizeof many - n, "assert true\n");
    n += (size_t)snprintf(many + n, sizeof many - n, "end\n");
    const Source m = {NULL, (const unsigned char *)many, n};
    Program *p = compile_as(&m, 1, &(Dialect){&modern, 1}, &e);
    REQUIRE(extra ? !p && e.code == 2 : p != NULL);
    release(p);
  }
}
/* Modules of both editions in one program, each read as its own. */
static void mixed(void) {
  static const char root[] = "use old\nuse young\n"
                             "def main()\n    old.twice(4) + young.size(\"abc\")\n"
                             "end\n",
                    old[] = "pub fn twice(n: u64) { n + n }\n"
                            "pub fn first(b: u8[]) -> u64 { len(b) }",
                    young[] = "use old\npub def size(t: Text)\n"
                              "    old.first(t)\nend\n";
  const Source s[] = {{NULL, (const unsigned char *)root, sizeof root - 1},
                      {"old", (const unsigned char *)old, sizeof old - 1},
                      {"young", (const unsigned char *)young, sizeof young - 1}};
  static const unsigned char edition[] = {EDITION_2026, EDITION_CLASSIC,
                                          EDITION_2026},
                             all[] = {EDITION_2026, EDITION_2026,
                                      EDITION_2026};
  Error e;
  uint64_t v;
  Program *p = compile_as(s, 3, &(Dialect){edition, 0}, &e);
  REQUIRE(p && evaluate(p, &v, &e) && v == 11);
  release(p);
  REQUIRE(!compile_as(s, 3, &(Dialect){all, 0}, &e) && e.source == 1);
  /* Classic is what it was: none of the new words is one there. */
  static const char words[] =
      "fn main() { let def = 1 let end = 2 let for = 3 let in = 4 let not = 5 "
      "let use = 6 let try = 7 let const = 8 let print = 9 "
      "def + end + for + in + not + use + try + const + print }";
  p = compile((const unsigned char *)words, sizeof words - 1, &e);
  REQUIRE(p && evaluate(p, &v, &e) && v == 45);
  release(p);
  REQUIRE(!compile((const unsigned char *)"def main()\nend\n", 15, &e));
}
static void editions(void) {
  static const struct {
    const char *s;
    Edition e;
  } seen[] = {{"fn main() { 0 }", EDITION_CLASSIC},
              {"import a\nfn main() { 0 }", EDITION_CLASSIC},
              {"pub fn f() { 0 }", EDITION_CLASSIC},
              {"generic fn f(a) { a }", EDITION_CLASSIC},
              {"struct P { x: u64 }", EDITION_CLASSIC},
              {"enum E: u8 { A }", EDITION_CLASSIC},
              {"", EDITION_CLASSIC},
              {"use a\n", EDITION_2026},
              {"# note\n", EDITION_2026},
              {"def f()\nend\n", EDITION_2026},
              {"pub def f()\nend\n", EDITION_2026},
              {"struct P\n    x: Int\nend\n", EDITION_2026},
              {"enum E: u8\n    A\nend\n", EDITION_2026},
              {"print(\"a\")\n", EDITION_2026},
              {"x = 1\n", EDITION_2026}};
  for (size_t k = 0; k < sizeof seen / sizeof *seen; k++)
    REQUIRE(detect_edition((const unsigned char *)seen[k].s,
                           strlen(seen[k].s)) == seen[k].e);
  Span names_[MODULES];
  unsigned n;
  Error e;
  static const char s[] = "# first\nuse web\nuse std.web\n\nuse own_one # x\n"
                          "use json\nx = 1\n";
  REQUIRE(imports_as(EDITION_2026, (const unsigned char *)s, sizeof s - 1,
                     names_, &n, &e) &&
          n == 1 && !memcmp(s + names_[0].start, "own_one", 7));
}
/* No text makes the compiler do anything but accept or refuse it with a place
   inside of the text: every start of a source, every byte left out, and bytes
   replaced by those that mean something. */
static void hostile(const char *path) {
  static char s[BYTES], t[BYTES];
  static const char odd[] = "\"{}()[]\n.:=#'\\,-0 e";
  FILE *f = fopen(path, "rb");
  REQUIRE(f);
  const size_t n = fread(s, 1, sizeof s - 1, f);
  REQUIRE(!fclose(f) && n && n < sizeof s - 1);
  s[n] = 0;
  Error e;
  Program *p = build(s, &e);
  REQUIRE(p);
  release(p);
  for (size_t k = 0; k < n; k++)
    for (unsigned way = 0; way < 3; way++) {
      size_t m = n;
      memcpy(t, s, n + 1);
      if (way == 0)
        t[m = k] = 0;
      else if (way == 1)
        memmove(t + k, t + k + 1, n - k), m--;
      else
        t[k] = odd[(k * 7 + k / 19) % (sizeof odd - 1)];
      const Source one = {NULL, (const unsigned char *)t, m};
      p = compile_as(&one, 1, &(Dialect){&modern, 0}, &e);
      /* The parser finds what is wrong. The validator never has to. */
      if (!p && (e.code == 301 || (!e.source && (e.at.start > e.at.end ||
                                                 e.at.end > m)))) {
        fprintf(stderr, "%s: byte %zu, way %u: E%u at %u..%u\n", path, k, way,
                e.code, e.at.start, e.at.end);
        failures++;
      }
      release(p);
    }
}
int main(int argc, char **argv) {
  for (int k = 1; k < argc; k++)
    hostile(argv[k]);
  blocks();
  names();
  numbers();
  storage();
  text();
  structs();
  results();
  tests();
  mixed();
  editions();
  if (failures)
    fprintf(stderr, "%u cases failed\n", failures);
  return failures != 0;
}
