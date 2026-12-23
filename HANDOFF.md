# Erydan Memory Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Entry points

`build-release/erydan run examples/memory/nested.ery --json` and `build-release/erydan build examples/memory/nested.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags.

The language has u64 and bool, checked arithmetic, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, calls to earlier functions, fixed arrays, `region` blocks with `alloc`, read-only slices and `u64[]` parameters. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, signed integers, mutable slices, returned storage, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 3 (docs/internals/ir.md). compiler/ir/validate.c gates the interpreter and C emitter.

## Last change: core acceleration

No change to the language, EryIR, diagnostics, JSON protocols or emitted C.

* Validator: reverse postorder worklist, bit sets sized per function, per-owner and per-region lists, workspace sized to the program.
* Frontend: hashed name interning, running array element total, uncleared program arena and parser.
* Interpreter: one frame sized to the program, fixed return stack instead of recursion, division-free multiply check for operands below 2^32.
* Driver: wakes on compiler exit instead of polling every 10 ms.
* Fixes: the parser exported a function named `access` that replaced POSIX `access` in anything linked with the library, which crashed `bench_runner` when its work directory existed. A validator allocation failure reported E301 instead of E004. GCC rejected benchmarks/bench.c under warnings as errors.
* New tests: flow model check, allocation failure, driver behavior, multiplication boundaries, colliding names. New tools: core_bench, bench_compare, observe_tool.

Measurements are in benchmarks/results.md.

## Compatibility

`region alloc array len copy` are reserved, and `[ ] ..` are tokens. Codes E213 to E217 and E403 to E406 belong to the Memory Core. `erydan build` optimizes by default. The interpreter budget also charges one unit per zeroed, copied or allocated element. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates also passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change. The version string is still 0.2.0.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then nine suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 10,000 scalar and 10,000 memory programs agreed between independent evaluators and the interpreter, with 11,902 injected allocation failures, also under sanitizers. All 20,000 built with each compiler's driver ran as ELF x86_64 programs under a deadline and matched.
* Old against new: 400,000 source mutations and 200,000 EryIR mutations gave identical verdicts, diagnostics, results, trap spans and emitted C.
* Validator: agreed with a path-state model on 2,000,000 random graphs. The model caught four planted defects.
* Memcheck: conformance binaries and a smaller observe run reported no uninitialized read or leak.
* Hosted CI, Ubuntu 24 x86_64 with GCC: passed, nine suites in a Release build and nine in a Release build with ASan and UBSan. Native programs were built and run there.
* Hosted CI, macOS 15 arm64 with Apple Clang: the Release job passed all eight suites, including native execution. The ASan and UBSan job passed all eight on the preceding commit, which has the same C sources. On the CI provisioning commit GitHub assigned it no runner in two attempts.
* Hosted CI, Windows Server 2022 x86_64 with MSVC: built with /W4 /WX and passed seven suites. No native program is built or run there, so those suites cover the library, the CLI and interpreter results only. The native driver still reports E502.
* Hosted CI has no Clang job on Linux, and its sanitizer jobs use a Release build where the local gates use Debug.
* Not run: coverage-guided fuzzing, model checking, any other host.

## Risks and limits

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index and slice bounds are dynamic and nothing eliminates them. The slice freeze is lexical and rejects some safe programs. A buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. The validator's sweeps are bounded but their number can grow with deeply irreducible graphs. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: give Windows a native driver, or state that Windows stays interpreter-only. Also move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
2. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
3. Let a callee write caller storage through an exclusive, call-scoped loan, with overlap rejection in the validator.
4. Add bounded evidence replay before removing any check.
5. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.
