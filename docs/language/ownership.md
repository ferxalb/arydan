# Ownership proposal

[Memory](memory.md) states what is implemented: unmovable owners, lexical regions, scoped read-only slices and exclusive loans that last for one call. The rest of this document is not implemented.

A later design may move resources: a non-copy assignment, argument or return moves the resource and invalidates its old place. At CFG joins require initialization on all predecessors and conservatively union active loans. Reject partial moves initially. For each place include overlapping projections, treating unknown indexes as overlapping. Allow many read loans or one exclusive loan. Freeze an owner against incompatible writes, moves and destruction until all conflicting loans end. Reject unresolved lifetime relationships.

Explicit heap allocation outside regions would require an allocator capability and a unique owner. Drop live owners in reverse construction order on normal exits and error returns, including early exits. Never drop moved values. Require cleanup effects in the caller's budget. No cleanup guarantee on fatal traps. Resource cycles, conditional drop flags, custom destructors and lifetime inference require separate decisions.

## Outliving

Let A outlive B iff every execution point in B lies within A. A reference into A may be stored in B only under that relation. Reject escape through returns, captures or longer-lived containers without a caller-provided region and a checked outlives relation. Region release requires no live loans and prior discharge of external obligations. A file handle may require exactly one close or transfer even when storage is released in bulk.

Foreign buffers require trusted extent, validity interval, mutation and release contracts. Forbid cross-thread transfer until a race model can distinguish shareable reads from exclusive transfer and specify synchronization.
