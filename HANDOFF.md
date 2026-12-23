# Erydan Foundation 1 · 2026-12-22

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 3.20+, a C17 compiler and Git are the only tools the gates need.

## Entry points

Try `build-release/erydan run examples/calculate.ery --json` and `build-release/erydan build examples/calculate.ery --backend c --out demo`, then run ./demo. Use a fresh destination. The nullary main result is decimal stdout. Overflow terminates with E401 and the plus byte interval. The provisional grammar supports u64, checked +, immutable bindings, earlier direct calls and typed parameters. No other arithmetic, recursion, branching, allocation, mutation, FFI or language runtime exists.

Start at include/erydan/ery.h and compiler/compile.c. The parser lowers directly into fixed arenas with interned names and one canonical type. compiler/ir/validate.c checks the register graph and expanded call budget before publication. interpreter/eval.c and compiler/backend/c/emit.c consume the same opaque handle. driver/posix.c invokes the configured host C compiler. Read docs/architecture.md, docs/security-model.md and docs/adr/011-foundation.md. Existing schemas are unchanged. Only v1 observations and diagnostics are implemented. Agent edits, formal verification, optimizer passes and artifact receipts remain designs.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md. Keep versions, local paths and machine history out of the repository.

* Host and target macOS 26 x86_64: publication check, Release and Debug ASan/UBSan gates passed. Native output of examples/calculate.ery printed 42. Strict C17 warnings are errors.
* Targets x86_64 Linux and Windows: individual objects cross-compiled and inspected, neither linked nor executed. Hosted CI has not run. Windows native build reports E502. Wasm and freestanding remain research.
* No latency or memory benchmark.

## Risks and limits

Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, fixed arena overhead, linear interning, no external IR reader, no proof of translation or artifact safety. First-error precedence can change for multiply-invalid inputs. E003 is reserved from the old runtime fuel interface. Expanded work now fails validation before execution. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task** — retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Test stale revisions, stable keys across whitespace edits, negative lookups and deterministic ordering. Leave writes disabled.
2. Use that snapshot service for lossless body edits, atomic conflict checks and crash recovery.
3. Extend EryIR with explicit multi-block control flow and join validation, then specify path-sensitive initialization, region escape and capability obligations.
4. Add bounded evidence replay and pass validation before optimizing or comparing new backends and final-byte verification profiles.
