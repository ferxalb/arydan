# ADR 030 · Accepted for Darwin Native Core

Amended in 0.16.1: what is refused below for ARM64 is there now, by the means that this decision names, except for a file without a linker. The adapters are machine code known by digests, as for x86-64, and `std::netx` is linked from `libery_netx.a`. [Version 12](../../schemas/build.v12.json) is the record where version 9 has no word for a build.

Native code for macOS on ARM64, a queue in native waits on macOS, and calls of short functions that need no call. Contracts: [native backend](../internals/native.md), [targets](../internals/targets.md#native-backend). Extends [ADR 022](022-checked-optimization.md), [ADR 025](025-sockets.md) and [ADR 029](029-native-macos.md), and replaces what ADR 029 says of arm64, of `poll` and of local symbols.

## Context

macOS runs on two processors and the backend knew one. A native wait asked `poll` for all sockets each time, which costs with many idle connections. And programs in small functions paid for each call: the rotation in a digest is one line and took as long to call as to compute.

## Decision

* **One selection, two encoders.** Liveness, facts, places and the choice of operations are those of x86-64. A second encoder turns each chosen operation into instructions of ARM64. A selection of its own could use three operands and more registers, and would have to be proved and kept in step by itself. It can come later without a change of any contract.
* **The witness has its own account of the processor.** A decoder and a machine for ARM64 that share nothing with the encoder give terms to the same account of EryIR. What a program means is stated once, and what a processor does once for each processor.
* **What is not there is refused before any code exists.** Arguments, files, sockets, the clock and libraries need adapters by the convention of ARM64. They are E504 and E503, and never a fallback to C.
* **`--host` names the system that the driver runs on.** `--native` keeps its one meaning.
* **A new record.** [Version 9](../../schemas/build.v9.json) is that of every build for `aarch64-macos`.
* **A queue that lives as long as the program.** Native waits on macOS keep one kqueue and tell it only what changed. `poll` stays the answer after any failure of the queue and where it is the faster one.
* **Short functions are expanded in EryIR, twice.** The generator and the witness each put the body of a short function in the place of its call, by two implementations of one written rule, and the code has to do what the witness has read. A wrong expansion on either side is a refusal. The alternative, to have the generator say what it expanded, would let it choose what it is measured against.
* **The rule is closed and bounded.** One block, no slot, only numbers and truth values, up to 12 instructions, the same module, and the limits for a function and a program that hold for every EryIR. The interpreter and the C backend do not take part: what a program means has not changed.
* **Names for functions in objects for macOS**, local ones, so that a profiler and a debugger can say where time goes. They carry a number and no name of the source.

## Consequences

* Code on ARM64 is correct before it is good: it uses the registers and the operations that x86-64 has. How fast it is there has not been measured.
* The two expansions need memory for two copies of the program while it is built, 31 MiB for 96,000 lines.
* A trap in an expanded function names the place in that function, as before. A debugger does not show the call.
* 64 sockets stay the most. The table is on the stack and part of each runtime, the interpreter and emitted C, and a server for more needs an operation that gives several answers at once.
* A file for macOS without a linker is still refused. It would have to have what the loader reads and, on ARM64, a signature.
