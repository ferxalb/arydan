/* The index of a release: what is read from a good one, and that no other bytes
   are taken for one. */
#include "../../driver/release.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NEED(x)                                                                \
  do                                                                           \
    if (!(x)) {                                                                \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x);                  \
      exit(1);                                                                 \
    }                                                                          \
  while (0)
#define DIGEST "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define HEAD "erydan-release 1\nversion 1.20.3\nreleased 2026-12-28\n"
static const char good[] = HEAD "archive aarch64-macos 1 " DIGEST "\n"
                                "archive x86_64-linux 268435456 " DIGEST "\n";
static bool reads(const char *text, size_t n, Release *r) {
  uint8_t *copy = malloc(n ? n : 1); /* exactly these bytes */
  NEED(copy);
  memcpy(copy, text, n);
  const bool fine = read_release(copy, n, r);
  free(copy);
  return fine;
}
static bool order(const char *a, const char *b) {
  uint64_t x, y;
  NEED(read_version(a, strlen(a), &x) && read_version(b, strlen(b), &y));
  return x < y;
}
int main(void) {
  static Release r;
  NEED(reads(good, sizeof good - 1, &r));
  NEED(r.count == 2 && !strcmp(r.version, "1.20.3") &&
       !strcmp(r.date, "2026-12-28"));
  const Archive *a = archive_for(&r, "x86_64-linux");
  NEED(a && a->bytes == 268435456 && !strcmp(a->sha256, DIGEST));
  NEED(!archive_for(&r, "x86_64") && !archive_for(&r, "x86_64-macos"));
  /* An index that is cut anywhere but after an archive. */
  const size_t first = strlen(HEAD "archive aarch64-macos 1 " DIGEST "\n");
  for (size_t n = 0; n < sizeof good - 1; n++)
    NEED(reads(good, n, &r) == (n == first));
  static const char *const bad[] = {
      "erydan-release 2\nversion 1.2.3\nreleased 2026-12-28\n"
      "archive a 1 " DIGEST "\n",
      "erydan-release 1\nversion 1.2\nreleased 2026-12-28\n"
      "archive a 1 " DIGEST "\n",
      "erydan-release 1\nversion 01.2.3\nreleased 2026-12-28\n"
      "archive a 1 " DIGEST "\n",
      "erydan-release 1\nversion 1.2.100000\nreleased 2026-12-28\n"
      "archive a 1 " DIGEST "\n",
      "erydan-release 1\nversion 1.2.3\nreleased 28-12-2026\n"
      "archive a 1 " DIGEST "\n",
      "erydan-release 1\r\nversion 1.2.3\r\nreleased 2026-12-28\r\n",
      HEAD,
      HEAD "\n",
      HEAD "archive a 0 " DIGEST "\n",
      HEAD "archive a 01 " DIGEST "\n",
      HEAD "archive a -1 " DIGEST "\n",
      HEAD "archive a 268435457 " DIGEST "\n",
      HEAD "archive a 99999999999999999999 " DIGEST "\n",
      HEAD "archive ../a 1 " DIGEST "\n",
      HEAD "archive  1 " DIGEST "\n",
      HEAD "archive abcdefghijklmnopqrstuvwxyz0123456 1 " DIGEST "\n",
      HEAD "archive a 1 " DIGEST "0\n",
      HEAD "archive a 1 0" DIGEST "\n",
      HEAD "archive a 1 00112233\n",
      HEAD "archive a 1 " DIGEST " \n",
      HEAD "archive a 1 " DIGEST "\narchive a 1 " DIGEST "\n",
      HEAD "archive a 1 " DIGEST "\nmore\n"};
  for (size_t k = 0; k < sizeof bad / sizeof *bad; k++)
    if (reads(bad[k], strlen(bad[k]), &r)) {
      fprintf(stderr, "accepted: %s\n", bad[k]);
      return 1;
    }
  /* As many archives as there is room for, and one more. */
  char text[INDEX_MOST + 2];
  size_t n = (size_t)snprintf(text, sizeof text, "%s", HEAD);
  for (unsigned k = 0; k <= ARCHIVES; k++) {
    n += (size_t)snprintf(text + n, sizeof text - n, "archive t%u 1 %s\n", k,
                          DIGEST);
    NEED(reads(text, n, &r) == (k < ARCHIVES));
  }
  NEED(order("1.9.3", "1.10.0") && order("0.99999.99999", "1.0.0") &&
       order("1.2.3", "1.2.4") && !order("1.2.3", "1.2.3") &&
       !order("2.0.0", "1.99999.99999"));
  static const char *const none[] = {"",      "1",      "1.2",     "1.2.3.4",
                                     "1.2.",  "v1.2.3", "1.2.3 ",  "1.2.-3",
                                     "1..3",  "1.2.03", "1.2.3-a", "+1.2.3"};
  uint64_t v;
  for (size_t k = 0; k < sizeof none / sizeof *none; k++)
    NEED(!read_version(none[k], strlen(none[k]), &v));
  return 0;
}
