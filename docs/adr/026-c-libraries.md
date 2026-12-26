# ADR 026 · Accepted for Native Interop & Network Core

Lets C call functions of a native library. Contracts: [libraries](../language/library.md), [native backend](../internals/native.md#libraries). Extends [ADR 019](019-native-backend.md).

## Context

Native code could only be a whole process. Its convention is private and stricter than that of C, its runtime prints and ends the process at a trap, and it relies on a state for the length of the process. None of this can go into the process of somebody else.

## Decision

* **An entry for each function**, with the System V convention outside and the private one inside. The functions themselves are those of a program, byte for byte the same rules. So the witness needs no second account of them, only one of the entry.
* **The state lies in the frame of the entry.** Nothing is shared between calls, so there is nothing to initialize, lock or tear down, and threads need no rule. The price is that a function that allocates maps and unmaps its arena in each call. A hot path takes its buffers from the caller.
* **A trap is a value.** The entry returns 16 bytes in two registers, and the result goes through a pointer, so a caller cannot take a result without having the code at hand.
* **Only integers, `bool` and slices of integers.** What C can hand over wrongly in a struct or an enum would have to be checked at each entry. An owner would leave the runtime that knows it. Both can be added without a change of what is there.
* **A program that uses its host is refused** (E507). What a library may do to the process around it is a question that no answer here would settle.
* **Lengths are checked, pointers are not.** The bound for lengths is what keeps the sums of the generated code from wrapping.
* **The driver writes the archive.** It has one member and an index, and no tool is needed.

## Consequences

* A mapping that the system does not take back is left, where a process of its own would stop: an embedding process must not end for it. This is the one instruction in which the routines for memory differ from those of a program.
* State that contradicts itself still stops the process at `ud2`. No accepted function reaches it.
* `r15` belongs to the state in every library, also without allocations, as a trap needs it to find the entry.
* There is no unwind information and no dynamic symbol table. A shared library can be linked from the object.
