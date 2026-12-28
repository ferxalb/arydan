#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#include "develop.h"
#include "build.h"
#include "cache.h"
#include "command.h"
#include "format.h"
#include "human.h"
#include "project.h"
#include "start.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
/* What the options of these commands say. */
typedef struct {
  const char *file; /* or NULL for the project */
  bool release, wasm, web, check, json, files, net;
  unsigned edition; /* 0 none, 1 Classic, 2 the 2026 edition */
  unsigned seconds; /* for one test */
  char **arguments; /* of the program */
  int count;
} Options;
typedef struct {
  Options how;
  bool project; /* `about` holds */
  Project about;
  const char *path; /* of the entry */
  Loaded *sources;
} Work;
static const char help[] =
    "ery, the compiler and tools of Erydan\n"
    "\n"
    "Projects\n"
    "  ery new NAME [--web]     a new directory with a project in it\n"
    "  ery init [--web]         a project in this directory\n"
    "  ery run [-- WORDS]       build what changed and run it\n"
    "  ery check                find errors without a build\n"
    "  ery build                a program in build/debug\n"
    "  ery build --release      optimized, in build/release\n"
    "  ery build --wasm         a WebAssembly module, in build/wasm\n"
    "  ery test [FILE]          the tests in tests/*_test.ery\n"
    "  ery fmt [FILE]           lay out the sources, or --check them\n"
    "  ery clean                remove what was built\n"
    "\n"
    "Files\n"
    "  ery run FILE [-- WORDS]  with --allow-files or --allow-net if it needs\n"
    "  ery check FILE\n"
    "\n"
    "About\n"
    "  ery doctor               what this host has and lacks\n"
    "  ery targets              what can be built here\n"
    "  ery version\n"
    "  ery help\n"
    "\n"
    "Options\n"
    "  --edition 2026|classic   for a file that does not show it\n"
    "  --diagnostics json       errors for tools instead of people\n"
    "  --timeout SECONDS        for one test, 10 if not given\n"
    "\n"
    "The commands with --json and --backend are the protocol for tools. They "
    "are in\ndocs/cli.md.\n";
static int refuse(const Options *how, Error e, const char *path) {
  explain(e, path, NULL, 0, how->json);
  return exit_status(e.code);
}
static bool number_of(const char *s, unsigned *out) {
  *out = 0;
  for (; *s >= '0' && *s <= '9' && *out < 100000; s++)
    *out = *out * 10 + (unsigned)(*s - '0');
  return !*s && *out > 0 && *out <= 3600;
}
/* False for a word that no command has. */
static bool options(int argc, char **argv, Options *o) {
  *o = (Options){.seconds = 10};
  for (int k = 2; k < argc; k++) {
    const char *w = argv[k], *next = k + 1 < argc ? argv[k + 1] : "";
    if (!strcmp(w, "--")) {
      o->arguments = argv + k + 1;
      o->count = argc - k - 1;
      return true;
    }
    if (!strcmp(w, "--release"))
      o->release = true;
    else if (!strcmp(w, "--wasm"))
      o->wasm = true;
    else if (!strcmp(w, "--web"))
      o->web = true;
    else if (!strcmp(w, "--check"))
      o->check = true;
    else if (!strcmp(w, "--allow-files"))
      o->files = true;
    else if (!strcmp(w, "--allow-net"))
      o->net = true;
    else if (!strcmp(w, "--diagnostics") && !strcmp(next, "json"))
      o->json = true, k++;
    else if (!strcmp(w, "--edition") && !strcmp(next, "classic"))
      o->edition = 1, k++;
    else if (!strcmp(w, "--edition") && !strcmp(next, "2026"))
      o->edition = 2, k++;
    else if (!strcmp(w, "--timeout") && number_of(next, &o->seconds))
      k++;
    else if (*w == '-' || !*w || o->file)
      return false;
    else
      o->file = w;
  }
  return true;
}
/* Prints an error at its place in the sources that were loaded. */
static int wrong(const Work *w, Error e) {
  const Loaded *l = w->sources;
  char path[PATH_ROOM + 300];
  const unsigned k = e.source;
  if (k >= l->count) {
    explain(e, k < l->count + STANDARD_MODULES ? l->source[k].name : NULL, NULL,
            0, w->how.json);
    return exit_status(e.code);
  }
  if (!k)
    snprintf(path, sizeof path, "%s", w->path);
  else if (l->aside[k])
    snprintf(path, sizeof path, "%s/%s.ery", l->beside, l->source[k].name);
  else {
    const char *slash = strrchr(w->path, '/');
    snprintf(path, sizeof path, "%.*s%s.ery",
             slash ? (int)(slash - w->path + 1) : 0, w->path,
             l->source[k].name);
  }
  /* These say something of the whole program. */
  const bool placed = e.code != 16 && e.code != 17 && e.code != 20 &&
                      e.code < 500 && l->source[k].text;
  explain(e, path, placed ? l->source[k].text : NULL,
          placed ? l->source[k].bytes : 0, w->how.json);
  return exit_status(e.code);
}
static void drop_sources(Work *w) {
  if (w->sources)
    unload(w->sources);
  free(w->sources);
  w->sources = NULL;
}
/* Reads the sources of w->path and compiles them. */
static Program *compiled(Work *w, const char *beside, unsigned test, Error *e) {
  drop_sources(w);
  Loaded *l = w->sources = calloc(1, sizeof *l);
  *e = (Error){4, {0, 0}, "allocation failed", 0};
  if (!l)
    return NULL;
  l->beside = beside;
  l->choose = w->how.edition == 1   ? ALL_CLASSIC
              : w->how.edition == 2 ? ALL_2026
              : !w->project         ? BY_CONTENT
              : w->about.edition == EDITION_2026 ? ALL_2026
                                                 : ALL_CLASSIC;
  if (w->project) {
    l->classic = (const char(*)[64])w->about.classic;
    l->nclassic = w->about.nclassic;
  }
  if (!load_program(l, w->path, e))
    return NULL;
  for (unsigned k = 0; k < STANDARD_MODULES; k++)
    l->source[l->count + k] = *standard_source(k);
  return compile_as(l->source, l->count, &(Dialect){l->edition, test}, e);
}
/* The project that this directory is in, for a command without a file. */
static bool enter(Work *w, int *status) {
  unsigned char *text;
  size_t bytes;
  Error e;
  w->project = open_project(&w->about, &text, &bytes, &e);
  if (!w->project) {
    const bool placed = text && e.at.end;
    explain(e, text ? "ery.toml" : NULL, placed ? text : NULL,
            placed ? bytes : 0, w->how.json);
    *status = exit_status(e.code);
  }
  free(text);
  w->path = w->about.entry;
  return w->project;
}
static Plan plan_of(const Work *w) {
  return (Plan){.wasm = w->how.wasm || (w->project && w->about.wasm &&
                                        !w->how.release),
                .release = w->how.release,
                .files = w->how.files || (w->project && w->about.files),
                .net = w->how.net || (w->project && w->about.net)};
}
static int check(Work *w) {
  Error e;
  Program *p = compiled(w, NULL, 0, &e);
  /* A file with tests and without a main is checked by way of its tests. */
  Span name;
  for (unsigned k = 1; (p || e.code == 201) &&
                       w->sources->edition[0] == EDITION_2026 &&
                       find_test(w->sources->source[0].text,
                                 w->sources->source[0].bytes, k, &name);
       k++) {
    release(p);
    p = compiled(w, NULL, k, &e);
  }
  if (!p)
    return wrong(w, e);
  release(p);
  if (w->how.json)
    puts("{\"kind\":\"check\",\"ok\":true,\"version\":1}");
  else
    printf("ok: %s\n", w->path);
  return 0;
}
/* A file by itself has no directory for what is built, so its program is in a
   private one until it has started. */
static int run_file(Work *w, const Program *p, const Plan *plan) {
  char directory[] = P_tmpdir "/ery-XXXXXX", program[64];
  Error e = {501, {0, 0}, "native build failed or destination exists", 0};
  if (!mkdtemp(directory))
    return wrong(w, e);
  snprintf(program, sizeof program, "%s/program", directory);
  if (!make_program(p, plan, w->sources->source, program, &e)) {
    rmdir(directory);
    return wrong(w, e);
  }
  return run_program(program, w->how.arguments, w->how.count, directory);
}
static int run(Work *w) {
  Error e;
  Program *p = compiled(w, NULL, 0, &e);
  if (!p)
    return wrong(w, e);
  Plan plan = plan_of(w);
  plan.wasm = false;
  int status;
  if (!w->project)
    status = run_file(w, p, &plan);
  else {
    char program[4096];
    bool reused;
    status = cached_program(p, &plan, w->sources, program, &reused, &e)
                 ? run_program(program, w->how.arguments, w->how.count, NULL)
                 : wrong(w, e);
  }
  release(p);
  return status;
}
static int build(Work *w) {
  Error e;
  Program *p = compiled(w, NULL, 0, &e);
  if (!p)
    return wrong(w, e);
  const Plan plan = plan_of(w);
  char cached[4096], out[4096], name[80];
  bool reused;
  snprintf(name, sizeof name, "%s%s", w->about.name, plan.wasm ? ".wasm" : "");
  const bool done =
      cached_program(p, &plan, w->sources, cached, &reused, &e) &&
      (deliver(cached, plan.wasm ? "wasm" : plan.release ? "release" : "debug",
               name, out) ||
       (e = (Error){20, {0, 0}, "the directory build cannot be used", 0},
        false));
  release(p);
  if (!done)
    return wrong(w, e);
  printf("%s: %s\n", reused ? "unchanged" : "built", out);
  return 0;
}
/* The names in a directory that end with `end`, in the order of their bytes. */
static int by_bytes(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}
static char **names_in(const char *directory, const char *end, size_t *n) {
  char **names = NULL;
  *n = 0;
  DIR *d = opendir(directory);
  struct dirent *entry;
  while (d && (entry = readdir(d)) != NULL) {
    const size_t length = strlen(entry->d_name), tail = strlen(end);
    if (entry->d_name[0] == '.' || length <= tail ||
        strcmp(entry->d_name + length - tail, end) != 0)
      continue;
    char **more = realloc(names, (*n + 1) * sizeof *names);
    const size_t room = strlen(directory) + length + 2;
    char *path = malloc(room);
    if (more)
      names = more;
    if (!more || !path) {
      free(path);
      break;
    }
    snprintf(path, room, "%s/%s", directory, entry->d_name);
    names[(*n)++] = path;
  }
  if (d)
    closedir(d);
  if (names)
    qsort(names, *n, sizeof *names, by_bytes);
  return names;
}
static void drop_names(char **names, size_t n) {
  for (size_t k = 0; k < n; k++)
    free(names[k]);
  free(names);
}
/* Where assertion `k` of the test after `from` is, by its word at the start of
   a line. */
static Span assertion_at(const Source *s, unsigned from, unsigned k) {
  for (size_t a = from; a < s->bytes; a++) {
    if (s->text[a] != '\n')
      continue;
    size_t b = a + 1;
    while (b < s->bytes && (s->text[b] == ' ' || s->text[b] == '\t'))
      b++;
    if (s->bytes - b > 7 && !memcmp(s->text + b, "assert ", 7) && !--k) {
      size_t c = b;
      while (c < s->bytes && s->text[c] != '\n')
        c++;
      return (Span){(unsigned)b, (unsigned)c};
    }
  }
  return (Span){from, from};
}
static int test_one(Work *w, unsigned k, Span name, unsigned *failed) {
  const Source *s = &w->sources->source[0];
  char program[4096], output[8192];
  bool reused;
  Error e;
  const char *beside = w->project ? "src" : NULL;
  Program *p = compiled(w, beside, k, &e);
  if (!p)
    return wrong(w, e);
  Plan plan = plan_of(w);
  plan.wasm = false;
  plan.test = k;
  const bool made = cached_program(p, &plan, w->sources, program, &reused, &e);
  release(p);
  if (!made)
    return wrong(w, e);
  s = &w->sources->source[0];
  size_t n;
  int status = 0;
  const Ran ran = run_limited(program, w->how.seconds * 1000, output,
                              sizeof output - 1, &n, &status);
  const char *title = (const char *)s->text + name.start;
  const int width = (int)(name.end - name.start);
  if (ran == RAN && !status) {
    printf("ok    %s %.*s\n", w->path, width, title);
    return 0;
  }
  ++*failed;
  printf("FAIL  %s %.*s\n", w->path, width, title);
  fflush(stdout);
  if (ran == RAN && status <= ASSERTIONS)
    explain((Error){21, assertion_at(s, name.end, (unsigned)status),
                    "assertion does not hold", 0},
            w->path, s->text, s->bytes, w->how.json);
  else
    explain((Error){22,
                    name,
                    ran == RAN_OUT_OF_TIME ? "test took too long"
                    : ran == RAN_NOT       ? "test cannot be started"
                    : status == 121        ? "test ended with a trap"
                                           : "test ended early",
                    0},
            w->path, s->text, s->bytes, w->how.json);
  if (n && !w->how.json) {
    fputs("  output:\n", stderr);
    fwrite(output, 1, n, stderr);
    if (output[n - 1] != '\n')
      fputc('\n', stderr);
  }
  return 0;
}
static int test(Work *w) {
  char **files = NULL;
  size_t n = 0;
  if (!w->how.file)
    files = names_in("tests", "_test.ery", &n);
  const char *one = w->how.file;
  const size_t all = one ? 1 : n;
  unsigned count = 0, failed = 0;
  int status = 0;
  if (!all)
    puts("no tests: tests/*_test.ery is empty");
  for (size_t f = 0; f < all && !status; f++) {
    w->path = one ? one : files[f];
    Error e;
    /* Read once for the names of its tests. */
    drop_sources(w);
    w->sources = calloc(1, sizeof *w->sources);
    if (!w->sources ||
        ((w->sources->choose = ALL_2026), w->sources->beside = "src",
         !load_program(w->sources, w->path, &e))) {
      status = w->sources ? wrong(w, e) : 1;
      break;
    }
    unsigned char *text = malloc(w->sources->source[0].bytes + 1);
    const size_t bytes = w->sources->source[0].bytes;
    if (!text) {
      status = 1;
      break;
    }
    memcpy(text, w->sources->source[0].text, bytes);
    Span name;
    for (unsigned k = 1; !status && find_test(text, bytes, k, &name); k++) {
      count++;
      status = test_one(w, k, name, &failed);
    }
    free(text);
  }
  if (!status)
    printf("%u passed, %u failed\n", count - failed, failed);
  drop_names(files, n);
  return status ? status : failed ? 1 : 0;
}
static int format_one(Work *w, const char *path, const char *beside,
                      unsigned *changed) {
  Error e;
  w->path = path;
  Program *p = compiled(w, beside, 0, &e);
  /* A module has no main, and is only laid out if nothing else is wrong. */
  if (!p && e.code != 201)
    return wrong(w, e);
  if (p)
    release(p);
  const Layout l =
      format_file(path, (Edition)w->sources->edition[0], w->how.check);
  if (l == NOT_FORMATTED)
    return refuse(&w->how,
                  (Error){23, {0, 0}, "file was left as it is", 0}, path);
  if (l == CHANGED) {
    ++*changed;
    printf("%s %s\n", w->how.check ? "differs:" : "formatted:", path);
  }
  return 0;
}
/* The same for a file of a project, whose module has the edition that the
   manifest gives it. */
static int format_ours(Work *w, const char *path, unsigned *changed) {
  const char *slash = strrchr(path, '/');
  const char *name = slash ? slash + 1 : path;
  const size_t length = strlen(name) < 4 ? 0 : strlen(name) - 4;
  const unsigned given = w->how.edition;
  for (unsigned c = 0;
       w->project && strcmp(path, w->about.entry) && c < w->about.nclassic; c++)
    if (strlen(w->about.classic[c]) == length &&
        !memcmp(w->about.classic[c], name, length))
      w->how.edition = 1;
  const bool test_ = w->project && !strncmp(path, "tests/", 6);
  const int status = format_one(w, path, test_ ? "src" : NULL, changed);
  w->how.edition = given;
  return status;
}
static int format(Work *w) {
  static const char *const directories[] = {"src", "tests"};
  unsigned changed = 0;
  int status = 0;
  if (w->how.file)
    status = format_ours(w, w->how.file, &changed);
  for (unsigned d = 0; !w->how.file && d < 2; d++) {
    size_t n;
    char **files = names_in(directories[d], ".ery", &n);
    for (size_t k = 0; k < n; k++) {
      const int one = format_ours(w, files[k], &changed);
      if (one)
        status = one;
    }
    drop_names(files, n);
  }
  return status ? status : w->how.check && changed ? 1 : 0;
}
static int create(const Options *o, bool here) {
  char name[65], path[PATH_ROOM];
  if (here) {
    const char *slash = getcwd(path, sizeof path) ? strrchr(path, '/') : NULL;
    if (!slash || !project_name(slash + 1, name))
      snprintf(name, sizeof name, "program");
    if (!access("ery.toml", F_OK))
      return refuse(o, (Error){19, {0, 0}, "the project exists", 0},
                    "ery.toml");
  } else {
    if (!project_name(o->file, name) || strcmp(name, o->file) != 0)
      return refuse(o,
                    (Error){12,
                            {0, 0},
                            "a project name has lower case letters, digits, "
                            "- and _",
                            0},
                    NULL);
    if (mkdir(name, 0777))
      return refuse(o,
                    (Error){19,
                            {0, 0},
                            errno == EEXIST ? "the directory exists"
                                            : "the directory cannot be made",
                            0},
                    name);
    if (chdir(name))
      return refuse(o, (Error){19, {0, 0}, "the directory cannot be used", 0},
                    name);
  }
  if (!write_project(name, o->web))
    return refuse(o, (Error){19, {0, 0}, "a file cannot be written", 0}, name);
  printf("created %s\n%s%s%s  ery run\n", name, here ? "" : "  cd ",
         here ? "" : name, here ? "" : "\n");
  return 0;
}
static bool native_here(void) {
#if defined(HOST_LD) || defined(HOST_MACOS_TOOLCHAIN)
  return true;
#else
  return false;
#endif
}
static int targets(void) {
#ifdef HOST_TARGET
  printf("%-15s native programs and libraries, here\n", HOST_TARGET);
#endif
  puts("host            programs through the C compiler (--release)\n"
       "wasm32-core     WebAssembly modules (--wasm)");
  static const char *const names[] = {"x86_64-linux", "x86_64-macos",
                                      "aarch64-macos"};
  for (unsigned k = 0; k < 3; k++) {
#ifdef HOST_TARGET
    if (!strcmp(names[k], HOST_TARGET))
      continue;
#endif
    if (find_target(names[k]))
      printf("%-15s objects and libraries for another host\n", names[k]);
  }
  return 0;
}
static int doctor(void) {
  char runtime[4096], out[] = P_tmpdir "/ery-XXXXXX", program[64];
  static const unsigned char trial[] = "fn main() { 0 }";
  const bool cc = !access(HOST_CC, X_OK);
  bool links = false, compiles = false;
  Error e;
  Program *p = compile(trial, sizeof trial - 1, &e);
  if (p && mkdtemp(out)) {
    snprintf(program, sizeof program, "%s/program", out);
    links = native_here() && make_program(p, &(Plan){0}, NULL, program, &e);
    unlink(program);
    compiles = make_program(p, &(Plan){.release = true}, NULL, program, &e);
    unlink(program);
    rmdir(out);
  }
  release(p);
  printf("compiler         erydan 0.17.0\n"
         "native programs  %s\n"
         "C compiler       %s\n"
         "network runtime  %s\n"
         "WebAssembly      works\n",
         links           ? "work"
         : native_here() ? "the system linker does not work"
                         : "not on this host, C is used",
         compiles ? "works"
         : cc     ? "does not work"
                  : "missing, so --release cannot build",
         !native_here() || netx_runtime(runtime) ? "found" : "missing");
  return links || compiles ? 0 : 1;
}
/* Whether each option means something to the command. */
static bool sensible(const char *c, const Options *o) {
  const bool runs = !strcmp(c, "run"), builds = !strcmp(c, "build"),
             tests = !strcmp(c, "test"), formats = !strcmp(c, "fmt"),
             checks = !strcmp(c, "check"), makes = !strcmp(c, "new"),
             begins = !strcmp(c, "init");
  if (makes)
    return o->file && !o->release && !o->wasm && !o->check && !o->count;
  if (o->web && !begins)
    return false;
  return (!o->file || runs || tests || formats || checks) &&
         (!o->release || builds || runs) && (!o->wasm || builds) &&
         !(o->release && o->wasm) && (!o->check || formats) &&
         (!o->arguments || runs) && (!(o->files || o->net) || runs || tests);
}
/* A file that shows by itself that it is Classic. The protocol has its own way
   to run one, and answers any other with E012. */
static bool shows_classic(const char *path) {
  static unsigned char s[BYTES];
  const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  size_t n = 0;
  ssize_t got = -1;
  if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode))
    while (n < sizeof s && (got = read(fd, s + n, sizeof s - n)) > 0)
      n += (size_t)got;
  if (fd >= 0)
    close(fd);
  return got >= 0 && detect_edition(s, n) == EDITION_CLASSIC;
}
bool develop(int argc, char **argv, int *status) {
  static const char *const commands[] = {
      "new",   "init",   "run",     "check",   "build", "test",
      "fmt",   "clean",  "doctor",  "targets", "help",  "version",
      "--help"};
  if (argc < 2)
    return false;
  const char *c = argv[1];
  size_t k = 0;
  while (k < sizeof commands / sizeof *commands && strcmp(c, commands[k]) != 0)
    k++;
  /* The protocol has its own form of these, which begins with a file. */
  Work w = {0};
  if (k == sizeof commands / sizeof *commands || !options(argc, argv, &w.how) ||
      !sensible(c, &w.how) ||
      (!strcmp(c, "run") && w.how.file && !w.how.edition &&
       shows_classic(w.how.file)))
    return false;
  w.path = w.how.file;
  *status = 0;
  if (!strcmp(c, "help") || !strcmp(c, "--help"))
    fputs(help, stdout);
  else if (!strcmp(c, "version"))
    puts("erydan 0.17.0");
  else if (!strcmp(c, "targets"))
    *status = targets();
  else if (!strcmp(c, "doctor"))
    *status = doctor();
  else if (!strcmp(c, "new") || !strcmp(c, "init"))
    *status = create(&w.how, c[0] == 'i');
  else if ((w.how.file && ((strcmp(c, "test") && strcmp(c, "fmt")) ||
                           access("ery.toml", F_OK))) ||
           enter(&w, status)) {
    if (!strcmp(c, "clean")) {
      if (!clean_build())
        *status = refuse(&w.how,
                         (Error){20, {0, 0}, "build is not of this project", 0},
                         "build");
    } else
      *status = !strcmp(c, "run")     ? run(&w)
                : !strcmp(c, "check") ? check(&w)
                : !strcmp(c, "build") ? build(&w)
                : !strcmp(c, "test")  ? test(&w)
                                      : format(&w);
  }
  drop_sources(&w);
  return true;
}
