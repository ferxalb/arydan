# Erydan Memory Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need.

## Entry points

`build-release/erydan run examples/memory/nested.ery --json` and `build-release/erydan build examples/memory/nested.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags.

The language has u64 and bool, checked arithmetic, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, calls to earlier functions, fixed arrays, `region` blocks with `alloc`, read-only slices and `u64[]` parameters. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, signed integers, mutable slices, returned storage, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 3 (docs/internals/ir.md). compiler/ir/validate.c gates the interpreter and C emitter. The new build.v1 schema describes the build record; other schemas are unchanged.

## Compatibility

`region alloc array len copy` are now reserved, and `[ ] ..` are tokens. New codes: E213 to E217 and E403 to E406. `erydan build` now optimizes by default. The interpreter budget also charges one unit per zeroed, copied or allocated element. The CMake floor is 4.5. The version string is still 0.2.0.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

* Host and target macOS 26 x86_64, Apple Clang: `cmake -P tooling/gates.cmake` passed in fresh trees. Publication check, then six suites in Release and in Debug with ASan and UBSan, strict C17 warnings as errors.
* Memory differential: 4,000 generated programs agreed between an independent evaluator and the interpreter, with 4,726 injected allocation failures. 24 of them and the memory examples also agreed natively at `-O0` and `-O2`, with ASan and UBSan and release counting in the sanitizer gate.
* Cross builds, compiled and linked but never executed: macOS arm64, Linux x86_64 and arm64, Windows x86_64 (MinGW ABI), covering the CLI without its native driver, the test programs and one emitted region program. No MSVC or GCC build was run. Hosted CI has not run. The Windows native driver still reports E502.
* Not run: leak detector, fuzzing beyond the fixed seeds in the tests, model checking.
* Benchmarks: benchmarks/results.md, one host.

## Risks and limits

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. No leak detector runs on macOS; release is checked by counting. Index and slice bounds are dynamic and nothing eliminates them. The slice freeze is lexical and rejects some safe programs. A buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays live on the C stack. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, linear interning, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task** — run hosted CI and fix any GCC or MSVC findings, with leak detection on Linux. Confirm that the runners provide the required CMake, or install a pinned one.
2. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
3. Let a callee write caller storage through an exclusive, call-scoped loan, with overlap rejection in the validator.
4. Add bounded evidence replay before removing any check.
5. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.
