#ifndef ERYDAN_DRIVER_RELEASE_H
#define ERYDAN_DRIVER_RELEASE_H
/* The index of a release, which is the one file whose signature `ery update`
   checks. Its form is in docs/internals/artifact-format.md. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum {
  INDEX_MOST = 4096,          /* bytes of an index */
  ARCHIVES = 16,              /* in one release */
  ARCHIVE_MOST = 256 << 20,   /* bytes of one */
  VERSION_ROOM = 24, TARGET_ROOM = 32
};
typedef struct {
  char target[TARGET_ROOM], sha256[65];
  size_t bytes;
} Archive;
typedef struct {
  char version[VERSION_ROOM], date[11];
  Archive archive[ARCHIVES];
  size_t count;
} Release;
/* Three numbers without leading zeros, as one that can be compared. */
bool read_version(const char *s, size_t n, uint64_t *);
/* False if anything in it is not as it has to be. */
bool read_release(const uint8_t *s, size_t n, Release *);
const Archive *archive_for(const Release *, const char *target);
#endif
