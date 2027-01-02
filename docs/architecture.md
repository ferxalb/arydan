# Architecture

A program is one source file, or a root file and the modules it imports. The driver owns file acquisition, protocol and command selection. compiler/compile.c takes the sources in memory, has the frontend build the program in tables that grow with it, copies the result into one allocation of exactly its size and publishes an opaque Program only after that copy passes validation. The caller owns release. No per-node allocation and no pointer to a source survives compile.

For one call of `parse` the frontend keeps what spans modules (`Frontend`: name identities, the items of each module, generic functions and instances) and, for the module being read, a `Parser`. An instance is read by a parser of its own while its caller waits.

compiler/frontend scans UTF-8 bytes, interns names by spelling and performs type inference, scope, ownership, definite-initialization and reachability checks while lowering in declaration order. compiler/semantic resolves declared functions and holds the [type solver](internals/frontend.md#inference). Local scope maps interned names to a register or a slot. Source types are the fixed-width integers, `bool`, declared structs and enums, structs that own buffers, owning storage, independently owned buffers, read-only slices and exclusive slices. compiler/ir/layout.c is the one source of sizes and offsets. Direct lowering avoids materializing a tree. A function is read once, or again when its body shows that a parameter without a type [takes ownership](internals/frontend.md#owners-and-functions-that-return-nothing). Exactly one block is open at a time and forward branch targets are patched. Names are interned through an open-addressing index keyed by FNV-1a, at most half full: one for each file, of at most 2,048 names, and one for the program, of at most 65,536, which gives equal names one identity across modules. A lossless syntax tree becomes relevant for round-trip edits.

[Validated EryIR](internals/ir.md) feeds an independent interpreter, the [C emitter](internals/backend.md), the [WebAssembly emitter](internals/wasm.md) and the [native backend](internals/native.md). The native backend generates machine code for Linux x86_64, macOS x86_64 and macOS arm64. None requires parser state. The POSIX adapter runs the configured C compiler, or, when native output requires linking, the configured linker. Region and owned buffers are the only run-time allocations: the interpreter manages its own, emitted C carries a few static functions for it, and a native program a fixed runtime of its own. No Erydan optimizer over EryIR, external IR reader, runtime library, verification engine or persistent query service exists. compile also allocates the validator workspace, sized to the program, and frees it before returning. The interpreter allocates one frame sized to the program and keeps a return stack of 64 entries, the depth that validation allows. New passes must revalidate outputs and preserve ordered traces. Add modules when concrete dependencies arise.

## What is written in Erydan

Erydan is moving into Erydan, one part after another, and C is what it moves away from.

| Part | Language |
| --- | --- |
| the standard library, compiler/std | Erydan, over a few operations of EryIR that only the library can name |
| tools of the repository, tooling/erydan | Erydan. The first is SHA-256, and a test compares it with the tools of others |
| of the driver, SHA-256 (tooling/erydan/revision.ery), the archive of a library (archive.ery), the records of `inspect` (inspect.ery) and what a command line means (command.ery) | Erydan. The build makes verified machine code of them on x86_64 Linux and macOS, and C elsewhere ([ADR 031](adr/031-erydan-in-erydan.md)) |
| of the compiler, every byte of a WebAssembly module and its check (tooling/erydan/wasm_*.ery) | Erydan, made in the same way. The tables it reads and its memory are C ([WebAssembly](internals/wasm.md)) |
| the rest of the compiler and driver, and the interpreter | C17 |

The build turns the library into bytes of the compiler, and a program compiles the modules that it imports like its own. So the library passes the same validator and witness as any program. A C17 compiler is still all that a fresh clone needs, and nothing depends on an Erydan that was built before: `stage` (tooling/stage.c), which is the compiler as a library, makes the parts of the driver while it is built: an object and a header, or C.

## Subsystems

Each subsystem owns its data alone. "Writes" names everyone who may change it.

| Subsystem | Owns | Writes | Lives | Interface |
| --- | --- | --- | --- | --- |
| driver | arguments, paths, the sources of the modules (`Loaded`), JSON output, child processes | driver | one command | the command line, [JSON schemas](../schemas) |
| compile.c | the program allocation, the order of the stages | see `IR` below | until `release` | include/erydan/ery.h |
| compiler/std | the source of the standard library, which the build turns into bytes of the compiler | nobody | the compiler | library.h, `standard_source` |
| compiler/frontend | tokens, scope, bindings, owners and loans in the source (`Parser`); names, module items, generics and instances (`Frontend`) | frontend | one call of `parse` | parser.h, program.h, `parse` in internal.h |
| compiler/semantic | variables and constraints of inference (`Types`) | the solver, on calls from the frontend | inside `Parser` | infer.h |
| compiler/ir | the program form (`IR`), type facts, layout, the verdict on both | the frontend writes `IR` until `parse` returns, then nobody | the program allocation | internal.h |
| validator, in compiler/ir | dataflow states and origins (`Flow`) | validator | one call of `validate` | validator.h, `validate` in internal.h |
| interpreter | registers, slots, buffers and fuel of a run (`Machine`) | interpreter | one run | machine.h, `evaluate`, `evaluate_with`, `evaluate_granted` |
| standard streams of a run in the interpreter | what they are (`Host`) | the caller, which for the driver is driver/streams.c | one run | `Host` in include/erydan/ery.h |
| arguments and files of a run in the interpreter | what they are (`Grants`, `Files`) | the caller, which for the driver is driver/streams.c and files.c | one run | `Grants` in include/erydan/ery.h |
| sockets and the clock of a run in the interpreter | the places and which byte each belongs to (`Machine`). What a socket is (`Net`) is the caller's, which for the driver is driver/network.c | interpreter, and the caller for its own | one run | `Net` in include/erydan/ery.h |
| compiler/backend/c | nothing beyond its position in the output (`Unit`) | backend | one call of `emit_c` | emitter.h, `emit_c` |
| compiler/backend/wasm, tooling/erydan/wasm_*.ery | the table of each function and the bytes of the module (`Unit`). The object is the caller's once it is returned | backend | one call of `emit_wasm`; the object until `free_object` | unit.h and wasm.h, `emit_wasm` |
| compiler/backend/x64.c | register selection for a leaf | backend | one call of `emit_x64_body` | `emit_x64_body` |
| compiler/backend/native | the targets; places, frames and machine instructions of one function (`Work`, `Selection`); text, links and object of a program (`Code`, `Object`) | native backend. The object is the caller's once it is returned | one function, one call of `emit_native`; the object until `free_object` | native.h, `emit_native`, `find_target` |
| compiler/backend/native/x64 | the convention, encodings and the runtimes of x86-64 | its files | as above | x64.h, build.h, and the functions that native.h declares for it |
| compiler/backend/check | terms, machine state, the model of memory and the verdict on code, object and image (`Witness`) | witness | one call of `emit_native`, `emit_program` or `matches_object` | check.h |
| a library for C | nothing. The state of a call lies in the frame of its entry, and exports and header are computed from EryIR | nobody | one call | `emit_library`, `emit_header` in include/erydan/ery.h |
| runtime of a native program | the arena, records, counters and mappings | its own routines, which the entry and generated code call | from the first buffer to the end of the process | the [contracts](internals/native.md#contracts) |

| kept builds | the files under `build/`, marked by `build/.erydan` and named by the digest of what they depend on | driver/cache.c | until `ery clean` | cache.h |
| an installation | the files under a prefix, named by `share/erydan/.installed-manifest` | tooling/install.sh, which `ery update` runs | until `--uninstall` | the manifest |

### Authoritative representations

| Fact | Kept in | Everyone else |
| --- | --- | --- |
| spelling and position | the source bytes of each module | EryIR holds spans |
| the edition of a module | `Dialect`, given by the caller of `compile_as` for each source | the parser asks for it. EryIR does not have it |
| that text is UTF-8 | the frontend's bindings and the checks that it places | EryIR has bytes. No stage relies on more |
| the type of a number without a suffix | the solver's cell for it, for one reading | EryIR gets it when the unit has been read |
| how much of the program a reading may undo | the counts in `Mark`, taken by the reader of a module or function before it starts | nobody keeps one after the reading |
| that no page of the stack is passed untouched | the prologue's bytes | the generator writes it, the witness measures the gap for itself |
| what a module declares and imports | the frontend's item lists while reading; `Module`, `Function` and `Type` in EryIR | the validator proves the rules for calls again from EryIR |
| which instance a set of types has | the frontend's instance table | EryIR holds only the functions |
| the SHA-256 revision of a source | computed by the driver from the bytes compiled | stored nowhere |
| the type of a value | the solver while the file is read, then `Inst.type` and `Inst.elem` | open types are never seen outside the frontend |
| size, offset, place of a member or buffer | `layout.c`, computed from the type table | each stage computes its own `Layout` and stores none in EryIR |
| whether a struct owns something | the fields of its declaration | asked through `is_owner` |
| what a copy of many bytes does | the contract of PUT_BYTES in ir.md | the interpreter and emitted C use `memcpy` after the check. native/x64/bulk.c and check/bulk.c each have the bytes of native code, and no register or length in them varies |
| who owns a buffer at a point | the instructions that make, move and drop it | the parser tracks it to place them, the validator proves it, the engines carry it out, the witness follows it in native code |
| that two loans are separate | the instructions that compute their bounds | proven by the parser, the validator and the witness, recorded nowhere |
| which checks, reads and calls native code leaves out | the claim that native/carry.c fills while a function is made | the witness shows each again and refuses it otherwise |
| which value lies in which register | the allocator's table while a function is made | the witness takes it as a claim and checks each use of it against the bytes |
| how many values a type has and where a part lies | `layout.c` counts leaves and buffers | native/parts.c numbers them for the generator, check/parts.c for the witness, each from the type table |
| which streams, arguments and files a program can reach | the operations for them in EryIR | `uses_streams`, `uses_effect` and those that ask what `main` reaches look for them. The witness looks for itself before it accepts a runtime. Nothing records it |
| what a name of a file is | the [contract](language/files.md#files) and the limit in ery.h | the interpreter, the emitted C and the native runtime each check it before the host is asked |
| which sockets there are and which byte each belongs to | the table of places of each engine | the program has only the byte, whose value says nothing. Drop and leave ask the table |
| what a library exports | the public functions of the root module in EryIR | native/library.c and check/library.c each decide it, the driver prints the names in the object's order |
| how a process ends | `Mode`, a parameter of `emit_c`, `emit_native` and the check of an object, with the statuses in ery.h | the C and both forms of a runtime follow it, the witness requires it |
| which buffers a running native program holds | the records of its runtime | generated code keeps addresses and no record |
| the machine code of a function | the bytes of the text | the witness decodes them. It never sees the instructions they came from |
| what a target is | one entry of native/target.c | asked through `find_target`, never derived from the host |
| the signature of a function | its PARAM instructions and result type | inspection reads them |

### Inside the larger subsystems

| File | Responsibility |
| --- | --- |
| frontend/lexer.c, lower.c | tokens, numbers, byte literals and import lines, blocks and slots |
| frontend/link.c, scope.c, generic.c | the order of the modules, names as a module sees them, generic functions and their instances |
| frontend/head.c, edition.c | which edition a module has and what it imports, statements and items of the [2026 edition](language/edition.md) |
| frontend/method.c, template.c, serve.c | calls behind a dot and with names, text with values in it, routes and models of [applications](language/web.md) |
| frontend/parser.c, function.c, statement.c, types.c, storage.c | the file, a function and its readings, statements and joins, declarations, storage initializers |
| frontend/expr.c, access.c, call.c | operators and literals, what a name with fields and subscripts means, calls and their loans |
| frontend/owner.c, apart.c | moves, replacement and release, which slices of a call are separate |
| ir/validate.c, rules.c | tables, order and limits, each instruction by itself |
| ir/graph.c, arena.c, streams.c | imports and identities, where the tables live, which streams, arguments, files and sockets a program can reach |
| driver/main.c, command.c, modules.c, inspect.c, sha256.c, posix.c, streams.c, files.c, network.c, archive.c | commands, what a command line asks for, module files, observations, revisions, the C compiler and the linker, a run with `--app` and its streams, its files, its sockets, the archive of a library |
| driver/develop.c, act.c, human.c | the commands for [projects](projects.md), building and running for both kinds of commands, errors for people |
| driver/project.c, cache.c, start.c, format.c | the manifest and new projects, kept builds and what `clean` may remove, programs with a deadline, the comparison before a file is replaced |
| driver/update.c, release.c, minisign.c, ed25519.c, digest64.c | the steps of `ery update`, the index of a release, the format of a signature, the check on the curve, SHA-512 and BLAKE2b |
| driver/identity.c | the version, the keys of releases and where they are. The build gives the first two, by cmake/identity.cmake |
| ir/flow.c, separate.c | what depends on paths, what one call may reach twice |
| interpreter/eval.c, owning.c, host.c, access.c, network.c | the frame and dispatch loop, instructions on structs that own buffers, operations on streams, on arguments and files, on sockets and the clock |
| backend/native/native.c, target.c, profile.c, elf.c, macho.c | the order of the stages and their workspace, targets, what is refused, the object file of each system |
| backend/native/parts.c | what values registers and slots are, and what each instruction reads, writes and copies |
| backend/native/live.c, allocate.c | what needs a place and for how long, which place |
| backend/native/inline.c | the program without calls of short functions, for the generator |
| backend/native/turn.c, x64/steady.c | where the condition of a loop stands, which constants a loop keeps in registers |
| backend/native/orders.c, facts.c, carry.c | the order of values in a block, what each instruction shows and makes unnecessary, what holds from one block to the next |
| backend/native/reciprocal.c | the multiplier that divides by a constant |
| backend/native/x64/select.c, encode.c | scalar operations and control flow, and the bytes of all instructions |
| backend/native/x64/call.c, storage.c | how functions begin, end and call, storage with structs and owners |
| backend/native/x64/runtime.c, memory.c, host.c, access.c, network.c | the runtime of programs without and with buffers, the same with streams or as applications, and those with arguments, files or sockets |
| backend/native/x64/linked.c | how a program for Linux starts that has the C library, as `std::netx` needs |
| backend/native/x64/kept.c | the mappings that a runtime of Linux keeps for the next request |
| backend/native/x64/darwin.c, queue.c | what a runtime asks libSystem for instead of the kernel of Linux, and its wait with a kqueue |
| backend/native/arm64/encode.c, bulk.c, export.c | the selected operations as instructions of ARM64, the operations on bytes, the entries of a library |
| backend/native/arm64/runtime.c, kept.c, access.c, network.c | the runtime for macOS there: buffers and streams, mappings that are kept, arguments and files, sockets. host_source.c is their source in C, for the reader |
| backend/native/library.c, x64/library.c | what a library exports and its header, and the entries for C with their runtime |
| backend/check/witness.c, decode.c, machine.c | blocks and edges, bytes to instructions, what each instruction does |
| backend/check/meaning.c, storage.c | what each operation of EryIR means, for scalars and calls, and for storage, structs and owners |
| backend/check/decode_arm64.c, machine_arm64.c | the same for ARM64: bytes to instructions, and what each does |
| backend/check/inline.c | the program without calls of short functions, as the witness reads it |
| backend/check/facts.c | why a check or a read may be missing: orders, known elements and the facts of a claim |
| backend/check/together.c | what one call reaches at once, and which region is open |
| backend/check/library.c, library_arm64.c | the entries of a library |
| backend/check/reciprocal.c | which division a multiplication is |
| backend/check/memory.c, lifetime.c | which addresses there are and where arrays lie, what is there and held at a point |
| backend/check/parts.c, term.c | the values of a function, which terms are equal |
| backend/check/runtimes.c, digest.c | the known runtimes of both systems and where the calls of a text may lead, SHA-256 |
| backend/check/object.c, macho.c | the object and the linked file, of Linux and of macOS |
| backend/check/linked.c, macho_netx.c | the linked file where something is loaded with it: programs with `std::netx` on each system, and libraries for Linux |
| backend/wasm/lower.c, emit.c, check.c | EryIR as tables, the choice of functions and the joining of a module, what the check is given |
| backend/c/emit.c, scalar.c, storage.c, runtime.c, access.c, network.c | types and control flow, arithmetic, storage and calls, the functions a program carries, those for arguments and files, those for sockets and the clock |

### Dependencies

```text
driver -> include/erydan/ery.h
frontend -> std
compile.c -> frontend -> semantic -> ir
compile.c -> interpreter -> ir
driver -> backend/c, backend/native, backend/wasm (through ery.h) -> ir
backend/x64.c -> ir
backend/native -> backend/check -> ir
```

An arrow is the only permitted direction. frontend also uses ir directly. The interpreter, the backends and the validator do not know each other or the frontend. backend/check knows nothing of backend/native: it takes bytes and a claim and gives a verdict. A header that belongs to one directory is included only there. Tests may include internal headers and write into their own copy of a program.

See [ADR 011](adr/011-foundation.md), [ADR 012](adr/012-control-flow.md), [ADR 013](adr/013-memory.md), [ADR 014](adr/014-types.md), [ADR 015](adr/015-inference.md), [ADR 016](adr/016-resources.md), [ADR 017](adr/017-composition.md), [ADR 018](adr/018-modules-and-generics.md), [ADR 019](adr/019-native-backend.md), [ADR 020](adr/020-context.md), [ADR 021](adr/021-native-memory.md), [ADR 022](adr/022-checked-optimization.md), [ADR 023](adr/023-standard-streams.md), [ADR 024](adr/024-arguments-and-files.md), [ADR 025](adr/025-sockets.md), [ADR 026](adr/026-c-libraries.md), [ADR 027](adr/027-bulk-bytes.md), [ADR 028](adr/028-direct-executable.md), [ADR 029](adr/029-native-macos.md), [ADR 030](adr/030-darwin-native-core.md), [ADR 034](adr/034-signed-updates.md), [ADR 035](adr/035-linked-programs-on-linux.md), [modules](language/modules.md), [memory](language/memory.md), [agent service](internals/agent-protocol.md), [verification](internals/verification.md) and [targets](internals/targets.md).
