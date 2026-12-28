#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include "project.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "manifest_part.h"
#include "part.h"
#define ASK(result, name, ...) ran(ery_manifest_##name(__VA_ARGS__, &(result)))
#else
#include "manifest_part.c"
#define ASK(result, name, ...) (result) = erydan_manifest_##name(__VA_ARGS__)
#endif
enum { MANIFEST_BYTES = 16384 };
/* The cells of `to` in the part. A text has two, its start and its end. */
enum {
  WRONG,
  NAME = 4,
  VERSION = 6,
  EDITION = 8,
  ENTRY = 10,
  TARGET = 12,
  NETWORK = 14,
  FILES = 15,
  MODULE_COUNT = 17,
  MODULE = 18,
  CELLS = MODULE + 2 * CLASSIC_MODULES
};
static void text_of(const unsigned char *text, const uint32_t *cell, char *out,
                    size_t room) {
  size_t n = cell[1] - cell[0];
  if (n >= room)
    n = room - 1;
  memcpy(out, text + cell[0], n);
  out[n] = 0;
}
bool open_project(Project *p, unsigned char **text, size_t *bytes, Error *e) {
  *e = (Error){18, {0, 0}, "no ery.toml here or above", 0};
  *text = NULL;
  *bytes = 0;
  *p = (Project){.edition = EDITION_2026};
  int fd;
  while ((fd = open("ery.toml", O_RDONLY | O_NOFOLLOW | O_NONBLOCK |
                                    O_CLOEXEC)) < 0) {
    struct stat here, above;
    if (errno != ENOENT || stat(".", &here) || stat("..", &above) ||
        (here.st_dev == above.st_dev && here.st_ino == above.st_ino) ||
        chdir(".."))
      return false;
  }
  struct stat st;
  unsigned char *all = malloc(MANIFEST_BYTES + 1);
  size_t n = 0;
  ssize_t got = -1;
  if (all && !fstat(fd, &st) && S_ISREG(st.st_mode))
    while (n <= MANIFEST_BYTES &&
           (got = read(fd, all + n, MANIFEST_BYTES + 1 - n)) > 0)
      n += (size_t)got;
  close(fd);
  *e = (Error){18, {0, 0}, "ery.toml cannot be read", 0};
  if (got < 0 || n > MANIFEST_BYTES) {
    free(all);
    return false;
  }
  *text = all;
  *bytes = n;
  uint32_t cell[CELLS] = {0};
  uint64_t fine = 0;
  ASK(fine, read, all, n, cell, CELLS);
  if (!fine) {
    *e = (Error){18,
                 {cell[WRONG], cell[WRONG + 1]},
                 cell[WRONG + 1] ? "ery.toml does not allow this"
                                 : "ery.toml needs a name, edition and entry",
                 0};
    return false;
  }
  char word[16];
  text_of(all, cell + NAME, p->name, sizeof p->name);
  text_of(all, cell + VERSION, p->version, sizeof p->version);
  text_of(all, cell + ENTRY, p->entry, sizeof p->entry);
  text_of(all, cell + EDITION, word, sizeof word);
  p->edition = strcmp(word, "classic") ? EDITION_2026 : EDITION_CLASSIC;
  text_of(all, cell + TARGET, word, sizeof word);
  p->wasm = !strcmp(word, "wasm");
  p->net = cell[NETWORK] == 2;
  p->files = cell[FILES] == 2;
  p->nclassic = cell[MODULE_COUNT];
  for (unsigned k = 0; k < p->nclassic; k++)
    text_of(all, cell + MODULE + 2 * k, p->classic[k], sizeof p->classic[k]);
  return true;
}
bool project_name(const char *from, char out[65]) {
  size_t n = 0;
  for (; *from; from++) {
    char c = *from;
    if (c >= 'A' && c <= 'Z')
      c = (char)(c - 'A' + 'a');
    const bool letter = c >= 'a' && c <= 'z';
    if (n == 64 || (!letter && (!n || !((c >= '0' && c <= '9') || c == '-' ||
                                        c == '_'))))
      return false;
    out[n++] = c;
  }
  out[n] = 0;
  return n > 0;
}
static const char cli_main[] =
    "use greeting\n"
    "\n"
    "def main()\n"
    "    values = [10, 20, 30]\n"
    "    total = 0\n"
    "\n"
    "    for value in values\n"
    "        total += value\n"
    "    end\n"
    "\n"
    "    print(greeting.hello(\"Erydan\"))\n"
    "    print(\"Total: {total}\")\n"
    "end\n";
static const char cli_module[] = "pub def hello(name: Text)\n"
                                 "    \"Hello, {name}!\"\n"
                                 "end\n";
static const char cli_test[] = "use greeting\n"
                               "\n"
                               "test \"greets by name\"\n"
                               "    assert greeting.hello(\"you\") == "
                               "\"Hello, you!\"\n"
                               "end\n";
static const char web_main[] = "use web\n"
                               "use routes\n"
                               "\n"
                               "def main()\n"
                               "    app = web.server()\n"
                               "    app.get(\"/\", routes.home)\n"
                               "    app.get(\"/health\", routes.health)\n"
                               "    app.get(\"/hello/:name\", routes.hello)\n"
                               "    app.listen(8080)\n"
                               "end\n";
static const char web_module[] = "use web\n"
                                 "\n"
                                 "pub def home(req: web.Request)\n"
                                 "    web.text(\"Hello, Erydan!\")\n"
                                 "end\n"
                                 "\n"
                                 "pub def health(req: web.Request)\n"
                                 "    web.json(status: \"ok\")\n"
                                 "end\n"
                                 "\n"
                                 "pub def hello(req: web.Request)\n"
                                 "    name = req.param(\"name\")\n"
                                 "    web.json(hello: name)\n"
                                 "end\n";
static const char web_test[] =
    "use web\n"
    "use routes\n"
    "\n"
    "test \"health is ok\"\n"
    "    res = routes.health(web.request(\"GET\", \"/health\", \"\"))\n"
    "    assert res.code == 200\n"
    "    assert res.content() == \"\\{\\\"status\\\":\\\"ok\\\"\\}\"\n"
    "end\n"
    "\n"
    "test \"a name comes from the route\"\n"
    "    req = web.request_for(\"/hello/:name\", \"GET\", \"/hello/Ada\", "
    "\"\")\n"
    "    res = routes.hello(move(req))\n"
    "    assert res.content() == \"\\{\\\"hello\\\":\\\"Ada\\\"\\}\"\n"
    "end\n";
static const char ignored[] = "/build/\n";
/* A new file from the parts, or true if there is one already. */
static bool write_new(const char *path, const char *const *part) {
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                0666);
  if (fd < 0)
    return errno == EEXIST;
  bool ok = true;
  for (; ok && *part; part++) {
    size_t n = strlen(*part), done = 0;
    while (ok && done < n) {
      ssize_t put = write(fd, *part + done, n - done);
      if (put > 0)
        done += (size_t)put;
      else
        ok = put < 0 && errno == EINTR;
    }
  }
  return !close(fd) && ok;
}
static bool directory(const char *path) {
  struct stat st;
  return !mkdir(path, 0777) ||
         (errno == EEXIST && !lstat(path, &st) && S_ISDIR(st.st_mode));
}
bool write_project(const char *name, bool web) {
  const char *const manifest[] = {"name = \"",
                                  name,
                                  "\"\n"
                                  "version = \"0.1.0\"\n"
                                  "edition = \"2026\"\n"
                                  "entry = \"src/main.ery\"\n"
                                  "target = \"native\"\n"
                                  "\n"
                                  "[permissions]\n"
                                  "network = ",
                                  web ? "true\n" : "false\n",
                                  "files = false\n",
                                  NULL};
  const char *const readme[] = {
      "# ",
      name,
      "\n\n```sh\nery run            # build what changed and run it\n"
      "ery test           # the tests in tests/\n"
      "ery fmt            # one layout for all sources\n"
      "ery build --release\n```\n",
      web ? "\nThe server listens on port 8080 of this host alone and ends on "
            "Ctrl-C. Use\n`web.public_server()` to listen on every interface.\n"
          : "",
      NULL};
  return directory("src") && directory("tests") &&
         write_new("src/main.ery",
                   (const char *[]){web ? web_main : cli_main, NULL}) &&
         write_new(web ? "src/routes.ery" : "src/greeting.ery",
                   (const char *[]){web ? web_module : cli_module, NULL}) &&
         write_new("tests/main_test.ery",
                   (const char *[]){web ? web_test : cli_test, NULL}) &&
         write_new("README.md", readme) &&
         write_new(".gitignore", (const char *[]){ignored, NULL}) &&
         write_new("ery.toml", manifest);
}
