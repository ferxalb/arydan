# ADR 032 · Accepted

Erydan makes WebAssembly itself, from validated EryIR, with an emitter that is written in Erydan. What a module promises: [portable modules](../language/portable.md). How it is made: [WebAssembly](../internals/wasm.md).

## Context

A program should run where no native target exists, without the platform or the tools of anybody in between. Going by way of C would need a C compiler with that target, and its runtime.

## Decision

* **Core WebAssembly and nothing beside it.** Version 1 of the core instructions, no imports, no start function, no custom section. `wasm32-core` names that. Whatever else a host wants stands outside the module.
* **The module computes and the host does the input and output.** Operations on streams, files, sockets and the clock are refused (E509) instead of becoming imports. An import would be a permission, and no permission is worked out for modules yet.
* **The emitter is in Erydan.** `tooling/erydan/wasm_module.ery` and what it imports choose every byte. C gives it a table of numbers for each function and no address. The table is all that both sides know.
* **It is no part of what `stage` links**, so nothing depends on itself. A build still starts from a C17 compiler.
* **A second program reads the module back** before anything is published (E510). It is in Erydan too, shares no code with the emitter, and accepts far less than the standard does.
* **Memory is fixed when the module is made.** Functions do not call themselves, so each array has one address. Buffers of regions lie on a stack of their own that has room for the whole budget.
* **Flow that has no form is refused.** Blocks are laid out in the order of EryIR as nested blocks and loops. The frontend makes no other flow, and there is no way around it by a variable that chooses.

## Consequences

* The check is of the form: types, stack, limits, exports, calls and constants. **It does not show that a module means what the program means**, as the witness does for native code. For that there are only tests: the interpreter, native code and an engine on the same generated programs.
* An engine is needed to run a module, and for the tests that do so. It is no requirement of the build, so those suites exist only where there is one.
* A `u64` in a register takes 64 bits, also where 32 would do. No claim of speed is made.
