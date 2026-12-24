#include <stdint.h>

extern uint64_t leaf0(void), leaf1(void), leaf2(void), leaf3(void), leaf4(void);

int main(void) {
  return leaf0() != 42 || leaf1() != 0 || leaf2() != UINT64_MAX ||
         leaf3() != 2 || leaf4() != 12;
}
