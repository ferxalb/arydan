/* Arguments, files and text of the language: what std::args and std::fs make of
   every answer that a host can give, what a host is asked and what it is never
   asked, and who may use them. The host is given by the test, so each
   expectation is written out here. Then the rules of the validator for the four
   operations, one broken at a time. */
#include "../ir_tables.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
static const char *source;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\n%.900s\n", __LINE__, #x, source);   \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static Program *build(const char *text) {
  Error e = {0};
  source = text;
  Program *p = compile((const unsigned char *)text, strlen(text), &e);
  if (!p)
    fprintf(stderr, "E%u %u %u: %s\n", e.code, e.at.start, e.at.end, e.message);
  REQUIRE(p);
  return p;
}
/* Files that say one thing and record what they were asked. */
typedef struct {
  Moved answer;
  unsigned reads, creates;
  char name[FILE_NAME_BYTES + 1];
  size_t n;
  unsigned char data[16];
  unsigned fills; /* how many bytes a read writes, whatever it says */
} Disk;
static void asked(Disk *d, const char *name, size_t n) {
  REQUIRE(strlen(name) >= 1 && strlen(name) <= FILE_NAME_BYTES);
  memcpy(d->name, name, strlen(name) + 1);
  d->n = n;
}
static Moved disk_read(void *context, const char *name, unsigned char *to,
                       size_t n) {
  Disk *d = context;
  asked(d, name, n);
  d->reads++;
  REQUIRE(d->fills <= n);
  for (unsigned k = 0; k < d->fills; k++)
    to[k] = (unsigned char)('a' + k);
  return d->answer;
}
static Moved disk_create(void *context, const char *name,
                         const unsigned char *from, size_t n) {
  Disk *d = context;
  asked(d, name, n);
  d->creates++;
  if (n)
    memcpy(d->data, from, n < sizeof d->data ? n : sizeof d->data);
  return d->answer;
}
typedef struct {
  bool ok;
  uint64_t value;
  Error error;
} Ran;
static Ran run(const char *text, Disk *d, const Argument *arguments,
               unsigned count) {
  Program *p = build(text);
  Files files = {d, disk_read, disk_create};
  Grants grants = {NULL, d ? &files : NULL, arguments, count, NULL, NULL};
  Ran r = {0};
  r.ok = evaluate_granted(p, &grants, &r.value, &r.error);
  release(p);
  return r;
}
/* Any answer of a host to a request for four bytes, and what becomes of it. */
static void answers(void) {
  static const char read[] =
      "import std::fs fn main(){let mut b=array(u8,4) "
      "let r=fs::read_file(b\"f\",b) cast(u64,cast(u8,r.status))*100+r.count}",
                    create[] = "import std::fs fn main(){"
                               "let r=fs::create_file(b\"f\",b\"wxyz\") "
                               "cast(u64,cast(u8,r.status))*100+r.count}";
  enum { BAD = OUTCOME_FAILED * 100 };
  static const struct {
    Moved said;
    unsigned value[2]; /* of a read and of a creation */
  } cases[] = {
      {{OUTCOME_OK, 4}, {4, 4}},
      {{OUTCOME_OK, 3}, {3, BAD}}, /* no part of a creation is a success */
      {{OUTCOME_OK, 0}, {0, BAD}},
      {{OUTCOME_OK, 5}, {BAD, BAD}},
      {{OUTCOME_OK, UINT64_MAX}, {BAD, BAD}},
      {{OUTCOME_OK, UINT64_C(1) << 32}, {BAD, BAD}},
      {{OUTCOME_OK, (UINT64_C(1) << 32) + 4}, {BAD, BAD}},
      {{OUTCOME_MISSING, 0}, {100, 100}},
      {{OUTCOME_MISSING, 1}, {BAD, BAD}},
      {{OUTCOME_SMALL, 4}, {204, BAD}},
      {{OUTCOME_SMALL, 3}, {BAD, BAD}},
      {{OUTCOME_SMALL, 5}, {BAD, BAD}},
      {{OUTCOME_LARGE, 0}, {BAD, BAD}},   /* that is an argument's */
      {{OUTCOME_INVALID, 0}, {BAD, BAD}}, /* and that was not the host's */
      {{OUTCOME_EXISTS, 0}, {BAD, 500}},
      {{OUTCOME_EXISTS, 1}, {BAD, BAD}},
      {{OUTCOME_REFUSED, 0}, {600, 600}},
      {{OUTCOME_REFUSED, 1}, {BAD, BAD}},
      {{OUTCOME_FAILED, 0}, {700, 700}},
      {{OUTCOME_FAILED, 3}, {703, 703}},
      {{OUTCOME_FAILED, 4}, {704, 704}},
      {{OUTCOME_FAILED, 5}, {BAD, BAD}},
      {{OUTCOME_UNCLOSED, 4}, {804, 804}},
      {{OUTCOME_UNCLOSED, 3}, {803, BAD}},
      {{OUTCOME_UNCLOSED, 5}, {BAD, BAD}},
      {{(AccessOutcome)9, 0}, {BAD, BAD}},
      {{(AccessOutcome)256, 0}, {BAD, BAD}},
      {{(AccessOutcome)255, 4}, {BAD, BAD}}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++)
    for (unsigned way = 0; way < 2; way++) {
      Disk d = {.answer = cases[k].said};
      Ran r = run(way ? create : read, &d, NULL, 0);
      if (r.value != cases[k].value[way])
        fprintf(stderr, "case %u: %" PRIu64 "\n", k, r.value);
      REQUIRE(r.ok && r.value == cases[k].value[way]);
      REQUIRE(d.reads == !way && d.creates == way && d.n == 4 &&
              !strcmp(d.name, "f") && (!way || !memcmp(d.data, "wxyz", 4)));
    }
}
/* A program whose path is the first argument, for a read or a creation. */
static void names(void) {
  static const char text[] =
      "import std::fs import std::args fn main(){let mut p=array(u8,300) "
      "let mut b=array(u8,1) let a=args::get(0,p) "
      "let r=fs::read_file(p[..a.count],b) "
      "let c=fs::create_file(p[..a.count],b) "
      "cast(u64,cast(u8,r.status))*10+cast(u64,cast(u8,c.status))}";
  static const struct {
    const char *bytes;
    unsigned n;
    bool valid;
  } cases[] = {{"", 0, false},     {".", 1, false},    {"..", 2, false},
               {"/", 1, false},    {"a/", 2, false},   {"/a", 2, false},
               {"a/b", 3, false},  {"../a", 4, false}, {"\0", 1, false},
               {"a\0", 2, false},  {"\0a", 2, false},  {"a\0b", 3, false},
               {"...", 3, true},   {".a", 2, true},    {"..a", 3, true},
               {"a..", 3, true},   {"-", 1, true},     {" ", 1, true},
               {"\\", 1, true},    {"a\\b", 3, true},  {"\xff\x80", 2, true},
               {".\xff", 2, true}, {"~", 1, true},     {"\n", 1, true},
               {"c:nul", 5, true}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    const Argument a = {(const unsigned char *)cases[k].bytes, cases[k].n};
    Disk d = {.answer = {OUTCOME_REFUSED, 0}};
    Ran r = run(text, &d, &a, 1);
    if (r.value != (cases[k].valid ? 66 : 44))
      fprintf(stderr, "name %u: %" PRIu64 "\n", k, r.value);
    REQUIRE(r.ok && r.value == (cases[k].valid ? 66 : 44));
    REQUIRE(d.reads == cases[k].valid && d.creates == cases[k].valid);
    REQUIRE(!cases[k].valid || (strlen(d.name) == cases[k].n &&
                                !memcmp(d.name, cases[k].bytes, cases[k].n)));
  }
  unsigned char longest[300];
  memset(longest, 'x', sizeof longest);
  for (unsigned n = FILE_NAME_BYTES - 1; n <= FILE_NAME_BYTES + 2; n++) {
    const Argument a = {longest, n};
    Disk d = {.answer = {OUTCOME_REFUSED, 0}};
    Ran r = run(text, &d, &a, 1);
    const bool valid = n <= FILE_NAME_BYTES;
    REQUIRE(r.ok && r.value == (valid ? 66 : 44) && d.reads == valid &&
            d.creates == valid && strlen(d.name) == (valid ? n : 0));
  }
  /* Bytes that are no name in the last place that is one. */
  for (unsigned way = 0; way < 2; way++) {
    longest[FILE_NAME_BYTES - 1] = way ? 0 : '/';
    const Argument a = {longest, FILE_NAME_BYTES};
    Disk d = {.answer = {OUTCOME_REFUSED, 0}};
    Ran r = run(text, &d, &a, 1);
    REQUIRE(r.ok && r.value == 44 && !d.reads && !d.creates);
  }
}
/* One argument against a buffer of four bytes that has a pattern. */
static void arguments(void) {
  static const char text[] =
      "import std::args fn main(){let mut b=[9u8,9u8,9u8,9u8] "
      "let r=args::get(1,b) let mut h=cast(u64,cast(u8,r.status))*100000+"
      "r.count h=h*1000 (h+cast(u64,b[0])+cast(u64,b[3])*2)*10+args::count()}";
  static unsigned char big[ARGUMENT_BYTES + 1];
  const struct {
    Argument a;
    unsigned status;
    uint64_t count;
    unsigned first, last;
  } cases[] = {{{(const unsigned char *)"", 0}, 0, 0, 9, 9},
               {{NULL, 0}, 0, 0, 9, 9},
               {{(const unsigned char *)"\xff", 1}, 0, 1, 255, 9},
               {{(const unsigned char *)"\0\x80", 2}, 0, 2, 0, 9},
               {{(const unsigned char *)"abcd", 4}, 0, 4, 'a', 'd'},
               {{(const unsigned char *)"abcde", 5}, 2, 5, 9, 9},
               {{big, ARGUMENT_BYTES}, 2, ARGUMENT_BYTES, 9, 9},
               {{big, ARGUMENT_BYTES + 1}, 3, 0, 9, 9},
               {{big, SIZE_MAX}, 3, 0, 9, 9}};
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    const Argument a[] = {{big, 1}, cases[k].a, {big, 2}};
    Ran r = run(text, NULL, a, 3);
    const uint64_t want =
        ((cases[k].status * UINT64_C(100000) + cases[k].count) * 1000 +
         cases[k].first + cases[k].last * 2) *
            10 +
        3;
    REQUIRE(r.ok && r.value == want);
    r = run(text, NULL, a, 1); /* there is no second */
    REQUIRE(r.ok && r.value == (UINT64_C(100000000) + 27) * 10 + 1);
  }
  /* No index is taken modulo anything. */
  static const char far[] =
      "import std::args fn main(){let mut b=array(u8,4) let mut n=0 "
      "if args::get(4294967296,b).status==args::Status::Missing{n=n+1} "
      "if args::get(18446744073709551615,b).status==args::Status::Missing"
      "{n=n+2} if args::get(1,b).status==args::Status::Missing{n=n+4} "
      "if args::get(0,b).status==args::Status::Ok{n=n+8} n}";
  const Argument one = {big, 1};
  Ran r = run(far, NULL, &one, 1);
  REQUIRE(r.ok && r.value == 15);
  r = run(far, NULL, NULL, 0);
  REQUIRE(r.ok && r.value == 7);
  /* An exact fit of the largest, and one byte less. */
  static const char whole[] =
      "import std::args fn main(){let mut b=own(u8,65536) "
      "let r=args::get(0,b) let s=args::get(0,b[1..]) "
      "if r.status!=args::Status::Ok||s.status!=args::Status::Small{return 0}"
      "r.count+s.count+cast(u64,b[65535])}";
  big[ARGUMENT_BYTES - 1] = 7;
  const Argument largest = {big, ARGUMENT_BYTES};
  r = run(whole, NULL, &largest, 1);
  REQUIRE(r.ok && r.value == 2 * ARGUMENT_BYTES + 7);
}
/* What was loaded before a read stays what it was, and what follows sees the
   new bytes. An empty buffer is still a question, as a file may be empty. */
static void effects(void) {
  Disk d = {.answer = {OUTCOME_OK, 2}, .fills = 2};
  Ran r =
      run("import std::fs fn main(){let mut b=[7u8,8u8,9u8] let old=b[1] "
          "let r=fs::read_file(b\"f\",b[1..]) "
          "(cast(u64,old)*1000+cast(u64,b[1]))*1000+cast(u64,b[2])+r.count}",
          &d, NULL, 0);
  REQUIRE(r.ok && r.value == 8097100);
  d = (Disk){.answer = {OUTCOME_SMALL, 0}};
  r = run(
      "import std::fs fn main(){let mut b=array(u8,1) "
      "let r=fs::read_file(b\"f\",b[1..]) let c=fs::create_file(b\"f\",b\"\") "
      "cast(u64,cast(u8,r.status))*10+cast(u64,cast(u8,c.status))}",
      &d, NULL, 0);
  REQUIRE(r.ok && r.value == 27 && d.reads == 1 && d.creates == 1 && !d.n);
  /* No count is cut to fewer bits. */
  d = (Disk){.answer = {OUTCOME_SMALL, 1048576}};
  r = run("import std::fs fn main(){let mut b=own(u8,1048576) "
          "fs::read_file(b\"f\",b).count}",
          &d, NULL, 0);
  REQUIRE(r.ok && r.value == 1048576);
  /* What is done stays done when a trap follows, and what is behind one is
     never asked for. */
  d = (Disk){.answer = {OUTCOME_OK, 1}};
  r = run("import std::fs fn main(){let c=fs::create_file(b\"f\",b\"x\") "
          "let q=1/(c.count-1) fs::create_file(b\"g\",b\"y\").count+q}",
          &d, NULL, 0);
  REQUIRE(!r.ok && r.error.code == 402 && d.creates == 1 &&
          !strcmp(d.name, "f"));
  d = (Disk){.answer = {OUTCOME_OK, 1}};
  r = run("import std::fs fn main(){let p=b\"ab\" let n=len(p)+1 "
          "fs::create_file(p[..n],p).count}",
          &d, NULL, 0);
  REQUIRE(!r.ok && r.error.code == 404 && !d.creates);
}
/* Without permission such a program does not start, though it might never use
   what it asks for. Each needs its own. */
static void permission(void) {
  static const struct {
    const char *text;
    bool arguments, files, streams;
  } cases[] = {{"fn main(){7}", false, false, false},
               {"import std::text fn main(){7}", false, false, false},
               {"import std::args fn main(){7}", true, false, false},
               {"import std::fs fn main(){7}", false, true, false},
               {"import std::io fn main(){7}", false, false, true},
               {"import std::fs import std::args import std::io fn main(){7}",
                true, true, true}};
  Disk d = {0};
  const Files files = {&d, disk_read, disk_create};
  const Host streams = {NULL, NULL, NULL}; /* never asked */
  for (unsigned k = 0; k < sizeof cases / sizeof *cases; k++) {
    Program *p = build(cases[k].text);
    REQUIRE(uses_effect(p, EFFECT_ARGUMENTS) == cases[k].arguments);
    REQUIRE(uses_effect(p, EFFECT_READ_FILE) == cases[k].files);
    REQUIRE(uses_effect(p, EFFECT_CREATE_FILE) == cases[k].files);
    REQUIRE(uses_streams(p) == cases[k].streams);
    for (unsigned e = EFFECT_ARGUMENTS; e <= EFFECT_CREATE_FILE; e++)
      REQUIRE(!reaches_effect(p, (Effect)e));
    uint64_t v;
    Error e;
    /* No grants at all, then each set of them. */
    const bool any = cases[k].arguments || cases[k].files;
    REQUIRE(evaluate(p, &v, &e) == !(any || cases[k].streams));
    REQUIRE(evaluate_granted(p, NULL, &v, &e) == !(any || cases[k].streams));
    if (cases[k].streams)
      REQUIRE(e.code == 15);
    else if (any)
      REQUIRE(e.code == 16);
    REQUIRE(evaluate_with(p, &streams, &v, &e) == !any);
    REQUIRE(!any || e.code == 16);
    for (unsigned set = 0; set < 4; set++) {
      const Grants grants = {set & 1 ? &streams : NULL, set & 2 ? &files : NULL,
                             NULL, 0, NULL, NULL};
      const bool may =
          (!cases[k].streams || set & 1) && (!cases[k].files || set & 2);
      REQUIRE(evaluate_granted(p, &grants, &v, &e) == may);
      REQUIRE(may ? v == 7
                  : e.code == (cases[k].streams && !(set & 1) ? 15 : 16));
    }
    release(p);
  }
  REQUIRE(!d.reads && !d.creates);
  /* What main can reach. */
  Program *p = build("import std::fs import std::args fn quiet(){"
                     "fs::create_file(b\"a\",b\"b\").count} fn main(){"
                     "let mut b=array(u8,1) fs::read_file(b\"a\",b).count}");
  REQUIRE(reaches_effect(p, EFFECT_READ_FILE) &&
          !reaches_effect(p, EFFECT_CREATE_FILE) &&
          !reaches_effect(p, EFFECT_ARGUMENTS));
  release(p);
  p = build("import std::fs fn main(){fs::create_file(b\"a\",b\"b\").count}");
  REQUIRE(reaches_effect(p, EFFECT_CREATE_FILE) &&
          !reaches_effect(p, EFFECT_READ_FILE) &&
          !reaches_effect(p, EFFECT_ARGUMENTS));
  release(p);
  p = build("import std::args fn main(){args::count()}");
  REQUIRE(reaches_effect(p, EFFECT_ARGUMENTS));
  release(p);
}
/* The smallest budget with which a program ends. */
static uint64_t least_fuel(const char *text, Moved answer) {
  Program *p = build(text);
  uint64_t least = 0;
  for (;; least++) {
    Disk d = {.answer = answer};
    const Files files = {&d, disk_read, disk_create};
    const Argument a = {(const unsigned char *)"abc", 3};
    const Grants grants = {NULL, &files, &a, 1, NULL, NULL};
    Run limited = {.fuel = least, .grants = &grants};
    uint64_t v;
    Error e;
    if (evaluate_run(p, &limited, &v, &e))
      break;
    REQUIRE(e.code == 3 && least < 1000);
  }
  release(p);
  return least;
}
/* The cost is of what is offered and of the name, never of what moved. */
static void fuel(void) {
  static const struct {
    const char *before, *after;
    unsigned names; /* how many units those are */
  } ways[] = {
      {"import std::args fn main(){let mut b=array(u8,100) args::get(0,b[..",
       "]).count}", 0},
      {"import std::fs fn main(){let mut b=array(u8,100) "
       "fs::read_file(b\"f\",b[..",
       "]).count}", 1},
      {"import std::fs fn main(){let mut b=array(u8,100) "
       "fs::create_file(b\"f\",b[..",
       "]).count}", 1},
      {"import std::fs fn main(){let mut b=array(u8,100) "
       "fs::create_file(b[..",
       "],b\"\").count}", 0}};
  static const unsigned size[] = {0, 1, 8, 9, 16, 17, 100},
                        units[] = {0, 1, 1, 2, 2, 3, 13};
  for (unsigned w = 0; w < sizeof ways / sizeof *ways; w++) {
    uint64_t rest = 0;
    for (unsigned k = 0; k < 7; k++) {
      char text[256];
      snprintf(text, sizeof text, "%s%u%s", ways[w].before, size[k],
               ways[w].after);
      const uint64_t all = least_fuel(text, (Moved){OUTCOME_MISSING, 0});
      if (!k)
        rest = all;
      REQUIRE(all == rest + units[k]);
    }
  }
  /* Too little for the bytes: the host is not even asked. */
  Program *p = build("import std::fs fn main(){let mut b=array(u8,4000) "
                     "fs::read_file(b\"f\",b).count}");
  for (uint64_t f = 0; f <= 500; f++) {
    Disk d = {.answer = {OUTCOME_OK, 0}};
    const Files files = {&d, disk_read, disk_create};
    const Grants grants = {NULL, &files, NULL, 0, NULL, NULL};
    Run limited = {.fuel = f, .grants = &grants};
    uint64_t v;
    Error e;
    REQUIRE(!evaluate_run(p, &limited, &v, &e) && e.code == 3 && !d.reads);
  }
  release(p);
}
/* std::text needs nothing from outside. */
static void text(void) {
  static const struct {
    const char *digits;
    unsigned status;
    uint64_t value;
  } numbers[] = {{"0", 0, 0},
                 {"7", 0, 7},
                 {"000000000000000000000000000042", 0, 42},
                 {"4294967296", 0, UINT64_C(1) << 32},
                 {"18446744073709551609", 0, UINT64_MAX - 6},
                 {"18446744073709551615", 0, UINT64_MAX},
                 {"018446744073709551615", 0, UINT64_MAX},
                 {"18446744073709551616", 2, 0},
                 {"18446744073709551620", 2, 0},
                 {"99999999999999999999", 2, 0},
                 {"100000000000000000000", 2, 0},
                 {"184467440737095516150", 2, 0},
                 {"", 1, 0},
                 {" 1", 1, 0},
                 {"1 ", 1, 0},
                 {"+1", 1, 0},
                 {"-1", 1, 0},
                 {"1_0", 1, 0},
                 {"0x1", 1, 0},
                 {"/", 1, 0},
                 {":", 1, 0},
                 {"1.", 1, 0},
                 {"\\xb1", 1, 0},
                 {"99999999999999999999x", 1, 0}};
  char say[512];
  for (unsigned k = 0; k < sizeof numbers / sizeof *numbers; k++) {
    snprintf(say, sizeof say,
             "import std::text fn main(){let n=text::parse_u64(b\"%s\") "
             "if n.status!=cast(text::Status,%uu8){return 1} "
             "if n.value!=%" PRIu64 "{return 2} 0}",
             numbers[k].digits, numbers[k].status, numbers[k].value);
    Ran r = run(say, NULL, NULL, 0);
    REQUIRE(r.ok && !r.value);
  }
  static const uint64_t values[] = {0,
                                    9,
                                    10,
                                    99,
                                    100,
                                    UINT32_MAX,
                                    UINT64_C(9999999999999999999),
                                    UINT64_C(10000000000000000000),
                                    UINT64_MAX};
  for (unsigned k = 0; k < sizeof values / sizeof *values; k++) {
    char digits[24];
    const int n = snprintf(digits, sizeof digits, "%" PRIu64, values[k]);
    /* Room for more, an exact fit and one byte less, which leaves all as it
       was and says how much it takes. */
    for (int room = n + 1; room >= n - 1; room--) {
      const bool fits = room >= n;
      snprintf(say, sizeof say,
               "import std::text fn main(){let mut b=array(u8,25) b[0]=1u8 "
               "b[%d]=1u8 "
               "let d=text::format_u64(%" PRIu64 ",b[..%d]) "
               "if d.count!=%d||d.status!=text::Status::%s{return 1} "
               "if b[%d]!=1||b[0]!=%du8{return 2} "
               "if %stext::equals(b[..%d],b\"%s\"){return 3} 0}",
               fits ? n : n - 1, values[k], room, n, fits ? "Ok" : "Small",
               fits ? n : n - 1, fits ? digits[0] : 1, fits ? "!" : "", n,
               digits);
      Ran r = run(say, NULL, NULL, 0);
      REQUIRE(r.ok && !r.value);
    }
  }
  static const struct {
    const char *a, *b;
    bool equal, starts, ends;
  } pairs[] = {{"", "", true, true, true},
               {"a", "", false, true, true},
               {"", "a", false, false, false},
               {"ab", "a", false, true, false},
               {"ab", "b", false, false, true},
               {"ab", "ab", true, true, true},
               {"ab", "aB", false, false, false},
               {"ab", "Ab", false, false, false},
               {"aba", "a", false, true, true},
               {"aab", "ab", false, false, true},
               {"ab", "abc", false, false, false},
               {"bc", "abc", false, false, false},
               {"\\xff\\x00", "\\xff", false, true, false},
               {"\\x00", "", false, true, true}};
  for (unsigned k = 0; k < sizeof pairs / sizeof *pairs; k++) {
    snprintf(say, sizeof say,
             "import std::text fn main(){let a=b\"%s\" let b=b\"%s\" "
             "let mut n=0 if text::equals(a,b){n=n+1} "
             "if text::starts_with(a,b){n=n+2} if text::ends_with(a,b){n=n+4} "
             "n}",
             pairs[k].a, pairs[k].b);
    Ran r = run(say, NULL, NULL, 0);
    REQUIRE(r.ok && r.value == (uint64_t)(pairs[k].equal + pairs[k].starts * 2 +
                                          pairs[k].ends * 4));
  }
}
/* What an import gives and what has no name. */
static void naming(void) {
  static const struct {
    const char *text;
    unsigned code;
  } bad[] = {
      {"import std::files fn main(){0}", 234},
      {"import std::fs import std::fs fn main(){0}", 236},
      {"import std::args fn main(){args::missing()}", 205},
      {"import std::fs fn main(){fs::outcome(1).count}", 231},
      {"import std::args fn main(){fs::read_file(b\"a\",b\"b\").count}", 234},
      {"import std::io fn main(){args::count()}", 234},
      {"fn main(){host_arguments()}", 205},
      {"fn main(){let mut b=array(u8,2) host_argument(0,b)}", 205},
      {"import std::fs fn main(){let mut b=array(u8,2) "
       "host_read_file(b\"a\",b)}",
       205},
      {"import std::fs fn main(){host_create_file(b\"a\",b\"b\")}", 205},
      {"import std::fs fn main(){fs::host_create_file(b\"a\",b\"b\")}", 205},
      /* A buffer that may not be changed, elements of another type, and the
         name of a file under the bytes that it gets. */
      {"import std::args fn main(){let b=[1u8] args::get(0,b).count}", 225},
      {"import std::args fn main(){let mut b=[1i8] args::get(0,b).count}", 208},
      {"import std::fs fn main(){let mut b=[97u8,0u8] "
       "fs::read_file(b[..1],b[..]).count}",
       223},
      {"import std::fs fn main(){let mut b=[97u8,0u8] "
       "fs::read_file(b,b).count}",
       223}};
  for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
    Error e = {0};
    source = bad[k].text;
    Program *p = compile((const unsigned char *)source, strlen(source), &e);
    if (p || e.code != bad[k].code)
      fprintf(stderr, "E%u %u %u, not E%u\n", e.code, e.at.start, e.at.end,
              bad[k].code);
    REQUIRE(!p && e.code == bad[k].code);
  }
  /* The name and the bytes of a new file may be the same, as both are read. */
  Disk d = {.answer = {OUTCOME_OK, 2}};
  Ran r = run("import std::fs fn main(){let b=b\"ab\" "
              "fs::create_file(b,b).count}",
              &d, NULL, 0);
  REQUIRE(r.ok && r.value == 2 && !memcmp(d.data, "ab", 2));
  r = run("fn host_arguments(){3} fn main(){host_arguments()}", NULL, NULL, 0);
  REQUIRE(r.ok && r.value == 3);
}
/* One field of an instruction that was right. */
#define BAD(field, val)                                                        \
  do {                                                                         \
    ir_copy(bad, &p->ir);                                                      \
    bad->field = (val);                                                        \
    if (check_ir(bad) != IR_INVALID) {                                         \
      fprintf(stderr, "accepted mutation at line %d, op %u\n", __LINE__,       \
              p->ir.ins[j].op);                                                \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static void rules(void) {
  /* Four lengths, which become the operations. */
  static const char text[] =
      "fn f(v:u8[],m:mut u8[],w:mut u16[],o:own u8[],n:u64,s:mut i8[],"
      "k:u32,q:mut u8[])->u64{"
      "let x=array(u8,4) let t=v[0..1] "
      "let a=len(m) let b=len(m) let c=len(m) let d=len(v) a+b+c+d+n}"
      "fn main()->u64{let mut m=array(u8,2) let mut w=array(u16,2) "
      "let mut s=array(i8,2) let mut q=array(u8,2) "
      "f(b\"abc\",m,w,own(u8,3),5,s,1u32,q)}";
  Program *p = build(text), *spare = calloc(1, sizeof *spare);
  REQUIRE(spare);
  IR *bad = &spare->ir;
  enum { V, M, W, O, N, S, K, Q };
  unsigned at[4] = {0}, found = 0, array = 0, window = 0;
  for (unsigned r = 0; r < p->ir.f[0].end; r++) {
    Inst *i = &p->ir.ins[r];
    if (i->op == ARRAY)
      array = r;
    if (i->op == SLICE)
      window = r;
    if (i->op == LEN && i->arg[0] < Q + 1 && r > window && window) {
      REQUIRE(found < 4);
      static const unsigned char op[] = {ARG_COUNT, ARG_GET, READ_FILE,
                                         CREATE_FILE},
                                 from[] = {0, N, V, V}, to[] = {0, M, M, Q};
      i->op = op[found];
      i->n = found ? 2 : 0;
      i->arg[0] = from[found];
      i->arg[1] = to[found];
      at[found++] = r;
    }
  }
  REQUIRE(found == 4 && array && check_ir(&p->ir) == IR_VALID);
  for (unsigned k = 0; k < 4; k++) {
    const unsigned j = at[k];
    BAD(ins[j].n, 1);
    BAD(ins[j].n, 3);
    BAD(ins[j].n, k ? 0 : 2);
    BAD(ins[j].type, U32);
    BAD(ins[j].type, I64);
    BAD(ins[j].type, BOOL);
    BAD(ins[j].type, UNIT);
    BAD(ins[j].type, 0);
    BAD(ins[j].elem, U8);
    BAD(ins[j].target, 1);
    BAD(ins[j].target, UINT16_MAX);
    if (!k)
      continue;
    const uint16_t strange[] = {W,
                                O,
                                S,
                                K,
                                (uint16_t)array,
                                (uint16_t)window,
                                (uint16_t)j,
                                (uint16_t)(j + 1),
                                UINT16_MAX,
                                (uint16_t)p->ir.f[1].first};
    for (unsigned s = 0; s < sizeof strange / sizeof *strange; s++) {
      BAD(ins[j].arg[0], strange[s]);
      BAD(ins[j].arg[1], strange[s]);
    }
    BAD(ins[j].arg[1], N);
    if (k == 1) { /* an index is no slice */
      BAD(ins[j].arg[0], V);
      BAD(ins[j].arg[0], M);
    } else {
      BAD(ins[j].arg[0], N);
    }
    if (k < 3) /* a view cannot be written, */
      BAD(ins[j].arg[1], V);
    if (k == 2) /* nor a file be read over its name */
      BAD(ins[j].arg[0], M);
  }
  for (unsigned way = 0; way < 4; way++) { /* and what is as good */
    ir_copy(bad, &p->ir);
    if (!way)
      bad->ins[at[2]].arg[0] = Q;
    else if (way == 1)
      bad->ins[at[3]].arg[1] = V;
    else if (way == 2)
      bad->ins[at[3]].arg[0] = Q;
    else
      bad->ins[at[1]].arg[0] = (uint16_t)at[0];
    REQUIRE(check_ir(bad) == IR_VALID);
  }
  ir_discard(bad);
  free(spare);
  release(p);
}
/* A window made before a read shows what is not there any more. A creation, a
   count and a read into other bytes leave it as it is. */
static void windows(void) {
  static const char *const text[] = {
      "fn f(v:u8[],m:mut u8[],q:mut u8[])->u64{let t=m[1..2] let a=len(v) "
      "a+cast(u64,t[0])}"
      "fn main()->u64{let mut m=array(u8,2) let mut q=array(u8,2) "
      "f(b\"a\",m,q)}",
      "fn f(v:u8[],m:mut u8[],q:mut u8[])->u64{let a=len(v) let t=m[1..2] "
      "a+cast(u64,t[0])}"
      "fn main()->u64{let mut m=array(u8,2) let mut q=array(u8,2) "
      "f(b\"a\",m,q)}"};
  for (unsigned k = 0; k < 2; k++)
    for (unsigned op = READ_FILE; op <= CREATE_FILE; op++)
      for (unsigned to = 1; to < 3; to++) {
        Program *p = build(text[k]);
        for (unsigned r = 0; r < p->ir.f[0].end; r++)
          if (p->ir.ins[r].op == LEN && !p->ir.ins[r].arg[0]) {
            p->ir.ins[r].op = (unsigned char)op;
            p->ir.ins[r].n = 2;
            p->ir.ins[r].arg[1] = (uint16_t)to;
          }
        REQUIRE((check_ir(&p->ir) == IR_VALID) ==
                !(!k && op == READ_FILE && to == 1));
        release(p);
      }
  /* The same of an argument, whose index is the length before it. */
  for (unsigned to = 1; to < 3; to++) {
    Program *p = build(
        "fn f(v:u8[],m:mut u8[],q:mut u8[])->u64{let t=m[1..2] let n=len(q) "
        "let a=len(v) a+n+cast(u64,t[0])}"
        "fn main()->u64{let mut m=array(u8,2) let mut q=array(u8,2) "
        "f(b\"a\",m,q)}");
    unsigned index = 0;
    for (unsigned r = 0; r < p->ir.f[0].end; r++)
      if (p->ir.ins[r].op == LEN) {
        if (p->ir.ins[r].arg[0] == 2)
          index = r;
        if (p->ir.ins[r].arg[0])
          continue;
        p->ir.ins[r].op = ARG_GET;
        p->ir.ins[r].n = 2;
        p->ir.ins[r].arg[0] = (uint16_t)index;
        p->ir.ins[r].arg[1] = (uint16_t)to;
      }
    REQUIRE(index && (check_ir(&p->ir) == IR_VALID) == (to == 2));
    release(p);
  }
}
int main(void) {
  answers();
  names();
  arguments();
  effects();
  permission();
  fuel();
  text();
  naming();
  rules();
  windows();
  return 0;
}
