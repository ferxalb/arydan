#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _DEFAULT_SOURCE /* flock */
#endif
#define _POSIX_C_SOURCE 200809L
#include "update.h"
#include "build.h"
#include "command.h"
#include "human.h"
#include "identity.h"
#include "minisign.h"
#include "release.h"
#include "sha256.h"
#include "start.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
enum {
  KEYS = 4,
  SIGNATURE_MOST = 2048,
  PATH = 4096,
  SMALL_MS = 60 * 1000,
  ARCHIVE_MS = 30 * 60 * 1000,
  STEP_MS = 5 * 60 * 1000 /* to unpack, to install */
};
static const char index_name[] = "erydan-release.txt";
typedef struct {
  bool check, json, back;
  const char *version, *from; /* or NULL */
} Asked;
typedef struct {
  Asked how;
  PublicKey keys[KEYS];
  size_t nkeys;
  char signer[17];
  char prefix[PATH]; /* of the installation, or empty */
  Release release;
  const Archive *archive;
} Update;
/* Prints why it ends here, and gives the exit status. */
static int stop(const Update *u, unsigned code, const char *message) {
  explain((Error){code, {0, 0}, message, 0}, NULL, NULL, 0, u->how.json);
  return exit_status(code);
}
static void say(const Update *u, const char *what, const char *more) {
  if (u->how.json)
    return;
  printf("%-10s %s\n", what, more);
  fflush(stdout); /* the next step can take a while */
}
static bool options(int argc, char **argv, Asked *o) {
  *o = (Asked){0};
  for (int k = 2; k < argc; k++) {
    const char *w = argv[k], *next = k + 1 < argc ? argv[k + 1] : "";
    uint64_t v;
    if (!strcmp(w, "--check") && !o->check)
      o->check = true;
    else if (!strcmp(w, "--json") && !o->json)
      o->json = true;
    else if (!strcmp(w, "--allow-downgrade") && !o->back)
      o->back = true;
    else if (!strcmp(w, "--version") && !o->version &&
             read_version(next, strlen(next), &v))
      o->version = next, k++;
    else if (!strcmp(w, "--from") && !o->from && *next && *next != '-')
      o->from = next, k++;
    else
      return false;
  }
  return !o->back || o->version;
}
/* The keys of this build. One that cannot be read counts for none of them. */
static size_t read_keys(PublicKey keys[KEYS]) {
  size_t n = 0;
  for (const char *s = release_keys; *s; n++) {
    const char *end = strchr(s, ' ');
    if (!end || n == KEYS || !read_public_key(s, (size_t)(end - s), &keys[n]))
      return 0;
    s = end + 1;
  }
  return n;
}
/* The directory that install.sh put this compiler in. */
static bool find_installation(char prefix[PATH]) {
  static const char file[] = "/bin/erydan", mark[] = "erydan-install-v1\n";
  char path[PATH + 64], first[sizeof mark] = {0};
  const size_t tail = sizeof file - 1;
  *prefix = 0;
  if (!own_path(path))
    return false;
  const size_t n = strlen(path);
  if (n <= tail || strcmp(path + n - tail, file) != 0)
    return false;
  path[n - tail] = 0;
  strcpy(prefix, path);
  snprintf(path, sizeof path, "%s/share/erydan/.installed-manifest", prefix);
  const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  const bool ours = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) &&
                    read(fd, first, sizeof mark - 1) == sizeof mark - 1 &&
                    !strcmp(first, mark);
  if (fd >= 0)
    close(fd);
  if (!ours)
    *prefix = 0;
  return ours;
}
/* At most `most` bytes of a file that is named by hand. */
static bool read_given(const char *directory, const char *name, uint8_t *out,
                       size_t most, size_t *n) {
  char path[PATH];
  const int length = snprintf(path, sizeof path, "%s/%s", directory, name);
  *n = 0;
  if (length < 0 || length >= PATH)
    return false;
  const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  bool fine = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) &&
              st.st_size >= 0 && (uintmax_t)st.st_size <= most;
  while (fine && *n < (size_t)st.st_size) {
    const ssize_t got = read(fd, out + *n, (size_t)st.st_size - *n);
    if (got < 0 && errno == EINTR)
      continue;
    fine = got > 0;
    *n += fine ? (size_t)got : 0;
  }
  if (fd >= 0)
    close(fd);
  return fine;
}
/* Fetches a file of a release, the newest one if `version` is NULL. What comes
   is not trusted, whoever sent it, and neither is the limit that the program is
   given. */
static const char *fetch(const Update *u, const char *version, const char *name,
                         unsigned milliseconds, uint8_t *out, size_t most,
                         size_t *n) {
  if (u->how.from)
    return read_given(u->how.from, name, out, most, n)
               ? NULL
               : "a file of the release is not in that directory";
  char where[512], limit[24], seconds[24];
  snprintf(where, sizeof where, "%s/%s%s/%s", release_origin,
           version ? "download/v" : "latest/download", version ? version : "",
           name);
  snprintf(limit, sizeof limit, "%zu", most);
  snprintf(seconds, sizeof seconds, "%u", milliseconds / 1000);
  /* The first word keeps the settings of the user out. The two about protocols
     allow https alone, also behind a redirection. Over HTTP/2 some versions end
     with another status than 22 for a file that is not there. */
  char *arguments[] = {(char *)release_fetcher,
                       "--disable",
                       "--http1.1",
                       "--silent",
                       "--show-error",
                       "--fail",
                       "--location",
                       "--max-redirs",
                       "5",
                       "--proto",
                       "=https",
                       "--proto-redir",
                       "=https",
                       "--proto-default",
                       "https",
                       "--tlsv1.2",
                       "--connect-timeout",
                       "20",
                       "--speed-limit",
                       "1",
                       "--speed-time",
                       "30",
                       "--max-filesize",
                       limit,
                       "--max-time",
                       seconds,
                       "--",
                       where,
                       NULL};
  int status = 0;
  const Ran ran = run_job(&(Job){.arguments = arguments,
                                 .milliseconds = milliseconds + 5000,
                                 .output = (char *)out,
                                 .room = most,
                                 .exact = true},
                          n, &status);
  return ran == RAN && !status                 ? NULL
         : ran == RAN_TOO_MUCH || status == 63 ? "the answer is too long"
         : ran == RAN && status == 22          ? "there is no such release"
         : ran == RAN && status == 126         ? "curl cannot be started"
                                       : "the release cannot be fetched";
}
/* Reads the index and holds it to its signature before anything in it means
   something. */
static int read_index(Update *u) {
  uint8_t index[INDEX_MOST], signature[SIGNATURE_MOST];
  char name[sizeof index_name + 8];
  size_t n, m, by = 0;
  const char *wrong =
      fetch(u, u->how.version, index_name, SMALL_MS, index, sizeof index, &n);
  snprintf(name, sizeof name, "%s.minisig", index_name);
  if (!wrong)
    wrong = fetch(u, u->how.version, name, SMALL_MS, signature,
                  sizeof signature, &m);
  if (wrong)
    return stop(u, 25, wrong);
  switch (check_signature(u->keys, u->nkeys, index, n, signature, m, &by)) {
  case SIGNATURE_GOOD:
    break;
  case SIGNATURE_MALFORMED:
    return stop(u, 26, "the signature of the release cannot be read");
  case SIGNATURE_UNKNOWN:
    return stop(u, 26, "the release is signed by an unknown key");
  case SIGNATURE_WRONG:
    return stop(u, 26, "the release is not what was signed");
  }
  name_key(&u->keys[by], u->signer);
  if (!read_release(index, n, &u->release))
    return stop(u, 26, "the index of the release cannot be read");
  if (u->how.version && strcmp(u->how.version, u->release.version) != 0)
    return stop(u, 26, "the index is of another release");
  return 0;
}
static void record(const Update *u, const char *state) {
  if (!u->how.json)
    return;
  putchar('{');
  if (u->archive)
    printf("\"archive\":{\"bytes\":%zu,\"sha256\":\"%s\"},", u->archive->bytes,
           u->archive->sha256);
  printf("\"key\":\"%s\",\"kind\":\"update\",\"ok\":true,\"release\":\"%s\","
         "\"released\":\"%s\",\"running\":\"%s\",\"state\":\"%s\","
         "\"target\":\"%s\",\"version\":1}\n",
         u->signer, u->release.version, u->release.date, erydan_version, state,
         host_name());
}
/* Runs a step of the installation. What it prints is shown only if it fails. */
static bool step(const Update *u, char **arguments, const char *directory) {
  char output[4096];
  size_t n;
  int status = 0;
  const Ran ran = run_job(&(Job){.arguments = arguments,
                                 .directory = directory,
                                 .milliseconds = STEP_MS,
                                 .output = output,
                                 .room = sizeof output},
                          &n, &status);
  if (ran == RAN && !status)
    return true;
  if (!u->how.json)
    fwrite(output, 1, n, stderr);
  return false;
}
/* Whether a compiler runs here and is of this version. */
static bool answers(const char *program, const char *version) {
  char want[64], got[64];
  size_t n;
  int status = 0;
  const int length = snprintf(want, sizeof want, "erydan %s\n", version);
  char *arguments[] = {(char *)program, "--version", NULL};
  return run_job(&(Job){.arguments = arguments,
                        .milliseconds = SMALL_MS,
                        .output = got,
                        .room = sizeof got,
                        .exact = true},
                 &n, &status) == RAN &&
         !status && n == (size_t)length && !memcmp(want, got, n);
}
static bool remove_tree(const Update *u, const char *path) {
  return step(u,
              (char *[]){"/bin/rm", "-rf", "--", (char *)path, NULL}, NULL);
}
static bool save(const char *path, const uint8_t *bytes, size_t n) {
  const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  while (fd >= 0 && n) {
    const ssize_t put = write(fd, bytes, n);
    if (put < 0 && errno == EINTR)
      continue;
    if (put <= 0)
      break;
    bytes += put;
    n -= (size_t)put;
  }
  return fd >= 0 && !close(fd) && !n;
}
/* Unpacks, tries and installs an archive that is what was signed. The directory
   is private, and beside the files that it is going to replace. */
static const char *install(const Update *u, const char *work,
                           const uint8_t *bytes) {
  const char *version = u->release.version;
  char archive[PATH + 64], tree[PATH + 128], path[PATH + 192];
  snprintf(archive, sizeof archive, "%s/release.tar.gz", work);
  snprintf(tree, sizeof tree, "%s/erydan-%s-%s", work, version, host_name());
  if (!save(archive, bytes, u->archive->bytes) ||
      !step(u,
            (char *[]){"/usr/bin/tar", "-xzf", "release.tar.gz",
                       "--no-same-owner", NULL},
            work))
    return "the release cannot be unpacked";
  snprintf(path, sizeof path, "%s/bin/erydan", tree);
  if (!answers(path, version))
    return "the new compiler does not run on this host";
  say(u, "tried", "the new compiler runs on this host");
  snprintf(path, sizeof path, "%s/install.sh", tree);
  if (!step(u,
            (char *[]){"/bin/sh", path, "--prefix", (char *)u->prefix, NULL},
            NULL))
    return "the release cannot be installed";
  snprintf(path, sizeof path, "%s/bin/erydan", u->prefix);
  return answers(path, version) ? NULL : "the installed compiler does not run";
}
static void ignore(int signal_) { (void)signal_; }
/* What is left to do once a release is wanted. */
static int replace(Update *u, uint8_t *bytes) {
  char text[256], digest[65], work[PATH + 32];
  size_t n;
  snprintf(text, sizeof text, "erydan-%s-%s.tar.gz", u->release.version,
           host_name());
  const char *wrong = fetch(u, u->release.version, text, ARCHIVE_MS, bytes,
                            u->archive->bytes, &n);
  if (wrong)
    return stop(u, strcmp(wrong, "the answer is too long") ? 25 : 26, wrong);
  say(u, "fetched", text);
  if (n == u->archive->bytes)
    sha256_hex(bytes, n, digest);
  if (n != u->archive->bytes || strcmp(digest, u->archive->sha256) != 0)
    return stop(u, 26, "the archive is not what was signed");
  say(u, "verified", "its size and SHA-256 are those that were signed");
  /* From here on an interruption would leave files behind, and this does not
     take long. The programs that it starts are not reached by the terminal. */
  struct sigaction to = {.sa_handler = ignore, .sa_flags = SA_RESTART};
  static const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGPIPE};
  struct sigaction before[4];
  sigemptyset(&to.sa_mask);
  for (unsigned k = 0; k < 4; k++)
    sigaction(signals[k], &to, &before[k]);
  /* It has one name, so what a killed update left is removed by the next. */
  snprintf(work, sizeof work, "%s/.erydan-update", u->prefix);
  if (!remove_tree(u, work) || mkdir(work, 0700))
    wrong = "the installation cannot be written";
  else {
    wrong = install(u, work, bytes);
    remove_tree(u, work);
  }
  for (unsigned k = 0; k < 4; k++)
    sigaction(signals[k], &before[k], NULL);
  if (wrong)
    return stop(u, 28, wrong);
  snprintf(text, sizeof text, "%s -> %s", erydan_version, u->release.version);
  say(u, "installed", text);
  record(u, "installed");
  return 0;
}
/* Holds the installation for this process alone. */
static const char *hold(const Update *u, int *fd) {
  char path[PATH + 64];
  snprintf(path, sizeof path, "%s/share/erydan", u->prefix);
  *fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (*fd < 0 || access(path, W_OK) || access(u->prefix, W_OK))
    return "this user cannot write the installation";
  return flock(*fd, LOCK_EX | LOCK_NB) ? "another update is running" : NULL;
}
static int proceed(Update *u) {
  char text[128];
  int status = read_index(u);
  if (status)
    return status;
  uint64_t mine = 0, theirs = 0;
  if (!read_version(erydan_version, strlen(erydan_version), &mine) ||
      !read_version(u->release.version, strlen(u->release.version), &theirs))
    return stop(u, 26, "the index of the release cannot be read");
  snprintf(text, sizeof text, "%s, %s", erydan_version, host_name());
  say(u, "running", text);
  snprintf(text, sizeof text, "%s of %s, signed by key %s", u->release.version,
           u->release.date, u->signer);
  say(u, "release", text);
  u->archive = archive_for(&u->release, host_name());
  /* One that is named is wanted even if it is the same, which repairs it. */
  if (theirs == mine ? !u->how.version || u->how.check
                     : theirs < mine && !u->how.version) {
    say(u, "current", theirs < mine ? "this compiler is newer"
                                    : "this is the newest release");
    record(u, "current");
    return 0;
  }
  if (!u->archive)
    return stop(u, 27, "the release has nothing for this host");
  if (theirs < mine && !u->how.back)
    return stop(u, 27, "the release is older than this compiler");
  if (u->how.check) {
    say(u, "available", "`ery update` installs it");
    record(u, "available");
    return 0;
  }
  uint8_t *bytes = malloc(u->archive->bytes);
  status = bytes ? replace(u, bytes) : stop(u, 4, "allocation failed");
  free(bytes);
  return status;
}
int update(int argc, char **argv) {
  Update u = {0};
  if (!options(argc, argv, &u.how)) {
    for (int k = 2; k < argc; k++)
      u.how.json |= !strcmp(argv[k], "--json");
    return stop(&u, 12, "invalid command or options");
  }
  u.nkeys = read_keys(u.keys);
  if (!u.nkeys)
    return stop(&u, 24, "this build has no key to check a release with");
  if (u.how.check)
    return proceed(&u);
  int fd = -1;
  const char *wrong = find_installation(u.prefix)
                          ? hold(&u, &fd)
                          : "this compiler was not installed by install.sh";
  const int status = wrong ? stop(&u, 24, wrong) : proceed(&u);
  if (fd >= 0)
    close(fd);
  return status;
}
void describe_updates(void) {
  Update u = {0};
  char name[17];
  u.nkeys = read_keys(u.keys);
  printf("updates          ");
  if (!u.nkeys)
    puts("none, this build has no release key");
  else if (!find_installation(u.prefix))
    puts("none, this compiler was not installed by install.sh");
  else
    for (size_t k = 0; k < u.nkeys; k++) {
      name_key(&u.keys[k], name);
      printf("%s%s%s", k ? ", " : "signed by key ", name,
             k + 1 == u.nkeys ? "\n" : "");
    }
}
