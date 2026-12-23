# Erydan Inference and Ownership Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Entry points

`build-release/erydan run examples/memory/sort.ery --json` and `build-release/erydan build examples/memory/sort.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags. `erydan inspect FILE --json --schema 2` prints inferred types and access modes.

The language has u64 and bool, checked arithmetic, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, calls to earlier functions, fixed arrays, `region` blocks with `alloc`, read-only slices, storage parameters that are shared or lent exclusively for one call, and function headers whose types are optional. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, signed integers, generics, named mutable slices, returned storage, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 4 (docs/internals/ir.md) and compiler/semantic/infer.c decides open types. compiler/ir/validate.c gates the interpreter and C emitter.

## Last change: inference and ownership, version 0.3.0

Decisions are in docs/adr/014-inference.md.

* Inference: header types may be left out. Candidate sets with unification run inside the single parsing pass and one final sweep writes the decided types. Conflicts are E208, undecided types E219. Nothing defaults, except that `main` always returns u64.
* Exclusive loans: a parameter whose function writes it, or lends it on, borrows its caller's storage for the call. E218 rejects a loan of storage another argument also uses, E220 a loan of storage the caller cannot write. The annotated form is `x: mut u64[]`.
* EryIR 4: the LOAN type, the BORROW instruction and a mask of inferred header positions. The validator proves initialization, exclusivity, staleness and lifetime by itself, without reading what the parser concluded.
* Inspection v2 is new and must be asked for. v1 is unchanged and stays the default.
* New suite `infer`. The flow model, both program generators, `observe_tool` and the memory suites cover loans and unannotated headers. New kernel `lend` and new core_bench workloads `open`, `loans` and `lend`.

Measurements are in benchmarks/results.md.

## Compatibility

Every program version 0.2 accepted is still accepted, with the same EryIR and byte-identical C. Some rejected programs are now accepted, and some rejected headers report a different code because a missing type is no longer a syntax error. A parameter `x: u64[]` stays shared and writing it is still E216.

`region alloc array len copy` are reserved, and `[ ] ..` are tokens. Codes E213 to E217 and E403 to E406 belong to the Memory Core, E218 to E220 to this one. `erydan build` optimizes by default. The interpreter budget also charges one unit per zeroed, copied or allocated element. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates once passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

For this change:

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then ten suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 10,000 scalar and 10,000 memory programs, including loans, agreed between independent evaluators and the interpreter, with 8,002 injected allocation failures. The same programs without header types gave identical C.
* Old against new: 200,000 source mutations and 200,000 mutations of EryIR 3 instructions. Every program the old build accepted, 36,066 of them, gave the same result, trap span and C. No EryIR verdict changed. Another 40,000 of each, with the new instructions, gave the same output from GCC, Clang and both sanitizer builds.
* Validator: agreed with the path-state model on 5,000,000 random graphs. Five planted loan defects were each caught, three by the model and all by the infer suite.
* Memcheck: core and infer suites, a smaller flow run and a smaller observe run reported no uninitialized read or leak.
* Host Ubuntu 24 x86_64, target Linux arm64 under user-mode emulation, not on hardware: core, control, memory, oom, infer, flow and the CLI script passed, and 300 generated programs, cross-compiled at `-O2`, matched their independent expectations. The driver, native and memory_native suites were not run there.
* Not run for this change: macOS on either architecture, Linux arm64 hardware, Windows, hosted CI, coverage-guided fuzzing, model checking.

For version 0.2, and not repeated since:

* Hosted CI, Ubuntu 24 x86_64 with GCC: passed, nine suites in a Release build and nine in a Release build with ASan and UBSan. Native programs were built and run there.
* Hosted CI, macOS 15 arm64 with Apple Clang: passed all eight suites in the Release job and in the ASan and UBSan job. Native programs were built and run there. GitHub sometimes assigns a macOS job no runner and reports it as cancelled. Re-running that job has been enough.
* Hosted CI, Windows Server 2022 x86_64 with MSVC: built with /W4 /WX and passed seven suites. No native program is built or run there, so those suites cover the library, the CLI and interpreter results only. The native driver still reports E502.
* Hosted CI has no Clang job on Linux, and its sanitizer jobs use a Release build where the local gates use Debug.

## Risks and limits

Exclusivity is by whole storage: two disjoint parts of one array cannot be passed to one call if either is lent exclusively. A slice made before a loan is dead after it even if the loan wrote elsewhere. There is no unit type, so a function called only to write storage still returns a value and its caller must bind it. One function has one signature, so an unannotated function cannot serve two types. An unused parameter needs a type. Suites share a build directory and the driver suite inspects it, so do not run `ctest` in parallel within one tree.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index and slice bounds are dynamic and nothing eliminates them. The slice freeze is lexical and rejects some safe programs. A buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. The validator's sweeps are bounded but their number can grow with deeply irreducible graphs. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: give Windows a native driver, or state that Windows stays interpreter-only. Also move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
2. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
3. Add bounded evidence replay before removing any check.
4. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.
5. Allow disjoint parts of one storage in one call, through a splitting operation the validator can prove. Decide on a unit type first.
