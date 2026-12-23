# Erydan Type & Data Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Entry points

`build-release/erydan run examples/types/crc32.ery --json` and `build-release/erydan build examples/types/crc32.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags.

The language has integers of 8 to 64 bits, signed and unsigned, `bool`, structs, enums, checked and wrapping arithmetic, bitwise operators, shifts, checked `cast`, `sizeof` and `alignof`, typed fixed arrays, typed region buffers, read-only typed slices, `let mut`, `if`, `while`, `return` and calls to earlier functions. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, floating point, mutable slices, returned storage, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 4 (docs/internals/ir.md). compiler/ir/layout.c computes sizes and offsets. compiler/ir/validate.c gates the interpreter and C emitter.

## Last change: Type & Data Core

See ADR 014. A program that uses none of the new features keeps its verdict, result, traps, fuel consumption and emitted C. Its interpreter and front-end speed changed: see below. A number written directly before a name in use, as in `5u64(3)`, still ends before the name: see docs/language/grammar.md#numbers. Without that rule such a program was rejected or returned a different value.

## Compatibility

No name became reserved. `& | ^ ~ . << >> ::` are new tokens. Suffixed, `0x` and `0b` numbers are new literals. Codes E218 to E222 and E407 to E409 are new. The message of E202 changed. Some previously rejected sources are now accepted, and others are rejected with a different code or at a later byte. Build tools against EryIR must handle IR 4: an instruction has an element byte that storage, comparisons, casts and stores require. The version string is still 0.2.0, which a maintainer may want to change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both, on the tree that has the five review fixes. Publication check, then twelve suites in Release and in Debug with ASan, UBSan and leak detection.
* Exhaustive in the interpreter: every u8 and i8 operand pair of the binary operators, trapping pairs included, shift counts 0 to 11 and the unary operators. Exhaustive in native code: only the combinations that do not trap, with shift counts 0 to 7. Native traps are sampled by 23 fixed programs and by the generated ones. The oracle computes in sign and magnitude.
* Differential: 20,000 generated typed programs agreed between their own evaluator and the interpreter. None of the 10,000 built to be safe traps, which the generator now enforces. 14 of the others read an empty slice. 200 of them per compiler, the sweeps and the typed examples ran natively through the driver and as `-O2` emitted C with ASan and UBSan.
* Mutation: 100,000 source and 100,000 EryIR cases over the typed examples per run, under sanitizers, with no finding.
* Memcheck: no error and no leak in the core, control, memory and types suites, 100,000 EryIR mutations and 20,000 source mutations. The mutation harness before the review fixes read uninitialized table records. It now clears them in its seeds. The compiler still leaves them unwritten, so its allocation cost is unchanged.
* Old against new, compared with the compiler before this change: 400,000 source mutations, of which it accepted 86,552, and 400,000 generated programs that write numbers against names, of which it accepted 334,686. Every accepted one gave the same result or trap span and the same emitted C. Before the review fixes 141,026 of the generated ones were rejected and 4,921 changed their result, trap or emitted C. 60 of them were also built by both drivers and printed the same output.
* Performance against the previous release: benchmarks/results.md. Lexing, compilation and emission are level or faster except one Clang case at 1.055. The target of no regression beyond 5% is not met for `literal/eval` (1.21), `small/eval` (1.17), `calls/eval` (1.08), `nested/eval` (1.07), `copies/eval` (1.05) and, with Clang, `terms/validate` (1.09), `nested/validate` (1.07) and `small/parse` (1.06).
* Performance of the review fixes against the tree before them, 21 paired samples per case: lexing is 7 to 18% faster with GCC and 1 to 5% faster with Clang. No case is more than 5% slower; the largest ratio is 1.045, `names/validate` with Clang, in code the fixes do not touch. A source made only of suffixed literals compiles 6 to 9% slower, about 5 ns per literal. Binary size and allocations are unchanged.
* Size: the stripped `erydan` binary grew about 48% (GCC 67,800 to 100,568 bytes, Clang 59,952 to 88,632) and its code section about 70%. Peak heap of a small compile rose from 175,584 to 190,504 bytes.
* Hosted CI on commits dbca597 and a81df11: Ubuntu 24 x86_64 passed in Release and with sanitizers. macOS 15 arm64 has no result: no hosted runner accepted the jobs on the first and they were cancelled on the second. The review fixes have no hosted run yet. On dbca597 Windows failed to build three test files under MSVC (tests/conformance/types.c, tests/differential/typed.c and reference.c); the library and `erydan` built. The Windows job has since been removed at the maintainer's request.
* Not run for this change: macOS, Windows tests, Linux arm64, macOS x86_64, coverage-guided fuzzing, model checking.

## Risks and limits

While a binding or function is named like a literal ending, such as `u8` or `x10`, the literals `1u8` and `0x10` read as a number and that name. This is almost always a compile error in new code, but `let u8=2 let x=1u8` is accepted with its earlier meaning. Linux and macOS are the primary platforms. Windows is outside hosted CI.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index, slice, arithmetic and conversion checks are dynamic and nothing eliminates them. Structs cannot hold storage and cannot be array elements. A struct in the interpreter takes eight bytes per scalar member. The slice freeze is lexical and rejects some safe programs. A buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays and struct values live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. Clang reports a self-comparison warning when a program compares an immutable binding with itself; the build succeeds and the result is unaffected. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: get a hosted macOS result for this change.
2. Close the remaining interpreter regressions: frame setup classifies each instruction on every run, and calls test for struct values.
3. Move the checkout action to a release that runs on the current action runtime.
4. Let a callee write caller storage through an exclusive, call-scoped loan, with overlap rejection in the validator.
5. Arrays of structs and tagged unions, once element access has a rule for aggregates.
6. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
7. Add bounded evidence replay before removing any check.
