# Erydan Inference and Ownership Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Entry points

`build-release/erydan run examples/types/loans.ery --json` and `build-release/erydan build examples/types/loans.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags. `erydan inspect FILE --json --schema 2` prints inferred types and access modes.

The language has integers of 8 to 64 bits, signed and unsigned, `bool`, structs, enums, checked and wrapping arithmetic, bitwise operators, shifts, checked `cast`, `sizeof` and `alignof`, typed fixed arrays, typed region buffers, read-only typed slices, slice parameters that are shared or lent exclusively for one call, `let mut`, `if`, `while`, `return`, calls to earlier functions and function headers whose types are optional. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, floating point, generics, named mutable slices, returned storage, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 5 (docs/internals/ir.md) and compiler/semantic/infer.c decides open types. compiler/ir/layout.c computes sizes and offsets. compiler/ir/validate.c gates the interpreter and C emitter.

## Last change: inference and ownership on the Type & Data Core, version 0.3.0

Decisions are in docs/adr/015-inference.md. The Type & Data Core (ADR 014) is complete underneath.

* Inference: header types may be left out, for every type: integers of each width, `bool`, structs, enums and slices with their element type. Candidate sets with unification run inside the single parsing pass and one final sweep writes the decided types. Conflicts are E208, undecided types E224. Nothing defaults, except that `main` always returns u64.
* Exclusive loans: a parameter whose function writes it, or lends it on, borrows its caller's storage for the call. E223 rejects a loan of storage something else also uses, E225 a loan of storage the caller cannot write. The annotated form is `x: mut T[]`.
* EryIR 5: the LOAN type, the BORROW instruction and a mask of inferred header positions. The validator proves initialization, exclusivity, staleness, lifetime and element type by itself, without reading what the parser concluded.
* Inspection v2 is new and must be asked for. v1 is unchanged and stays the default.
* New suite `infer`. The flow model, the three program generators, the mutation harness, `observe_tool` and the memory suites cover loans and unannotated headers. New kernel `lend` and new core_bench workloads `open`, `loans` and `lend`.

An earlier commit on this branch held this design for `u64` only, with codes E218 to E220, EryIR 4 and ADR 014. It was never released. Those numbers belong to the Type & Data Core, and E223 to E225, EryIR 5 and ADR 015 replaced them.

Measurements are in benchmarks/results.md.

## Compatibility

Every program accepted before this change is still accepted, with the same result, traps, fuel consumption and byte-identical C. Some rejected programs are now accepted, and some rejected headers report a different code because a missing type is no longer a syntax error. A parameter `x: T[]` stays shared and writing it is still E215.

Codes E213 to E217 and E403 to E406 belong to the Memory Core, E218 to E222 and E407 to E409 to the Type & Data Core, E223 to E225 to this one. No name became reserved in either of the last two. Build tools against EryIR must handle IR 5. A number written directly before a name in use, as in `5u64(3)`, still ends before the name: see docs/language/grammar.md#numbers. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates once passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

For this change:

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then thirteen suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 60,000 typed programs with exclusive loans, 20,000 scalar and 20,000 memory programs agreed between independent evaluators and the interpreter, with 16,288 injected allocation failures. Each was compiled again without header types, the typed ones also without a random part of them. The result was identical C, or E224 where the remaining uses leave a type open: 57,516 of 120,000 typed variants, mostly because the two generated structs share field names. The suites run part of these programs natively.
* Old against new, compared with the compiler before this change: 800,000 source mutations and 800,000 mutations of EryIR over the typed, memory and scalar examples. Every one the old build accepted, about 550,000, gave the same result, trap span and C. No verdict on EryIR that both can express changed. Rejected sources differed only where a header lacks a type.
* Validator: agreed with the path-state model on 5,400,000 random graphs. Nine planted defects in the loan rules, five of them about element types, were each caught by the infer suite, two also by the model. Two of the nine were first missed and led to new tests.
* Memcheck: core and infer suites, 28,000 mutations, 3,000 flow graphs and 300 typed programs, no error and no leak.
* Host Ubuntu 24 x86_64, target Linux arm64 under user-mode emulation, not on hardware: core, control, memory, infer, types, flow, mutate (fewer cases), the CLI script and 4,000 generated programs in the interpreter. 320 programs, cross-compiled at `-O2`, matched their expectations. The oom suite passed when linked dynamically. A static link fails it on every host, as before this change, because the allocation hooks then also catch the C library. The driver and the native suites were not run there.
* Performance against the previous release: benchmarks/results.md. Compilation is within 5%. Interpretation of every kernel is level or faster. Single validation stages are up to 15% slower by about 4 microseconds at most. The loan rules add up to 9% instructions there with GCC. The rest is mostly code placement.
* Not run before this commit: macOS on either architecture, Linux arm64 hardware, Windows, coverage-guided fuzzing, model checking. Hosted CI covers Ubuntu 24 x86_64 and macOS 15 arm64 and runs on push, so look there for its result.

For the Type & Data Core, and not repeated since:

* Exhaustive in native code: only the 8-bit combinations that do not trap, with shift counts 0 to 7. Native traps are sampled. The suites repeat this on every run.
* Hosted CI: Ubuntu 24 x86_64 passed in Release and with sanitizers. macOS 15 arm64 had no result there. Its last hosted pass was version 0.2 before typed values.

## Risks and limits

Exclusivity is by whole storage: two disjoint parts of one array cannot be passed to one call if either is lent exclusively. A slice made before a loan is dead after it even if the loan wrote elsewhere. There is no unit type, so a function called only to write storage still returns a value and its caller must bind it. One function has one signature, so an unannotated function cannot serve two types. An unused parameter needs a type, and so does one whose uses fit several integer widths. Numbers without a suffix are `u64` and do not adapt. A field read of an open type needs the field name to belong to one struct. Suites share a build directory and the driver suite inspects it, so do not run `ctest` in parallel within one tree.

While a binding or function is named like a literal ending, such as `u8` or `x10`, the literals `1u8` and `0x10` read as a number and that name. This is almost always a compile error in new code, but `let u8=2 let x=1u8` is accepted with its earlier meaning. Linux and macOS are the primary platforms. Windows is outside hosted CI.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index, slice, arithmetic and conversion checks are dynamic and nothing eliminates them. Structs cannot hold storage and cannot be array elements. A struct in the interpreter takes eight bytes per scalar member. The slice freeze is lexical and rejects some safe programs. A buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays and struct values live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. Clang reports a self-comparison warning when a program compares an immutable binding with itself; the build succeeds and the result is unaffected. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: read the hosted macOS result for this change and fix what it shows.
2. Close the interpreter regressions of the Type & Data Core: frame setup classifies each instruction on every run, and calls test for struct values.
3. Move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
4. Allow disjoint parts of one storage in one call, through a splitting operation the validator can prove. Decide on a unit type first.
5. Arrays of structs and tagged unions, once element access has a rule for aggregates.
6. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
7. Add bounded evidence replay before removing any check.
8. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.
