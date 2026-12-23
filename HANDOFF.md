# Erydan Computational Core · 2026-12-23

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 3.20+, a C17 compiler and Git are the only tools the gates need.

## Entry points

`build-release/erydan run examples/primes.ery --json` and `build-release/erydan build examples/primes.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination.

The language has u64 and bool, checked `+ - * / %`, integer comparisons, `!`, short-circuit `&&` and `||`, `let` and `let mut`, assignment, `if`/`else`, `while`, `return`, typed parameters and calls to earlier functions. Rules: docs/language/grammar.md and semantics.md. No recursion, signed integers, arrays, allocation, FFI or language runtime.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 2 (docs/internals/ir.md). compiler/ir/validate.c gates the interpreter and C emitter. driver/ is unchanged. Schemas are unchanged: only v1 observations and diagnostics are implemented.

## Compatibility

`mut if else while return true false` are now reserved. `*` and other new operators are no longer rejected as unsupported characters, so one conformance expectation now uses `^`. Messages for E105 and E202 were reworded. New codes: E208, E209, E210, E212, E402. E003 is now the interpreter budget. The version string is still 0.2.0.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

* Host and target macOS 26 x86_64: publication check, Release and Debug ASan/UBSan gates passed with strict C17 warnings as errors. Emitted C also passed at `-O2` under UBSan in the sanitizer build.
* Cross builds, compiled and linked but never executed: macOS arm64, Linux x86_64 and arm64, Windows x86_64 (MinGW ABI). No MSVC or GCC build was run. Hosted CI has not run. The Windows native driver still reports E502.
* Benchmarks: benchmarks/results.md, one host.

## Risks and limits

Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, fixed arena overhead, linear interning, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. Fuel is a fixed constant with no CLI option. The initialization and reachability rules ignore condition values, so some safe programs are rejected. The static call-expansion limit does not bound loops. Slots are never reused. First-error precedence can change for multiply-invalid inputs. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task** — retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Test stale revisions, stable keys across whitespace edits, negative lookups and deterministic ordering. Leave writes disabled.
2. Run hosted CI and fix any GCC or MSVC findings.
3. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery. The existing edit schema replaces a body with one expression and needs a new version for statement bodies.
4. Specify region escape and capability obligations over the CFG.
5. Add bounded evidence replay and pass validation before optimizing or comparing new backends.
