# Libraries for C

The native backend can turn a program that needs no host services into an object or a static library for Linux x86_64, macOS x86_64 or macOS arm64. Any language that supports the target’s C calling convention can call its exports.

```erydan
pub fn count(bytes: u8[], byte: u8) -> u64 {
    let mut n = 0
    let mut i = 0
    while i < len(bytes) {
        if bytes[i] == byte { n = n + 1 }
        i = i + 1
    }
    n
}
fn main() { 0 }
```

```sh
erydan build parts.ery --native --library --out libparts.a --header parts.h
erydan build parts.ery --native --object --out parts.o --header parts.h
```

```c
#include "parts.h"
uint64_t n;
const EryTrap trap = ery_count(text, length, ',', &n);
if (trap.code)
  return complain(trap); /* n is as it was */
```

[examples/library](../../examples/library/) has a library with a client in C and C++, one in Rust, one in Zig and one in Swift. `--native` is for Linux. For macOS write `--backend native --target x86_64-macos` or `aarch64-macos` in its place, on any host with files. No linker, C compiler or assembler takes part in the build. `--backend c` refuses both options with E012.

## A library that is loaded

For the system that it runs on, the driver can also have the system linker make a dynamic library, `.dylib` on macOS and `.so` on Linux x86_64:

```sh
erydan build parts.ery --host --dynamic --out libparts.dylib --header parts.h
cc client.c libparts.dylib -Wl,-rpath,. -o client
```

Its name is that of the file, on macOS with `@rpath/` before it. It is published only after the [check](../internals/native.md#libraries) has compared it with the object: the same code, exactly the same exports, no initializer, and no other library than libSystem on macOS and none on Linux. For a target that is not this host `--dynamic` is E503.

## The version of the contract

The header defines `ERY_ABI_VERSION`, now 1. It stands for the C types of the table below, the names, the order of parameters, `EryTrap` and the meaning of its codes, and it changes if one of them does. The library returns no address and keeps none, so every buffer belongs to the caller, before, during and after a call, and nothing has to be freed through the library. A trap is a value: C++, Swift, Rust and Zig see it as the struct and nothing is thrown or unwound.

## What is exported

Every function of the root module that is `pub` and not generic, but for `main`, as `ery_` and its name. Functions of other modules stay inside. There is no other global symbol than these, and none that the object needs from outside but, on macOS, `mmap`, `munmap` and the address of `errno`. `main` is there because a program has one. It is not part of the interface.

| Erydan | C |
| --- | --- |
| `u8` to `u64`, `i8` to `i64` | `uint8_t` to `uint64_t`, `int8_t` to `int64_t` |
| `bool` | `bool` |
| a shared slice of integers | `const T *name_, size_t name_count` |
| an exclusive slice of integers | `T *name_, size_t name_count` |
| the result, an integer or `bool` | `T *result`, the last parameter |
| no result | no parameter |

The build is refused, and nothing published, if

| Code | the program |
| --- | --- |
| E506 | has a public function in the root module with another type: an enum, a struct, an owned buffer or a slice of `bool` |
| E507 | has an operation on streams, arguments, files, sockets or the clock, called or not |
| E508 | has no function to export |

## How a call ends

Each function returns an `EryTrap` by value:

```c
typedef struct { uint32_t code, start, end, module; } EryTrap;
```

`code` is 0 if the function returned, and then `*result` has its result. Otherwise the call trapped: `code` is that of the [trap](semantics.md), 401 to 409, `start` and `end` the bytes of the source where it happened, and `module` 0 for the root and otherwise one more than the module's number. `*result` is as it was. What the function had stored in an exclusive slice before the trap stays.

410 is one more code, and only a call from outside has it: a slice has more than 1,048,576 elements. No code of the program ran, and `start`, `end` and `module` are 0.

**A trap ends the call and not the process.** The next call begins as if there had been none.

## What a call does not do

* **It keeps nothing.** All state of a call lies in its stack frame. There are no global variables, no thread-local ones and nothing to initialize or shut down. Any number of threads may be in the library at once.
* **It touches nothing of the process.** No signal handler or mask, no descriptor, no `errno`, no environment. It does not call `malloc` or anything else of the C library. On macOS the way to the system is its library, so there it calls `mmap` and `munmap`, and puts `errno` back to what it was after each, also when one is refused.
* **It gives back what it takes.** A function that makes a buffer maps memory at its first one and unmaps all of it before the call ends, after a trap too. A function that makes none asks the system for nothing, so one for a hot path should take its buffers from its caller. If the system does not let go of a mapping, the mapping stays and the call ends as usual.
* **It hands out no address.** Neither an owned buffer nor one of the library's own can be a result.

If the system has no memory, the call ends with 406, and beyond the [budget](memory.md#budgets) of elements with 405. Both are per call.

## What the caller owes

The library cannot check these, as C cannot say them:

* Each pointer with a count above 0 leads to that many elements, aligned as C requires for the type, and those of an exclusive slice may be written. With 0 the pointer can be anything, `NULL` included.
* The elements of an exclusive slice overlap no other argument, and no other thread uses them meanwhile. No other thread writes those of a shared one.
* `result` leads to room for the result, and overlaps no slice.
* The stack has room. A program has a [bounded depth](../internals/native.md#bounds) of calls, and no function skips a guard page, so a stack that is too small ends in a fault and not in other memory.
* A function that does not end does not come back. There is no budget and no way to stop a call from outside.

A `bool` counts by its lowest bit. Upper bits of a narrow argument are ignored, as the convention leaves them undefined.

There is no unwind information. An exception must not pass through a call, and none can begin in it. A debugger cannot walk through its frames. The code is position independent, and can go into a shared library.

## What is checked

The [witness](../internals/native.md#libraries) decodes the entry of every exported function beside its signature in EryIR, holds the functions to what holds for a program, and compares the runtime of a library with the one that was reviewed. The header is not checked by it: it is made from the same signatures, and tests compile it with C and C++ and call each kind of parameter.

`--json` prints the [sixth form](../../schemas/build.v6.json) of the build record. An existing file is never replaced, and either both files are there afterwards or none.
