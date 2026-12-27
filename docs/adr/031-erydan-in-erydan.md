# ADR 031 · Accepted

Parts of Erydan are written in Erydan, beginning with two of the driver: SHA-256 and the archive of a library. What is written in which language: [architecture](../architecture.md#what-is-written-in-erydan). Extends [ADR 011](011-foundation.md), whose requirement stays: a build starts from a C17 compiler and CMake, and from nothing else.

## Context

The standard library was the only part of the product in Erydan. A part of the compiler or the driver in Erydan has to become machine code before there is an Erydan to make it. A stored binary or stored generated C would be a second form of the source that somebody has to trust and keep in step.

## Decision

* **The build makes it, in one pass.** The compiler is a C library without the driver. `stage` (tooling/stage.c) links with it, reads the Erydan source and writes C into the build directory, and the driver is compiled with that. No generated file is in the repository.
* **By way of C, for every host.** The native backend had no libraries for ARM64 then, and the C backend covers all hosts. Since 0.16.1 a host with macOS on ARM64 makes its parts as machine code, like x86-64, and `-DERYDAN_C_PARTS=ON` stays the way by C.
* **`emit_c_part` in place of a `main`.** It writes the public functions of the root module as `erydan_NAME`, for unsigned integers and slices of them, and only what they need. It refuses a program that uses the host.
* **A trap ends the process.** This differs from a [library](../language/library.md), where it is a value. So only code that is shown by tests to have no trap may be used so.
* **One copy.** The C implementation is gone. tooling/erydan/sha256.ery serves the driver and the tool `digest`. What stays in C beside such a part is the call and the memory for its result.

## Extension in 0.15.0: machine code

On x86_64 Linux and macOS `stage` makes of each part an object with `emit_library`, which the witness accepts or the build fails, and a header. No C of the part is written or compiled. `-DERYDAN_C_PARTS=ON` and every other host keep the C.

* The entries are those of a [library](../language/library.md), so they are named `ery_` and not `erydan_`, and a trap is a value. The driver ends the process on one, so both builds behave alike (tooling/erydan/part.h).
* An entry takes at most 1,048,576 elements of a slice. So SHA-256 is fed in pieces, and the archiver sees the first and last piece of an object, which hold all that it reads, while C copies the object.
* `stage` links the compiler alone and never a part, so nothing depends on itself.

## Extension in 0.16.0

The meaning of a command line (command.ery) is a part too, and the [WebAssembly backend](032-portable-modules.md) is the first of the compiler, as a library that `stage` does not link. The C that command.ery took the place of is the reference of its suite, and nowhere else.

## Consequences

* What `stage` is linked with cannot itself be in Erydan this way: the frontend, the validator and the C backend. For them another start is needed, and this decision makes none. The driver, and the native backend if it becomes a library of its own, can follow.
* A cross build has to run `stage` while it builds, by `CMAKE_CROSSCOMPILING_EMULATOR`. Without one it stops there.
* A mistake in the C backend can now change the driver. So each part has a suite with expectations of its own: `revision` has values of the standard and of another tool, `archive` puts the bytes together by itself, `command` has the same rules in C.
