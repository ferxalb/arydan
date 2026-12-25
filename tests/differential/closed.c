/* closed N...: 0 if each of these descriptors is closed when main starts. The
   runtime of a sanitizer may open one before that, which then has the number of
   a stream that the shell closed. A program in such a process has that stream,
   whatever the program is. Nothing of the compiler is in here. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdlib.h>
int main(int argc, char **argv) {
  for (int k = 1; k < argc; k++)
    if (fcntl(atoi(argv[k]), F_GETFD) != -1)
      return 1;
  return 0;
}
