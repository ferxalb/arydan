# ADR 025 · Accepted for Native Interop & Network Core

Gives programs TCP sockets and a clock. Contracts: [sockets](../language/network.md), [EryIR 11](../internals/ir.md#sockets-and-the-clock), [native runtime](../internals/native.md#sockets). Extends [ADR 024](024-arguments-and-files.md).

## Context

A program needs connections, times and waiting for several connections at once, and must be able to go on after every failure. The language has no handles. An integer for a descriptor could be copied, forged and used after its end, and a new kind of owner would touch the grammar, the parser, the validator, both engines and the witness.

## Decision

* **A socket belongs to a byte of a buffer.** The buffer has an owner already, or a region, and the language already proves that it is released once and not used later. So releasing it closes its sockets, and nothing new has to be proved. The slices that name a cell follow the rules for loans: exclusive to make, close and wait, shared to transfer.
* **The runtime knows the sockets.** The interpreter, emitted C and the native runtime each have a table of 64 places, by the address of the byte. The value of the byte says nothing of the socket, so a program that writes it can do no harm. A buffer with sockets has at most 1,024 bytes, which in the native runtime is one block of the arena. So a cell leads to its buffer without a search.
* **Ten operations** (EryIR 11), each with one outcome of a fixed list. `std::net` is written in Erydan over them.
* **Nothing waits but an operation that has a time.** Every socket is nonblocking. Times are absolute on the monotonic clock, so a wait that is repeated does not become longer.
* **One operation waits for many.** The bytes of the cells are the request and the answer. There is no list to build, no second table to keep in step and no allocation.
* **Permission** is an option of the command, `--allow-net`, as for files, and E017 without it. A caller of the library gives a `Net`, or none.
* **HTTP is a module of the library**, and not of the compiler. It works on bytes, so its parser is tested without a socket.

## Consequences

* A server holds all its memory from its start, reuses it, and makes no allocation for a request. This is a property of the program and shown for examples/system/server.ery by measurement.
* 64 sockets are the most, for `ppoll` with a table on the stack. A server for more needs another operation, and the limit then has to be a decision of its own. A native wait on macOS has a queue since [ADR 030](030-darwin-native-core.md), and the limit stayed: the table of places is part of every runtime and of the interpreter.
* `leave` and `drop` of a runtime with sockets look through the table when they release a buffer that can have any. Programs without sockets have the runtimes they had, byte for byte.
* A program that leaves a socket open holds it until the buffer goes. That is by design of the owner, and visible in the source.
