/* Stands in for curl in the suite `update`. It gives the files below server/ in
   the working directory, notes what was asked in server/log, and refuses
   arguments that would let anything but https in. server/mode can name a way to
   fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int has(int argc, char **argv, const char *w, const char *value) {
  for (int k = 1; k + 1 < argc; k++)
    if (!strcmp(argv[k], w) && (!value || !strcmp(argv[k + 1], value)))
      return 1;
  return 0;
}
int main(int argc, char **argv) {
  static const char origin[] = "releases.test/erydan/";
  char mode[600] = "", path[1024];
  const char *where = argv[argc - 1];
  if (argc < 4 || strcmp(argv[1], "--disable") != 0 ||
      !has(argc, argv, "--proto", "=https") ||
      !has(argc, argv, "--proto-redir", "=https") ||
      !has(argc, argv, "--proto-default", "https") ||
      !has(argc, argv, "--fail", NULL) ||
      !has(argc, argv, "--http1.1", NULL) ||
      !has(argc, argv, "--max-filesize", NULL) ||
      strcmp(argv[argc - 2], "--") != 0 ||
      strncmp(where, origin, sizeof origin - 1) != 0 || getenv("HOME"))
    return 2;
  where += sizeof origin - 1;
  FILE *f = fopen("server/log", "a");
  if (!f || fprintf(f, "%s\n", where) < 0 || fclose(f))
    return 2;
  if ((f = fopen("server/mode", "r")) != NULL) {
    if (!fgets(mode, sizeof mode, f))
      return 2;
    fclose(f);
  }
  if (!strcmp(mode, "offline"))
    return 6;
  if (!strcmp(mode, "flood")) /* it ends when nobody reads any more */
    for (;;)
      if (fputs("more than anyone asked for\n", stdout) < 0)
        return 23;
  if (!strncmp(mode, "again ", 6)) { /* the same update inside of this one */
    remove("server/mode");
    char command[800];
    snprintf(command, sizeof command,
             "\"%s\" update >server/again 2>&1; echo $? >>server/again",
             mode + 6);
    if (system(command) == -1)
      return 2;
  }
  snprintf(path, sizeof path, "server/%s", where);
  if (!(f = fopen(path, "rb")))
    return 22;
  char some[4096];
  size_t n;
  while ((n = fread(some, 1, sizeof some, f)) > 0)
    if (fwrite(some, 1, n, stdout) != n)
      return 23;
  return fclose(f) || fflush(stdout) ? 23 : 0;
}
