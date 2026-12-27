#ifndef BACKEND_WASM_H
#define BACKEND_WASM_H
/* The two halves of the WebAssembly backend. They share this header and no
   code: emit.c hands EryIR to the emitter, check.c hands bytes to the checker,
   and both of those are written in Erydan. */
#include "ir/internal.h"
enum {
  WASM_BYTES = 1 << 20,    /* a module, which is one slice of the checker */
  WASM_PAGE = 65536,
  WASM_RECORD = 16,        /* where a trap is recorded, 16 bytes */
  WASM_HEAP = 32,          /* the top of the buffers of regions, their number
                              and their elements, 16 bytes */
  WASM_STATIC = 48,        /* what this module has of its own */
  WASM_EXCHANGE = 1 << 20, /* what a host may write to and lend */
  WASM_LOCALS = 50000      /* of one function, as in the limits of browsers */
};
/* The type of a value for the emitter: its bytes in the low four bits, or those
   of an element, and these. */
enum {
  WASM_SIGNED = 16,
  WASM_SLICE = 32,
  WASM_EXCLUSIVE = 64,
  WASM_BOOL = 128
};
/* What a module has to offer: a function of this name with this signature: how
   many parameters, the type of the result or 0, and theirs. */
typedef struct {
  const unsigned char *name;
  uint32_t bytes;
  const uint32_t *signature;
} WasmExport;
/* Whether these bytes are a valid module of this profile with exactly these
   functions and this many bytes of exchange memory at this address. Knows
   nothing of the emitter. */
bool check_wasm(const unsigned char *, size_t, const WasmExport *,
                unsigned count, uint32_t exchange, uint32_t size);
#endif
