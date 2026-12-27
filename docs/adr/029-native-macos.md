# ADR 029 · Accepted for Native Platform Core

[ADR 030](030-darwin-native-core.md) replaces what is said here of arm64, `poll` and local symbols.

Native code for macOS on x86_64. Contracts: [native backend](../internals/native.md#macos), [targets](../internals/targets.md#native-backend). Extends [ADR 019](019-native-backend.md) and [ADR 025](025-sockets.md).

## Context

The generator makes the same functions for every system on x86-64: they call each other and the routines of a runtime, and nothing else. What tied it to Linux was the runtime, which enters the kernel, the object and the linked file. The numbers and conventions of the kernel of macOS are private and change. Its programs reach the system through libSystem, which is linked dynamically.

## Decision

* **System and object format are parameters, and the instruction set is not touched.** `x86_64-macos` is a target of its own with its system, format and runtime. Selection, allocation, encoding and the check of functions do not know which system it is.
* **One runtime for both systems.** The runtime for Linux is taken as it stands. Each place where it enters the kernel becomes a call of the same length to an adapter behind it, which asks libSystem and answers as that kernel would. So routines, their contracts and their tests stay one. A second set of runtimes would have to be reviewed and kept in step by hand.
* **Only documented functions of libSystem**, and only those that the operations of a program need. No instruction enters the kernel.
* **The object is written here and the executable by the linker of the system**, from the developer tools and with the SDK that the configure found. The object names functions of the system and, for a library, its exports. It has no local symbols.
* **The check of a linked file is a list of what may be in it.** It was written against the format and not against one linker: four segments in order, known load commands, one library, one jump for each function, each pointer bound to the name that the object asked for, and zeros elsewhere. Anything else is E505, also from a later linker that does something new.
* **`--native` still means `x86_64-linux`.** A published command does not change its meaning with the host. macOS has to be named.
* **A new record.** [Version 8](../../schemas/build.v8.json) is that of every native build for macOS, so no published version gets another target.

## Consequences

* The driver links for the system that it runs on. A library or an object for C can be made for either on any host with files.
* A program for macOS is linked to libSystem and started by the dynamic loader. Both are trusted, as the kernel is on Linux.
* `--no-linker` is refused with E503 for macOS. A writer of such files would have to make what the loader reads, for a gain that is only the start of a tool.
* A wait for sockets asks `poll` and not a kqueue as emitted C does, which costs with many idle connections.
* A new version of the developer tools can make files that the check refuses. That is seen by the suite `macho_programs` and in every build, and never as an unchecked program.
* arm64 stays refused. It needs its own selection, encoding, runtime and account of the machine, and signed files. The writer and the reader of Mach-O have the processor in one place each, and the adapters are of x86-64.
