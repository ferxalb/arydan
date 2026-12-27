/* Every changed program that the witness still accepts, run and compared with
   the interpreter. Changes are made to the machine code of functions and to
   linked files. Each accepted one runs in a process of its own with a limit on
   its time, and changed code also without any system call but the last. The
   expectation comes from EryIR and never from the unchanged native code.
   For a host that is the target. */
#define _GNU_SOURCE
#include "../differential/run.h"
#include "backend/check/decode.h"
#include "backend/native/native.h"
#include "holding.h"
#include "once.h"
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SANITIZED 1
#endif
#elif defined(__SANITIZE_ADDRESS__)
#define SANITIZED 1
#endif
static char source[1 << 16];
static size_t length;     /* of the functions, before a main is added */
static unsigned function; /* that is changed */
static unsigned seen;     /* and the one that is called: itself, or go */
static bool holds;        /* the program has storage */
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x)) {                                                                \
      fprintf(stderr, "failed line %d: %s\nfunction %u of %s\n", __LINE__, #x, \
              function, source);                                               \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
static uint64_t seed = 77;
static uint64_t random64(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  return seed ^= seed << 17;
}
static unsigned pick(unsigned n) { return (unsigned)(random64() >> 33) % n; }
static unsigned long tried, accepted, images;

static const struct {
  const char *name;
  unsigned bits;
  bool sign;
} types[] = {{"u8", 8, false},   {"i8", 8, true},    {"u16", 16, false},
             {"i16", 16, true},  {"u32", 32, false}, {"i32", 32, true},
             {"u64", 64, false}, {"i64", 64, true}};
enum { TYPES_OF = 8, VECTORS = 48 };
static size_t say(size_t n, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
static size_t say(size_t n, const char *format, ...) {
  va_list list;
  va_start(list, format);
  int k = vsnprintf(source + n, sizeof source - n, format, list);
  va_end(list);
  REQUIRE(k >= 0 && (size_t)k < sizeof source - n);
  return n + (size_t)k;
}
/* One function for each operation of a type. */
static void operations(unsigned type) {
  static const char *const
      binary[] = {"+", "-", "*", "/", "%", "&", "|", "^"},
      *const shifts[] = {"<<", ">>"}, *const wraps[] = {"add", "sub", "mul"},
      *const compare[] = {"==", "!=", "<", "<=", ">", ">="};
  const char *t = types[type].name;
  size_t n = 0;
  unsigned k = 0;
  for (unsigned i = 0; i < 8; i++)
    n = say(n, "fn f%u(x:%s,y:%s)->%s{x%sy}", k++, t, t, t, binary[i]);
  for (unsigned i = 0; i < 2; i++)
    n = say(n, "fn f%u(x:%s,y:u64)->%s{x%sy}", k++, t, t, shifts[i]);
  for (unsigned i = 0; i < 3; i++)
    n = say(n, "fn f%u(x:%s,y:%s)->%s{wrapping_%s(x,y)}", k++, t, t, t,
            wraps[i]);
  for (unsigned i = 0; i < 6; i++)
    n = say(n, "fn f%u(x:%s,y:%s)->bool{x%sy}", k++, t, t, compare[i]);
  for (unsigned i = 0; i < TYPES_OF; i++)
    if (i != type)
      n = say(n, "fn f%u(x:%s)->%s{cast(%s,x)}", k++, t, types[i].name,
              types[i].name);
  n = say(n, "fn f%u(x:%s)->%s{~x}", k++, t, t);
  if (types[type].sign)
    n = say(n, "fn f%u(x:%s)->%s{-x}fn f%u(x:%s)->%s{x/~0%s}", k, t, t, k + 1,
            t, t, t),
    k += 2;
  n = say(n, "fn f%u(x:%s)->%s{x/7%s}fn f%u(x:%s)->%s{x%%10%s}", k, t, t, t,
          k + 1, t, t, t);
  k += 2;
  n = say(n, "fn f%u(x:%s)->%s{x/8%s}fn f%u(x:%s)->%s{x%%16%s}", k, t, t, t,
          k + 1, t, t, t);
  length = n;
}
/* Control flow, slots, calls, arguments on the stack, registers of the caller
   and values that find no register. */
static const char bodies[] =
    "fn f(a:u64,b:u64)->u64{let mut s=0 let mut i=0 while i<a%7{if s>b{return "
    "s-b} s=s+i*3 i=i+1} s^b}"
    "fn g(a:i64,b:i64)->i64{if a<b{return ~a} if a==b||b>9i64{return b-a} "
    "~(a^b)}"
    "fn h(a:u32,b:bool)->bool{let mut x=a!=5u32&&a>=2u32 if b{x=!x} x}"
    "fn i(a:u64,b:i8,c:u16,d:i32,e:bool,f:i64,g:u8,h:i16)->u64{"
    "if e{return wrapping_add(a,cast(u64,c))} "
    "if h<0i16{return cast(u64,g)} cast(u64,d)+cast(u64,b)+cast(u64,f)}"
    "fn j(a:u8,b:u8){let c=a/b if c==9u8{return}}"
    "fn k(a:u64,b:u64)->u64{j(9u8,cast(u8,b%3)) "
    "i(a,-1i8,cast(u16,b&15|1),3i32,b>2,-9i64,7u8,-8i16)-f(a,b)}"
    "fn l(a:u64,b:u64)->u64{let c=a^1 let d=a^2 let e=a^3 let f=a^4 let g=a^5 "
    "let h=a^6 let i=a^7 let j=a^8 let k=a^9 let l=a^10 let m=a^11 let n=a^12 "
    "let o=a^13 let p=a^14 let q=a^15 let r=k(a%9,b%5) "
    "let s=wrapping_add(c,d) let t=wrapping_mul(e,f) let u=wrapping_sub(g,h) "
    "let v=wrapping_add(i,j) let w=wrapping_mul(k,l) let x=wrapping_sub(m,n) "
    "let y=wrapping_add(o,p) s^t^u^v^w^x^y^q^r^b}"
    /* Divisions, checks and loads that are done once. */
    "fn m(a:u64,b:u64)->u64{let c=b|1 let d=a/c if d>2{return d*7+a%c} d}"
    "fn n(a:i64,b:i64)->i64{let c=b|1i64 let d=a%c if d>2i64{return d+a/c} d}"
    "fn o(a:u64,b:u64)->u64{let mut c=[a,b,7,a^b] let d=a%4 let e=c[d] "
    "c[b%2]=5 let mut f=0 while f<4{c[f]=c[f]^c[d] f=f+1} e^c[d]^c[d]}";

typedef struct {
  uint64_t argument[8];
  bool trapped;
  uint64_t value;
  unsigned code, start, end;
} Case;
static Case cases[VECTORS];
static uint64_t extended(uint64_t v, unsigned type) {
  uint64_t top = type_mask(type), sign = type_sign(type);
  v &= top;
  return v & sign ? v | ~top : v;
}
static uint64_t edge(unsigned k, unsigned type) {
  uint64_t top = type_mask(type), sign = type_sign(type);
  if (type == BOOL)
    return k & 1;
  switch (k) {
  case 0:
    return 0;
  case 1:
    return 1;
  case 2:
    return extended(top, type);
  case 3:
    return extended(sign ? sign : top >> 1, type);
  case 4:
    return extended(sign ? sign - 1 : top - 1, type);
  default:
    return extended(random64() >> pick(64), type);
  }
}
static size_t literal(size_t n, uint64_t v, unsigned type) {
  if (type == BOOL)
    return say(n, v ? "true" : "false");
  const char *name = NULL;
  for (unsigned t = 0; t < TYPES_OF; t++)
    if (types[t].bits == 8 * type_bytes(type) &&
        types[t].sign == is_signed(type))
      name = types[t].name;
  REQUIRE(name);
  bool negative = is_signed(type) && v >> 63;
  return say(n, "%s%llu%s", negative ? "~" : "",
             (unsigned long long)(negative ? ~v : v), name);
}
/* What the interpreter does with a main that makes one call. The functions keep
   their text and so their spans. */
static void expect(const Function *f, const Inst *parameters, const char *name,
                   Case *c) {
  size_t n = say(length, "fn main()->u64{");
  if (f->returns != UNIT)
    n = say(n, "let r=");
  n = say(n, "%s(", name);
  for (unsigned a = 0; a < f->arity; a++) {
    n = a ? say(n, ",") : n;
    n = literal(n, c->argument[a], parameters[a].type);
  }
  if (f->returns == UNIT)
    say(n, ") 0}");
  else if (f->returns == BOOL)
    say(n, ") if r{return 1} 0}");
  else if (f->returns == U64)
    say(n, ") r}");
  else if (is_signed(f->returns))
    say(n, ") if r>=cast(%s,0){return cast(u64,r)} ~cast(u64,~r)}",
        f->returns == I64   ? "i64"
        : f->returns == I32 ? "i32"
        : f->returns == I16 ? "i16"
                            : "i8");
  else
    say(n, ") cast(u64,r)}");
  Error e = {0};
  Program *p =
      compile((const unsigned char *)source, (unsigned)strlen(source), &e);
  if (!p)
    fprintf(stderr, "E%u %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(p);
  c->trapped = !evaluate(p, &c->value, &e);
  if (c->trapped) {
    c->code = e.code;
    c->start = e.at.start;
    c->end = e.at.end;
    REQUIRE(e.code >= 400 && e.at.end <= length);
  }
  release(p);
}
/* 0 if the code does what the interpreter did in every case. */
static int conforms(const Loaded *l, bool value) {
  for (unsigned k = 0; k < VECTORS; k++) {
    const Case *c = &cases[k];
    Outcome o = run_call(l, l->entry[seen], c->argument);
    if (o.trapped != c->trapped || o.broken || o.held || o.kept)
      return 1;
    if (o.trapped ? o.code != c->code || o.start != c->start || o.end != c->end
                  : value && o.value != c->value)
      return 1;
  }
  return 0;
}
static void limits(void) {
  struct rlimit r = {1, 1};
  setrlimit(RLIMIT_CPU, &r);
  r.rlim_cur = r.rlim_max = 0;
  setrlimit(RLIMIT_CORE, &r);
  alarm(5);
}
#ifndef SANITIZED
/* The rest of a child has only these calls. The runtime of the test maps and
   returns memory with them, and changed code has no instruction for any. */
static bool confined(void) {
  if (!holds)
    return !prctl(PR_SET_SECCOMP, SECCOMP_MODE_STRICT);
#define ALLOWED(n)                                                             \
  BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_##n, 0, 1),                          \
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
  struct sock_filter only[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      ALLOWED(mmap),
      ALLOWED(munmap),
      ALLOWED(mprotect),
      ALLOWED(exit),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL)};
  struct sock_fprog program = {sizeof only / sizeof *only, only};
  return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) &&
         !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program);
}
#endif
/* Runs it apart. A child that is stopped, or that asks the system for anything
   else than to end, fails. */
static bool apart(const Loaded *l, bool value) {
  int status = 0;
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    limits();
#ifndef SANITIZED
    if (!confined())
      _exit(3);
#endif
    syscall(SYS_exit, conforms(l, value));
  }
  REQUIRE(waitpid(child, &status, 0) == child);
  return WIFEXITED(status) && !WEXITSTATUS(status);
}
typedef struct {
  Claim claim;
  unsigned char *code, *was;
  uint32_t size;
  Object *object;
  Witness *witness;
  bool value;
} Subject;
static Loaded loaded;
static void attempt(Subject *s) {
  if (!memcmp(s->code, s->was, s->size))
    return;
  tried++;
  if (!witness_function(s->witness, function, &s->claim))
    return;
  accepted++;
  memcpy(s->object->bytes + 64 + loaded.entry[function], s->code, s->size);
  REQUIRE(run_load(&loaded, s->object, NULL, 0));
  if (!apart(&loaded, s->value)) {
    for (uint32_t k = 0; k < s->size; k++)
      if (s->code[k] != s->was[k])
        fprintf(stderr, "byte %u: %02x to %02x\n", k, s->was[k], s->code[k]);
    REQUIRE(false && "an accepted change of code changes what it does");
  }
  memcpy(s->object->bytes + 64 + loaded.entry[function], s->was, s->size);
}
static void restore(Subject *s) { memcpy(s->code, s->was, s->size); }
static void change(Subject *s, unsigned rounds) {
  /* Every value of every byte. */
  for (uint32_t at = 0; at < s->size; at++) {
    for (unsigned byte = 0; byte < 256; byte++) {
      s->code[at] = (unsigned char)byte;
      attempt(s);
    }
    restore(s);
  }
  enum { DIVISION = 21 };
  static uint32_t start[1 << 14];
  uint32_t n = 0;
  Decoded d;
  for (uint32_t at = 0; at < s->size; n++) {
    unsigned size = decode(s->was + at, s->size - at, &d);
    /* The division is one step for the witness, and its first instruction is of
       a form that nothing else has. The changes of single bytes reach into it.
     */
    if (!size && s->size - at >= DIVISION &&
        !memcmp(s->was + at, "\x48\x89\xc2", 3))
      size = DIVISION;
    REQUIRE(size && n + 1 < sizeof start / sizeof *start);
    start[n] = at;
    at += size;
  }
  start[n] = s->size;
  /* Neighbours that change places, and any instruction in place of another of
     the same length. */
  for (uint32_t k = 0; k + 1 < n; k++) {
    uint32_t a = start[k + 1] - start[k], b = start[k + 2] - start[k + 1];
    memcpy(s->code + start[k], s->was + start[k + 1], b);
    memcpy(s->code + start[k] + b, s->was + start[k], a);
    attempt(s);
    restore(s);
  }
  for (uint32_t k = 0; k < n; k++)
    for (uint32_t j = 0; j < n; j++) {
      uint32_t size = start[k + 1] - start[k];
      if (start[j + 1] - start[j] != size)
        continue;
      memcpy(s->code + start[k], s->was + start[j], size);
      attempt(s);
      restore(s);
    }
  /* A comparison and its jump that are not there. */
  for (uint32_t k = 1; k < n; k++) {
    decode(s->was + start[k], s->size - start[k], &d);
    uint32_t from = start[k - 1], to = start[k + 1];
    if (d.op != D_JCC || to - from < 8)
      continue;
    for (; to - from != 3 && from < to; from += 2)
      memcpy(s->code + from, "\x33\xc0", 2); /* xor eax, eax */
    if (from < to)
      memcpy(s->code + from, "\x48\x8b\xc0", 3); /* mov rax, rax */
    attempt(s);
    restore(s);
  }
  /* Two bytes of one instruction, or one of each of two neighbours. */
  for (unsigned round = 0; round < rounds; round++) {
    uint32_t k = pick(n), last = k + 2 < n ? k + 2 : n,
             span = start[last] - start[k];
    s->code[start[k] + pick(span)] = (unsigned char)pick(256);
    s->code[start[k] + pick(span)] ^= (unsigned char)(1u << pick(8));
    attempt(s);
    restore(s);
  }
}
static void *duplicate(const void *from, size_t n) {
  void *to = malloc(n ? n : 1);
  REQUIRE(to);
  return n ? memcpy(to, from, n) : to;
}
static const Program *subject;
static Claim kept[64];
static LeftOut left_out[64];
static void keep(void *context, unsigned k, Claim *c) {
  const Function *f = &subject->ir.f[k];
  unsigned blocks = f->block_end - f->block,
           values = values_of(&subject->ir, f);
  (void)context;
  REQUIRE(k < 64);
  kept[k] = *c;
  kept[k].code = duplicate(c->code, c->size);
  kept[k].links = duplicate(c->links, c->nlinks * sizeof *c->links);
  kept[k].block = duplicate(c->block, (blocks + 1) * sizeof *c->block);
  kept[k].place = duplicate(c->place, values * sizeof *c->place);
  kept[k].global = duplicate(c->global, c->nglobal * sizeof *c->global);
  kept[k].live =
      duplicate(c->live, (size_t)blocks * c->words * sizeof *c->live);
  left_out[k] = copy_left_out(&subject->ir, k, c, &kept[k]);
}
static void code(unsigned rounds) {
  say(length, "fn main()->u64{0}");
  Error e = {0};
  Program *p =
      compile((const unsigned char *)source, (unsigned)strlen(source), &e);
  if (!p)
    fprintf(stderr, "E%u %u: %s\n", e.code, e.at.start, e.message);
  REQUIRE(p);
  subject = p;
  Observer o = {.claimed = keep};
  Object object;
  REQUIRE(emit_observed(p, find_target("x86_64-linux"), &object, &e, &o) &&
          !o.repeated);
  Layout layout;
  layout_all(&p->ir, &layout);
  Witness *w = witness_open(&p->ir, &layout);
  REQUIRE(w);
  for (function = 0; function + 1 < p->ir.nf; function++) {
    seen = holds ? p->ir.nf - 2 : function;
    const Function *f = &p->ir.f[seen];
    const Inst *parameters = &p->ir.ins[f->first];
    char name[32];
    snprintf(name, sizeof name, "%.*s", (int)(f->name.end - f->name.start),
             source + f->name.start);
    for (unsigned k = 0; k < VECTORS; k++) {
      memset(&cases[k], 0, sizeof cases[k]);
      for (unsigned a = 0; a < f->arity; a++)
        cases[k].argument[a] = edge(k < 25  ? a % 2 ? k / 5 : k % 5
                                    : k % 3 ? 5
                                            : pick(8),
                                    parameters[a].type);
      if (holds)
        cases[k].argument[0] = k < 40 ? k : pick(1 << 20);
      expect(f, parameters, name, &cases[k]);
    }
    Subject s = {.claim = kept[function],
                 .was = duplicate(kept[function].code, kept[function].size),
                 .code = duplicate(kept[function].code, kept[function].size),
                 .size = kept[function].size,
                 .object = &object,
                 .witness = w,
                 .value = f->returns != UNIT};
    s.claim.code = s.code;
    REQUIRE(run_load(&loaded, &object, NULL, 0));
    REQUIRE(witness_function(w, function, &s.claim) && apart(&loaded, s.value));
    change(&s, rounds);
    free(s.code);
    free(s.was);
  }
  for (unsigned k = 0; k < p->ir.nf; k++) {
    free((void *)(uintptr_t)kept[k].code);
    free((void *)(uintptr_t)kept[k].links);
    free((void *)(uintptr_t)kept[k].block);
    free((void *)(uintptr_t)kept[k].place);
    free((void *)(uintptr_t)kept[k].global);
    free((void *)(uintptr_t)kept[k].live);
    free_left_out(&left_out[k]);
  }
  witness_close(w);
  free_object(&object);
  release(p);
}

/* A program as a file, started as a user would. */
static int start(const char *path, const unsigned char *image, size_t size,
                 char out[64]) {
  int ends[2], status = 0;
  if (image) {
    unlink(path);
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0700);
    REQUIRE(fd >= 0 && write(fd, image, size) == (ssize_t)size && !close(fd));
  }
  REQUIRE(!pipe2(ends, O_CLOEXEC));
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    char *arguments[] = {(char *)(uintptr_t)path, NULL};
    limits();
    dup2(ends[1], 1);
    execve(path, arguments, arguments + 1);
    _exit(99);
  }
  close(ends[1]);
  size_t have = 0;
  for (ssize_t got;
       have < 63 && (got = read(ends[0], out + have, 63 - have)) > 0;)
    have += (size_t)got;
  out[have] = 0;
  close(ends[0]);
  REQUIRE(waitpid(child, &status, 0) == child);
  return status;
}
static bool tool(char *const *arguments) {
  int status = 0;
  pid_t child = fork();
  REQUIRE(child >= 0);
  if (!child) {
    alarm(20);
    execv(arguments[0], arguments);
    _exit(127);
  }
  REQUIRE(waitpid(child, &status, 0) == child);
  return WIFEXITED(status) && !WEXITSTATUS(status);
}
static void linked(char *cli, const char *dir, const char *text, bool every) {
  char file[4096], path[4096], want[64], got[64];
  length = say(0, "%s", text);
  Error e = {0};
  Program *p = compile((const unsigned char *)source, (unsigned)length, &e);
  Object object;
  REQUIRE(p && emit_once(p, find_target("x86_64-linux"), &object, &e));
  uint64_t value = 0;
  bool ok = evaluate(p, &value, &e);
  if (ok)
    snprintf(want, sizeof want, "%llu\n", (unsigned long long)value);
  else
    snprintf(want, sizeof want, "E%u %u %u\n", e.code, e.at.start, e.at.end);
  release(p);
  snprintf(file, sizeof file, "%s/mutant.ery", dir);
  snprintf(path, sizeof path, "%s/mutant", dir);
  FILE *f = fopen(file, "wb");
  REQUIRE(f && fwrite(source, 1, length, f) == length && !fclose(f));
  unlink(path);
  char target[] = "x86_64-linux", backend[] = "native";
  char *build[] = {cli,     (char[]){"build"},
                   file,    (char[]){"--backend"},
                   backend, (char[]){"--target"},
                   target,  (char[]){"--out"},
                   path,    NULL};
  REQUIRE(tool(build));
  static unsigned char image[1 << 16];
  f = fopen(path, "rb");
  REQUIRE(f);
  size_t size = fread(image, 1, sizeof image, f);
  REQUIRE(!fclose(f) && size < sizeof image &&
          matches_object(&object, image, size));
  int status = start(path, NULL, 0, got);
  REQUIRE(WIFEXITED(status) && WEXITSTATUS(status) == !ok &&
          !strcmp(got, want));
  size_t headers = 64 + (size_t)56 * image[56];
  for (size_t at = 0; at < size; at++) {
    unsigned char was = image[at];
    /* Beyond the headers the system reads nothing but the code. */
    bool all = every && at < headers;
    for (unsigned k = 0; k < (all ? 256u : at < headers ? 10u : 1u); k++) {
      image[at] = (unsigned char)(all     ? k
                                  : k < 8 ? was ^ 1u << k
                                  : k < 9 ? 0u
                                          : 255u);
      if (image[at] == was)
        continue;
      tried++;
      if (!matches_object(&object, image, size))
        continue;
      images++;
      if (start(path, image, size, got) != status || strcmp(got, want)) {
        fprintf(stderr, "byte %zu: %02x to %02x\n", at, was, image[at]);
        REQUIRE(false && "an accepted file does not run as it must");
      }
    }
    image[at] = was;
  }
  unlink(file);
  unlink(path);
  free_object(&object);
}
/* mutant CLI DIR [PART]: only `files`, the linked files, `types`, the code of
   operations, or `owners`, the code that holds storage.
   mutant CLI DIR TIMES SEED: TIMES as many random changes, and every value of
   every byte of the headers. */
int main(int argc, char **argv) {
  if (argc < 3 || argc > 5)
    return 2;
  const char *part = argc == 4 ? argv[3] : NULL;
  bool with_files = !part || !strcmp(part, "files"),
       with_types = !part || !strcmp(part, "types"),
       with_owners = !part || !strcmp(part, "owners");
  if (!with_files && !with_types && !with_owners)
    return 2;
  unsigned times = argc == 5 ? (unsigned)strtoul(argv[3], NULL, 10) : 1;
  seed = argc == 5 ? strtoull(argv[4], NULL, 10) | 1 : seed;
  static const char *const files[] = {
      "fn f(a:u64,b:u64)->u64{a/b}fn main()->u64{f(1234567,11)}",
      "fn f(a:u64,b:u64)->u64{a/b}fn main()->u64{f(1234567,0)}",
      ("fn main()->u64{let mut a=own(200) a[7]=5 region{let b=alloc(u8,3) "
       "a[len(b)]=2} a[3]+a[7]}"),
      "fn main()->u64{let a=own(200) let b=own(u8,1) a[len(a)]}"};
  for (unsigned k = 0; with_files && k < sizeof files / sizeof *files; k++)
    linked(argv[1], argv[2], files[k], argc == 5);
  for (unsigned t = 0; with_types && t < TYPES_OF; t++) {
    operations(t);
    code(2000 * times);
  }
  if (with_types) {
    length = say(0, "%s", bodies);
    code(20000 * times);
  }
  holds = run_guarded = true;
  for (unsigned k = 0; with_owners && k < HOLDING; k++) {
    length = say(0, "%.*s", (int)(strstr(holding[k], "fn main") - holding[k]),
                 holding[k]);
    code(4000 * times);
  }
  printf("changes tried: %lu, code accepted and run: %lu, files accepted and "
         "run: %lu\n",
         tried, accepted, images);
  return 0;
}
