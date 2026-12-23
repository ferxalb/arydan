/* Given to the C compiler with -include to observe an emitted unit: counts its
   allocations and releases, and fails allocation number FAIL_AT. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static unsigned long hook_calls, hook_made, hook_freed;
static void hook_report(void) {
  if (hook_made != hook_freed)
    fputs("unreleased allocation\n", stderr);
}
static void *hook_alloc(size_t n) {
  if (!hook_calls && atexit(hook_report))
    abort();
  if (++hook_calls == FAIL_AT)
    return NULL;
  void *p = calloc(n, sizeof(uint64_t));
  hook_made += p != NULL;
  return p;
}
static void hook_free(void *p) {
  hook_freed++;
  free(p);
}
#define ERY_ALLOC(n) hook_alloc(n)
#define ERY_FREE(p) hook_free(p)
