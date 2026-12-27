/* The digest that the driver has from Erydan, against values of the standard and
   of another tool, up to past the most elements of a buffer. */
#include "../../driver/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char bytes[1048641];
int main(void) {
  static const struct {
    const char *text; /* NULL for that many times 'a' */
    size_t n;
    const char *digest;
  } known[] = {
      {"", 0,
       "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {"abc", 3,
       "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
      {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
       "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
      {NULL, 1000000,
       "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
      {NULL, sizeof bytes,
       "b19abfc52a239629bb30725a8a0338dc9bd3aca5b596b905047bf028d4e5ef1b"}};
  memset(bytes, 'a', sizeof bytes);
  for (unsigned k = 0; k < sizeof known / sizeof *known; k++) {
    char got[66];
    memset(got, '#', sizeof got);
    sha256_hex(known[k].text ? (const unsigned char *)known[k].text : bytes,
               known[k].n, got);
    if (memcmp(got, known[k].digest, 65) || got[65] != '#') {
      fprintf(stderr, "%zu bytes: %.65s\n", known[k].n, got);
      return 1;
    }
  }
  return 0;
}
