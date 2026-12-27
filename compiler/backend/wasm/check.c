/* What a module is held to before anybody gets it. The rules are
   tooling/erydan/wasm_check.ery and what it imports: the types of WebAssembly
   for the instructions of this profile, one memory that cannot grow, nothing
   that comes from outside, calls that only go back, and the exports that were
   asked for. Here is the memory that they work in. */
#include "backend/wasm/wasm.h"
#include <stdlib.h>
#ifdef ERYDAN_NATIVE_PARTS
#include "wasm_check_part.h"
#include "part.h"
#define ASK(result, name, ...) ran(ery_wasm_##name(__VA_ARGS__, &(result)))
#else
#include "wasm_check_part.c"
#define ASK(result, name, ...) (result) = erydan_wasm_##name(__VA_ARGS__)
#endif
enum {
  FUNCTIONS = PROGRAM_FUNCS + 2 * FUNCS,
  SCOPES = 4 * (2 * BLOCKS + 8),
  STACK = 4096
};
typedef struct {
  uint32_t types[FUNCTIONS], functions[FUNCTIONS], scopes[SCOPES];
  unsigned char stack[STACK], locals[WASM_LOCALS];
} Work;
bool check_wasm(const unsigned char *bytes, size_t n, const WasmExport *want,
                unsigned count, uint32_t exchange, uint32_t size) {
  Work *w = n <= WASM_BYTES ? calloc(1, sizeof *w) : NULL;
  if (!w)
    return false;
  uint64_t offered = 0;
  ASK(offered, check, bytes, n, exchange, size, w->types, FUNCTIONS,
      w->functions, FUNCTIONS, w->stack, STACK, w->scopes, SCOPES, w->locals, WASM_LOCALS);
  bool ok = offered && offered == count;
  for (unsigned k = 0; ok && k < count; k++) {
    uint64_t there = 0;
    ASK(there, offers, bytes, n, w->functions, FUNCTIONS, want[k].name,
        want[k].bytes, want[k].signature, want[k].signature[0] + 2);
    ok = there;
  }
  free(w);
  return ok;
}
