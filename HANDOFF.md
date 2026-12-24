# Erydan Resource Core · 2026-12-24

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Entry points

`build-release/erydan run examples/resources/pipeline.ery --json` and `build-release/erydan build examples/resources/pipeline.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags. `erydan inspect FILE --json --schema 3` prints inferred types and access modes.

The language has integers of 8 to 64 bits, signed and unsigned, `bool`, structs, enums, checked and wrapping arithmetic, bitwise operators, shifts, checked `cast`, `sizeof` and `alignof`, typed fixed arrays, typed region buffers, owned buffers that move between functions, read-only typed slices, slice parameters that are shared or lent exclusively for one call, `let mut`, `if`, `while`, `return`, calls to earlier functions, functions that return nothing and function headers whose types are optional. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, floating point, generics, named mutable slices, owners in structs or elements, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 6 (docs/internals/ir.md), compiler/frontend/owner.c holds the rules of moves and compiler/semantic/infer.c decides open types. compiler/ir/layout.c computes sizes and offsets. compiler/ir/validate.c gates the interpreter and C emitter.

## Last change: owned buffers and functions that return nothing, version 0.4.0

Decisions are in docs/adr/016-resources.md.

* `own(n)` and `own(T, n)` make a zeroed buffer outside every region. `move(x)` hands it on, whole, to a binding, an argument or a result. Ownership of an unannotated parameter follows from `move` in the body. The annotation is `own T[]`, for a parameter or a result.
* Every release is placed at check time: end of scope, `return`, replacement, or the end of a branch that kept what another gave up. No run-time flag records a move.
* A function that returns no value on any path returns nothing. Only a call of such a function is a statement.
* EryIR 6: the types HEAP and UNIT and the instructions NEW, MOVE, REFILL and DROP. The validator recomputes from EryIR alone who owns what on every edge.
* New codes E226, E227, E228 and E013. Region and owned buffers share one budget and E405.
* Inspection v3 is new and must be asked for. v1 stays the default and v2 is unchanged. Asked about a signature it cannot state, v2 answers E013.
* New suites `resource` and `resource_native`. The flow model, the mutation harness, the oom suite and `core_bench` cover owned buffers. New kernel `relay`.

Measurements are in benchmarks/results.md.

## Compatibility

Every program accepted before this change is still accepted, with the same result, traps, fuel consumption and byte-identical C. Some rejected programs are now accepted, and some rejected sources report a later error, because a missing result is no longer an error by itself. No name became reserved: `own` and `move` give way to a function of that name, and bindings and types may use them. A program that called an undeclared `move` or `own` was E205 and may now get another code.

Codes E213 to E217 and E403 to E406 belong to the Memory Core, E218 to E222 and E407 to E409 to the Type & Data Core, E223 to E225 to inference and loans, E226 to E228 and E013 to this one. Build tools against EryIR must handle IR 6. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates once passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

For this change:

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then fifteen suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 60,000 generated programs with owned buffers agreed between an independent evaluator with its own ownership rules and the interpreter: 30,861 values, 4,752 traps, 24,387 refused for a use after a move or a move during a loan, and 243,542 injected allocation failures. The suite repeats 10,000 and runs 24 natively at `-O0` and `-O2`.
* Ownership model: the validator agreed with the path-state model on 1,800,000 random graphs. In the 200,000 of the default run 59,525 are valid, 17,256 of them with an owned buffer. Of about twenty planted defects in the ownership rules, one for each check, all but one were caught by the model or the resource suite. The one that was not only repeats work and changes no verdict.
* Old against new, compared with 0dfe707: 400,000 source mutations and 400,000 mutations of EryIR over all earlier examples and kernels. All 153,591 cases the old build accepted gave the same result, trap span and C. No verdict on EryIR changed. 1,379 rejected sources report another code or place, all but one of them where a missing result was the first error before.
* Memcheck: 3,000 mutations, 2,000 flow graphs and 200 generated programs with 768 allocation failures, no error and no leak.
* Host Ubuntu 24 x86_64, target Linux arm64 under user-mode emulation, not on hardware: core, control, memory, resource, infer, types, flow, mutate (16,000 cases), oom when linked dynamically, and 4,000 generated programs in the interpreter. 60 generated programs and the five resource examples, cross-compiled at `-O2`, matched their expectations. The driver, the CLI script and the native suites were not run there.
* Performance against 0dfe707: benchmarks/results.md. Compilation, interpretation and commands are within 4%. Two validator stages with GCC exceed 5%, one of them partly without explanation. A buffer passed through a call and back costs about 1 nanosecond more than in handwritten C.
* Review after the change: ownership transfer, release, cleanup after traps and the EryIR 6 rules were read again and probed with 24 further sources in a sanitizer build, eight native traps with counted releases at `-O0` and `-O2`, and 400,000 further EryIR mutations of the resource examples with Clang's sanitizers. No defect was found in the compiler, interpreter or validator. The generated ownership test returned success when the compiler accepted a program it must refuse. It now fails, shown with a planted defect.
* Hosted CI runs Ubuntu 24 x86_64 and macOS 15 arm64, each in Release and with sanitizers. The jobs of the commit are the record of what ran there.
* Not run: macOS x86_64, for which no hosted job exists, Linux arm64 hardware, Windows, coverage-guided fuzzing, model checking.

For version 0.3 and not repeated since:

* Hosted CI passed on Ubuntu 24 x86_64 in Release and with sanitizers, and on macOS 15 arm64 in Release. The macOS sanitizer job passed for the same source on its pull request. On the main branch that job was cancelled before it ran. Nothing has run on macOS x86_64 since before version 0.3, and hosted CI has no job for it.

For the Type & Data Core:

* Exhaustive in native code: only the 8-bit combinations that do not trap, with shift counts 0 to 7. Native traps are sampled. The suites repeat this on every run.

## Risks and limits

Ownership is whole and static. An owner moved on one branch cannot be used after the join, a buffer moved in a loop must be replaced in the same iteration, and a part of a buffer cannot be moved. A replaced buffer counts against the budget until the new one exists. The place of release is visible in EryIR and not in the source. Reported spans of a release are those of the statement that causes it. Released memory is not cleared. A function that takes a buffer only to release it needs `own T[]`. A trap in a native program finds its buffers through a table that the emitter maintains and nothing proves.

Exclusivity is by whole storage: two disjoint parts of one array cannot be passed to one call if either is lent exclusively. A slice made before a loan is dead after it even if the loan wrote elsewhere. One function has one signature, so an unannotated function cannot serve two types. An unused parameter gets its type from a caller and needs one written only if no caller decides it. So does a parameter whose uses fit several integer widths. Numbers without a suffix are `u64` and do not adapt. A field read of an open type needs the field name to belong to one struct. Suites share a build directory and the driver suite inspects it, so do not run `ctest` in parallel within one tree.

While a binding or function is named like a literal ending, such as `u8` or `x10`, the literals `1u8` and `0x10` read as a number and that name. This is almost always a compile error in new code, but `let u8=2 let x=1u8` is accepted with its earlier meaning. Linux and macOS are the primary platforms. Windows is outside hosted CI.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index, slice, arithmetic and conversion checks are dynamic and nothing eliminates them. Structs cannot hold storage and cannot be array elements. A struct in the interpreter takes eight bytes per scalar member. The slice freeze is lexical and rejects some safe programs. A region buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays and struct values live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. Clang reports a self-comparison warning when a program compares an immutable binding with itself; the build succeeds and the result is unaffected. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: decide whether macOS x86_64 and Linux arm64 hardware need hosted jobs or leave the list of primary targets. Neither has evidence for this version beyond emulation of the second.
2. Close the interpreter regressions of the Type & Data Core: frame setup classifies each instruction on every run, and calls test for struct values.
3. Move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
4. Allow disjoint parts of one storage in one call, through a splitting operation the validator can prove.
5. Arrays of structs and tagged unions, once element access has a rule for aggregates. Owners in structs need a rule for moving one field first.
6. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
7. Add bounded evidence replay before removing any check.
8. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.
