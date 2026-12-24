# ADR 013 · Accepted for the Memory Core

Replaces the storage part of ADR 002. Semantics are in [memory](../language/memory.md). [ADR 015](015-inference.md) adds exclusive loans, so a callee can now write what its caller lends. [ADR 016](016-resources.md) adds buffers outside regions, which can move, so a function can now build one for its caller.

**Escape is impossible by shape.** Owners are never values, slices are never stored in slots or returned, and no construct writes a slice into an existing binding. No lifetime analysis is needed in the source language. The cost is that a function cannot build a buffer for its caller. The caller allocates, and the callee may only read it.

**No mutable slices.** Only the owning function writes its storage, so two slice parameters may alias without any effect on meaning. Generated C needs no `restrict` and the backend assumes nothing about overlap.

**Lexical freeze.** A named slice blocks stores to all of its storage until its block ends. This rejects safe programs, such as stores to a part the slice does not cover. It is one rule that a reader can apply by looking at scope.

**Innermost region only.** A buffer allocated into an outer region from an inner block could not be named after the block ends, so it would only retain memory. Region names would add a feature with no use until ownership can move.

**Zero initialization.** Every element is defined when storage appears. No per-element initialization state exists in either engine or the validator.

**One allocation per buffer.** `calloc` and `free` with a fixed stack of 4,096 records. Release is a pop to a mark. A region arena would reduce allocation cost for many small buffers and is not adopted without a workload that shows the need. Fixed arrays are C locals bounded by 4,096 elements in the whole program.

**Budgets are semantics.** E405 is deterministic in both engines. E406 reports the host.

**The validator proves memory safety again.** It does not trust the frontend: see [EryIR](../internals/ir.md). It also rejects a slice used after a store to its owner. That is stricter than memory safety needs and keeps EryIR within the source rule.

**Checks are never removed.** No range analysis exists. A later optimization may drop a check only with a proof that the validator can replay.

**Native builds default to `-O2`.** `--opt 0` selects a debugging build. Both must give the same value, first trap and non-termination. No other flag is selectable.
