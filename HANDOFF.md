# Erydan Resource Composition Core · 2026-12-24

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## In progress: Native Generic and Module Core (0.6.0)

**Not finished and not qualified.** Uncommitted work on top of d394b88. Where the sections below disagree with this one, they describe 0.5.0.

In place: modules (`import`, `pub`, `name::item`), `generic fn` with bounded monomorphization, EryIR 8 with independent validation of module rules (compiler/ir/graph.c, rules.c), sized program storage, interpreter and C backend changes, the confined loader (driver/modules.c), inspection v5 with source revisions, tests/conformance/modules.c, tests/differential/modules.cmake, benchmarks/scale.c, ADR 018 and docs/language/modules.md.

Ran, on host and target macOS 26 x86_64 with Clang, Release only:

* The earlier suites passed after the storage and EryIR changes. Qualified names, E234 and the driver (main.c, inspect.c, modules.c) changed afterwards. Since then only `modules`, `modules_native` and the comparison below ran, so **run everything again**, `protocol` and `driver` first.
* `observe_tool`, 120,000 source mutations against d394b88: 2 lines differ, both malformed `name::` sources now E234 instead of E102 or E202. The EryIR part was not compared.
* `bench_scale`, one sample each, while another job was running, so the times are only indicative: 970 lines: compile 1.0 ms, emit 3.1 ms, 7 instances, 250 kB of C, peak 2.9 MiB. 9,597 lines: 11 ms, 31 ms, 29 instances, 2.7 MB, 10 MiB. 95,881 lines: 84 ms, 481 ms, 253 instances, 29 MB, 79 MiB.

Remaining, in order:

1. Full Release suites, then Debug with ASan and UBSan (never run for this change).
2. tests/defects.cmake: 15 module and instance defects were added and earlier ones adapted to the new text. The run was stopped before it reported anything.
3. schemas/inspect.v5.json and schemas/diagnostic.v2.json. Both formats are emitted and have no schema yet.
4. README.md, benchmarks/README.md and results.md, and the rest of this file (entry points, compatibility, evidence, risks).
5. Boundary tests on both sides of the program totals in ery.h (functions, instructions, blocks, slots, operands, generic functions, names), and known SHA-256 vectors.
6. Comparison with d394b88 on the existing benchmarks. The 5% requirement is unverified. Native build time and size of the scaling programs.
7. GCC, Linux and arm64: nothing was run or compiled. The Linux-only oom suite has not run.
8. Review wording of the other documents against the final behavior.

File size review: no changed or new C file passes 1,000 lines. Over 700: tests/conformance/infer.c, types.c, flow.c and resource.c, changed mainly for the new table storage, each still one subject.

## Entry points

`build-release/erydan run examples/composition/table.ery --json` and `build-release/erydan build examples/composition/table.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags. `erydan inspect FILE --json --schema 4` prints inferred types and access modes.

The language has integers of 8 to 64 bits, signed and unsigned, `bool`, structs, enums, checked and wrapping arithmetic, bitwise operators, shifts, checked `cast`, `sizeof` and `alignof`, typed fixed arrays, typed region buffers, owned buffers that move between functions, structs that own buffers, read-only typed slices, slice parameters that are shared or lent exclusively for one call, also over disjoint ranges of one storage, `let mut`, `if`, `while`, `return`, calls to earlier functions, functions that return nothing and function headers whose types are optional. Rules: docs/language/grammar.md, semantics.md and memory.md. No recursion, floating point, generics, named mutable slices, owners in elements, moves out of a field, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 7 (docs/internals/ir.md), compiler/frontend/owner.c holds the rules of moves, apart.c those of disjoint ranges and compiler/semantic/infer.c decides open types. compiler/ir/layout.c computes sizes and offsets. The validator, compiler/ir/validate.c with rules.c, flow.c and separate.c, gates the interpreter and C emitter. docs/architecture.md says which file owns what.

## Last change: structs that own buffers and loans of disjoint ranges, version 0.5.0

Decisions are in docs/adr/017-composition.md.

* A struct field may be `own T[]`. A struct with such a field, or with an owning struct in it, is an owner as a whole: constructed complete, moved with `move`, returned, passed to a parameter that takes it, and released once, fields last declared first. Its buffers are lent, written and replaced through paths such as `q.inner.body[..]`. Fields that own nothing are copied out.
* Moving a part is E229. Reading a field of an owner that has no name is E208. An owning struct declared without a value is E221.
* One call may be lent several ranges of one storage if their bounds, as sums of names and numbers, show that they cannot overlap. Everything else stays E223. There is no run-time check for it.
* EryIR 7: EXTRACT and REPLACE, field type `BUFFER + t`, and MOVE, REFILL, DROP and the element accesses on owning structs. The validator finds out from EryIR alone which types own, which buffer an instruction means, who owns what on every edge and which ranges are separate. EryIR has nowhere to claim any of it.
* Inspection v4 is new and must be asked for. v1 to v3 are unchanged. Asked about a signature that they cannot state, v2 and v3 answer E013.
* The parser had 1,054 lines in one file and the validator 787. Both are divided by responsibility, as are the C emitter and the interpreter. AGENTS.md has rules for ownership of data between subsystems, dependencies and file size, and docs/architecture.md says who owns what.
* The path conditions of the validator check uses while they follow the graph, in one pass instead of two.
* New suites `compose`, `hostile`, `separate` and `compose_native`, new kernels `parcel` and `split`, and tests/defects.cmake, which plants 41 defects and is run by hand.

Files over 700 lines, as the review rule asks: tests/conformance/flow.c (872) and tests/differential/compose.c (716) were changed and have one responsibility each, a graph model and a program generator. tests/conformance/infer.c (942) changed in one line. tests/conformance/types.c, tests/conformance/resource.c and tests/differential/resource.c were not touched, nor was tests/differential/typed.c, which has 1,448 lines and must be divided, or approved by a maintainer, before its next change.

Measurements are in benchmarks/results.md.

## Compatibility

Every program accepted before this change is still accepted, with the same result, traps, fuel consumption and byte-identical C. Programs with an `own T[]` field were E202 or E221 and programs with two loans of one storage E223. Some of them are now accepted. No name became reserved.

Codes E213 to E217 and E403 to E406 belong to the Memory Core, E218 to E222 and E407 to E409 to the Type & Data Core, E223 to E225 to inference and loans, E226 to E228 and E013 to the Resource Core, E229 to this one. Build tools against EryIR must handle IR 7. It requires `target` to be 0 in an element access that does not name an owning struct, where IR 6 ignored it. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates once passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

For this change:

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then nineteen suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 20,000 generated programs with owning structs agreed between an independent evaluator with its own ownership rules and the interpreter: 8,080 values, 6,936 traps, 4,984 refused, 259,620 injected allocation failures, and the order of every release. The suite repeats 10,000 and runs 24 natively at `-O0` and `-O2`.
* Separation: on 1,000,000 random calls the parser and the validator accepted exactly the 268,215 that an independent model accepts, 38,246 of them through a third range, and no accepted call lent an element twice for any small value of its variables.
* Ownership model: the validator agreed with the path-state model on 2,000,000 random graphs with four seeds.
* One pass instead of two in the path conditions: over 1,553,000 functions from random graphs, mutated EryIR and the control and resource suites, a scratch build also ran the two-pass form and got the same verdict and facts. For every accepted function it walked each block again from its stored facts and compared every edge, so the accepted facts are shown to hold without relying on the order of visits. That build is not in the repository.
* Planted defects: 41 in the new rules, one at a time. Each was noticed by a suite. The first run missed five, which led to new tests: a load of the same slot in another block, a window of a window, windows that a REPLACE makes stale, the element type of a member, and a copy of an owning member.
* Old against new, compared with 7bd6448: 400,000 source mutations over all earlier examples and kernels gave identical verdicts, codes, spans, results and C. Of 400,000 mutations of EryIR, 1,896 that the old build accepted are now refused, all of them for a `target` that IR 7 requires to be 0. A build without that rule gave identical lines for all 400,000.
* Memcheck: 3,000 mutations, 200 generated programs with 2,630 allocation failures and the `compose` suite, no error and no leak.
* Host Ubuntu 24 x86_64, target Linux arm64 under user-mode emulation, not on hardware: core, control, memory, resource, types, compose, hostile, flow, infer, separate (20,000 calls), mutate (16,000 cases) and 2,000 generated programs in the interpreter. 60 generated programs and the three composition examples, cross-compiled at `-O2`, matched their expectations. The driver, the CLI script, oom and the native suites were not run there.
* Performance against 7bd6448: benchmarks/results.md. No compilation or command is slower by more than 1%. Three interpreter workloads with GCC are 5% to 8% slower with equal instruction counts, and equal when the code is aligned. The smallest takes 3 nanoseconds more to prepare.
* Hosted CI runs Ubuntu 24 x86_64 and macOS 15 arm64, each in Release and with sanitizers. The jobs of the commit are the record of what ran there.
* Not run: macOS on any architecture, Linux arm64 hardware, Windows, coverage-guided fuzzing, model checking.

For version 0.4 and not repeated since:

* 60,000 generated programs with owned buffers and 1,800,000 graphs agreed with their models.

For version 0.3 and not repeated since:

* Hosted CI passed on Ubuntu 24 x86_64 in Release and with sanitizers, and on macOS 15 arm64 in Release. The macOS sanitizer job passed for the same source on its pull request. On the main branch that job was cancelled before it ran. Nothing has run on macOS x86_64 since before version 0.3, and hosted CI has no job for it.

For the Type & Data Core:

* Exhaustive in native code: only the 8-bit combinations that do not trap, with shift counts 0 to 7. Native traps are sampled. The suites repeat this on every run.

## Risks and limits

Ownership is whole and static, for a struct as for a buffer: no field can be moved out or exchanged, only replaced, and a struct cannot be lent as a whole. An owner moved on one branch cannot be used after the join, a buffer moved in a loop must be replaced in the same iteration, and a part of a buffer cannot be moved. A replaced buffer counts against the budget until the new one exists. The place of release is visible in EryIR and not in the source. Reported spans of a release are those of the statement that causes it. Released memory is not cleared. A function that takes a buffer only to release it needs `own T[]`. A trap in a native program finds its buffers through a table that the emitter maintains and nothing proves.

Disjoint ranges are accepted only when sums of names and numbers prove them. A condition such as `if i < j` proves nothing, a product or `len` must be given a name to stand in both bounds, and slices of named slices never qualify. A slice made before a loan is dead after it even if the loan wrote elsewhere. One function has one signature, so an unannotated function cannot serve two types. An unused parameter gets its type from a caller and needs one written only if no caller decides it. So does a parameter whose uses fit several integer widths. Numbers without a suffix are `u64` and do not adapt. A field read of an open type needs the field name to belong to one struct. Suites share a build directory and the driver suite inspects it, so do not run `ctest` in parallel within one tree.

While a binding or function is named like a literal ending, such as `u8` or `x10`, the literals `1u8` and `0x10` read as a number and that name. This is almost always a compile error in new code, but `let u8=2 let x=1u8` is accepted with its earlier meaning. Linux and macOS are the primary platforms. Windows is outside hosted CI.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index, slice, arithmetic and conversion checks are dynamic and nothing eliminates them. Structs cannot hold arrays, region buffers or slices and cannot be elements. A struct in the interpreter takes eight bytes per scalar member. The slice freeze is lexical and rejects some safe programs. A region buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays and struct values live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. Clang reports a self-comparison warning when a program compares an immutable binding with itself; the build succeeds and the result is unaffected. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: decide whether macOS x86_64 and Linux arm64 hardware need hosted jobs or leave the list of primary targets. Neither has evidence for this version beyond emulation of the second.
2. Close the interpreter regressions of the Type & Data Core: frame setup classifies each instruction on every run, and calls test for struct values.
3. Move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
4. Arrays of structs and tagged unions, once element access has a rule for aggregates. Owners in elements need a rule for moving one of them first.
5. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
6. Add bounded evidence replay before removing any check.
7. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.

## Native platform design

docs/design/native/ proposes how to reach the GPU, display and windows of Linux and macOS from Erydan and how to emit machine code without a C compiler. Nothing in it is implemented or accepted. It changes no backlog item until a maintainer makes the decisions listed there. Platform facts in it were checked against public documentation only: nothing was built or run for it.

## Experimental AMD64 lowering

See [backend limits](docs/internals/backend.md#experimental-amd64-leaf).
Run `build-release/x64_test` to inspect fixture assembly. The x64_selection
suite checks acceptance and reference values. On native x86_64 macOS and
Linux, x64_native assembles the fixtures and checks the full return words.
Next define a trap result convention preserving codes and spans before
adding checked operations. Register reuse and matched timing remain open.
