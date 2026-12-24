# Threat model

Treat source bytes, agent requests, caches, dependencies and future proof files as hostile. Today the trusted base includes the C compiler and standard library, OS, Erydan stages and CLI adapter. The interpreter executes loops under a fixed budget that also charges for zeroed and copied elements and for copied struct members. Native executables have no time budget and may run forever, so whoever runs one must enforce a deadline and resource limits. File paths come from a trusted caller. Opening a FIFO or a slow mount can block before regular-file checks. Symlinks follow host rules. Do not expose the CLI as a filesystem service. Byte, term, instruction, block, slot, region, array and nesting limits bound compiler work after input acquisition, without sandboxing the process.

## Memory

The validator checks types, targets, reachability, definition-before-use, region balance, storage lifetime and the exclusivity of loans on every path, so EryIR that passes cannot use released storage or a forged handle, write through a read-only window, or give a callee an exclusive slice that overlaps another of its arguments or has elements of another type. The program arena is not cleared, so every consumer must stay below the validated counts. It does not prove index or slice bounds. Those are checked at run time by the interpreter and by the emitted C, before any address is formed.

The type table is part of the hostile input of the validator: kinds, member ranges, field types, discriminants and names are checked, layout is recomputed rather than read, a field may refer only to an earlier declaration, and struct operands are read from a pool whose every index is checked. Arithmetic, shift counts, conversions and enum values are checked at run time. Padding is never read by any operation, so uninitialized bytes of a C struct cannot reach a result.

A running program holds at most 1,048,576 buffer elements (at most 8 MiB of elements) in at most 4,096 allocations, plus at most 4,096 fixed array elements and the struct values of its functions on the stack. A struct takes at most 8 bytes per scalar member, and a file has at most 16,384 such members across all struct registers and slots, so those values total at most 128 KiB. These bound the language's own storage. They do not bound process memory, stack limits imposed by the host, or time.

Memory safety of a native program rests on the emitter and on the C compiler. Sanitized tests sample it. Nothing proves it. There is no leak detector on every host: release is checked by counting in tests.

## Inference

Inference reads hostile source. Its table is fixed at 1,088 variables, it allocates nothing and does not recurse, and each constraint costs a few table steps, so its work is bounded by the file limits. An undecided or contradictory type is a diagnostic. The solver is not trusted for safety: it only fills in types that the validator then checks as if they had been written. An error in it could still assign a type or access the source did not imply, which the validator cannot see. Inspection version 2 prints identifiers from the source. They are ASCII letters, digits and underscores, so they need no escaping, and their total length is bounded by the file.

## Hosts

Future hosts should preopen authorized roots, prevent symlink escapes, cap open files and run untrusted compilation in an isolated process. Initial proposed worker ceilings are 256 MiB memory, 5 CPU seconds, 10 wall seconds and 1 MiB output per request. Kill the process tree on timeout. Budget solver work separately per obligation and cap aggregate requests. Fail closed on resource failure.

Run native artifacts only in disposable isolated workers with no credentials, no network, read-only inputs, private scratch space, restricted syscalls and explicit capabilities. Never load untrusted native code into the compiler. Backend, linker, loader, ABI, hardware and FFI remain trusted wherever independent validation does not cover them. Verification additionally trusts the semantics, translation to obligations and proof checker. AI output is always untrusted. No telemetry, background downloads or provider integrations.

Only trusted callers may supply paths, working directories, build configuration and toolchain. The regular-file precheck can race replacement. The POSIX wait for the compiler is a practical 30 second timeout, with no CPU, temporary space or output quota. A tool that leaves the process group escapes it. Cleanup is best effort on tool failure and signals can leave private scratch directories. Run in externally limited workers. Even valid C output relies on compiler, linker, loader and runtime correctness. Untrusted FFI would require explicit contracts and authority checks. No native artifact verifier, sandbox or proof engine is included.

Hosted CI downloads its CMake release at run time. The workflow pins the file name and SHA-256 for each host and refuses a mismatch, unpacks outside the checkout and uses a token limited to reading the repository. The publisher and the runner image remain trusted.
