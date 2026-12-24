# Architecture

The source file is the unit of meaning. driver/main.c owns file acquisition, protocol and command selection. compiler/compile.c creates one fixed program arena and publishes an opaque Program only after parsing, inference and structural validation. The caller owns release. Parser scratch has a separate request lifetime. The arena has a fixed size and is not cleared: the parser sets every count and writes every record below it, and nothing reads past a count. No per-node allocation or retained source pointer survives compile.

compiler/frontend scans UTF-8 bytes, interns names by spelling and performs type inference, scope, ownership, definite-initialization and reachability checks while lowering in declaration order. compiler/semantic resolves declared functions and holds the [type solver](internals/frontend.md#inference). Local scope maps interned names to a register or a slot. Source types are the fixed-width integers, `bool`, declared structs and enums, structs that own buffers, owning storage, independently owned buffers, read-only slices and exclusive slices. compiler/ir/layout.c is the one source of sizes and offsets. Direct lowering avoids materializing a tree. A function is read once, or again when its body shows that a parameter without a type [takes ownership](internals/frontend.md#owners-and-functions-that-return-nothing). Exactly one block is open at a time and forward branch targets are patched. Names are interned through a per-parse open-addressing index keyed by FNV-1a, at most half full, so colliding names cost at most a scan of the 2,048 the limit allows. A lossless syntax tree becomes relevant for round-trip edits.

[Validated EryIR](internals/ir.md) feeds independent interpreter and [C emitter](internals/backend.md). Neither requires parser state. The POSIX adapter selects the configured C compiler and delegates ABI and linking. Region and owned buffers are the only run-time allocations: the interpreter manages its own, and emitted programs carry a few static functions for it. No Erydan optimizer, external IR reader, runtime library, verification engine or persistent query service exists. compile also allocates the validator workspace, sized to the program, and frees it before returning. The interpreter allocates one frame sized to the program and keeps a fixed return stack, since calls only target earlier functions. New passes must revalidate outputs and preserve ordered traces. Add modules when concrete dependencies arise.

## Subsystems

Each subsystem owns its data alone. "Writes" names everyone who may change it.

| Subsystem | Owns | Writes | Lives | Interface |
| --- | --- | --- | --- | --- |
| driver | arguments, paths, source bytes, JSON output, child processes | driver | one command | the command line, [JSON schemas](../schemas) |
| compile.c | the program arena, the order of the stages | see `IR` below | until `release` | include/erydan/ery.h |
| compiler/frontend | tokens, scope, bindings, owners and loans in the source (`Parser`) | frontend | one call of `parse` | parser.h, `parse` in internal.h |
| compiler/semantic | variables and constraints of inference (`Types`) | the solver, on calls from the frontend | inside `Parser` | infer.h |
| compiler/ir | the program form (`IR`), type facts, layout, the verdict on both | the frontend writes `IR` until `parse` returns, then nobody | the arena | internal.h |
| validator, in compiler/ir | dataflow states and origins (`Flow`) | validator | one call of `validate` | validator.h, `validate` in internal.h |
| interpreter | registers, slots, buffers and fuel of a run (`Machine`) | interpreter | one run | machine.h, `evaluate` |
| compiler/backend/c | nothing beyond its position in the output (`Unit`) | backend | one call of `emit_c` | emitter.h, `emit_c` |
| compiler/backend/x64.c | register selection for a leaf | backend | one call of `emit_x64_body` | `emit_x64_body` |

### Authoritative representations

| Fact | Kept in | Everyone else |
| --- | --- | --- |
| spelling and position | the source bytes | EryIR holds spans |
| the type of a value | the solver while the file is read, then `Inst.type` and `Inst.elem` | open types are never seen outside the frontend |
| size, offset, place of a member or buffer | `layout.c`, computed from the type table | each stage computes its own `Layout` and stores none in EryIR |
| whether a struct owns something | the fields of its declaration | asked through `is_owner` |
| who owns a buffer at a point | the instructions that make, move and drop it | the parser tracks it to place them, the validator proves it, the engines carry it out |
| that two loans are separate | the instructions that compute their bounds | proven twice, recorded nowhere |
| the signature of a function | its PARAM instructions and result type | inspection reads them |

### Inside the larger subsystems

| File | Responsibility |
| --- | --- |
| frontend/lexer.c, lower.c | tokens and numbers, blocks and slots |
| frontend/parser.c, function.c, statement.c, types.c, storage.c | the file, a function and its readings, statements and joins, declarations, storage initializers |
| frontend/expr.c, access.c, call.c | operators and literals, what a name with fields and subscripts means, calls and their loans |
| frontend/owner.c, apart.c | moves, replacement and release, which slices of a call are separate |
| ir/validate.c, rules.c | tables, order and limits, each instruction by itself |
| ir/flow.c, separate.c | what depends on paths, what one call may reach twice |
| interpreter/eval.c, owning.c | the frame and dispatch loop, instructions on structs that own buffers |
| backend/c/emit.c, scalar.c, storage.c, runtime.c | types and control flow, arithmetic, storage and calls, the functions a program carries |

### Dependencies

```text
driver -> include/erydan/ery.h
compile.c -> frontend -> semantic -> ir
compile.c -> interpreter, backend/c, backend/x64 -> ir
```

An arrow is the only permitted direction. frontend also uses ir directly. The interpreter, the backend and the validator do not know each other or the frontend. A header that belongs to one directory is included only there. Tests may include internal headers and write into their own copy of a program.

See [ADR 011](adr/011-foundation.md), [ADR 012](adr/012-control-flow.md), [ADR 013](adr/013-memory.md), [ADR 014](adr/014-types.md), [ADR 015](adr/015-inference.md), [ADR 016](adr/016-resources.md), [ADR 017](adr/017-composition.md), [memory](language/memory.md), [agent service](internals/agent-protocol.md), [verification](internals/verification.md) and [targets](internals/targets.md).
