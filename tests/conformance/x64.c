#include "erydan/ery.h"
#include <string.h>

int main(void) {
  static const struct {
    const char *source;
    uint64_t expected;
    bool supported;
  } cases[] = {
      {"fn main() { 42 }", 42, true},
      {"fn main() { wrapping_add(18446744073709551615, 1) }", 0, true},
      {"fn main() { wrapping_sub(0, 1) }", UINT64_MAX, true},
      {"fn main() { wrapping_mul(9223372036854775809, 2) }", 2, true},
      {"fn main() { ((15 & 6) | 8) ^ 3 ^ 1 }", 12, true},
      {"fn main() { 1 + 2 }", 3, false},
      {"fn main() { 1 | 2 | 3 | 4 | 5 | 6 }", 7, false},
      {"fn main() { cast(u64, 1u8) }", 1, false},
      {"fn main() { if true { return 1 } 0 }", 1, false}};
  for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
    Error error;
    uint64_t value;
    const char *s = cases[i].source;
    Program *p = compile((const unsigned char *)s, strlen(s), &error);
    if (!p || !evaluate(p, &value, &error) || value != cases[i].expected) {
      fprintf(stderr, "reference case %u failed\n", i);
      release(p);
      return 1;
    }
    if (cases[i].supported)
      printf(".globl _leaf%u\n.globl leaf%u\n_leaf%u:\nleaf%u:\n", i, i, i, i);
    bool ok = emit_x64_body(p, stdout);
    release(p);
    if (ok != cases[i].supported) {
      fprintf(stderr, "selection case %u failed\n", i);
      return 1;
    }
  }
  return fflush(stdout) != 0 || ferror(stdout);
}
