# Foundation 1

The source file is the unit of meaning. driver/main.c owns file acquisition, protocol and command selection. compiler/compile.c creates one fixed program arena and publishes an opaque Program only after parsing and structural validation. The caller owns release. Parser scratch has a separate request lifetime. Fixed-size calloc avoids input-derived allocation products. No per-node allocation or retained source pointer survives compile.

The frontend scans UTF-8 bytes, interns names by spelling and performs syntax-directed type checks and lowering in declaration order. compiler/semantic resolves declared functions. Local scope maps interned names to immutable definitions. A single canonical U64 type suffices. Direct lowering avoids materializing duplicate trees for straight-line code. Intern lookup is linear under fixed limits. Measure comparisons, arena occupancy and cold latency before changing tables. A lossless syntax tree becomes relevant for round-trip edits.

[Validated EryIR](internals/ir.md) feeds independent interpreter and [C emitter](internals/backend.md). Neither requires parser state. The POSIX adapter selects the configured C compiler and delegates ABI and linking. No optimizer, external IR reader, runtime library, allocation language, verification engine or persistent query service exists. New passes must revalidate outputs and preserve ordered traces. Add modules when concrete dependencies arise.

See [ADR 011](adr/011-foundation.md), [agent service](internals/agent-protocol.md), [verification](internals/verification.md) and [targets](internals/targets.md).
