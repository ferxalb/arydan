# Ownership beyond the implementation

[Memory](memory.md) states what is implemented: arrays and region buffers whose owner never changes, [owned buffers](memory.md#owned-buffers) and [structs that own them](memory.md#structs-that-own-buffers), which move as a whole and are released at fixed places, scoped read-only slices and exclusive loans that last for one call, also of [disjoint ranges](memory.md#disjoint-ranges) of one storage. The decisions are in [ADR 013](../adr/013-memory.md), [ADR 015](../adr/015-inference.md), [ADR 016](../adr/016-resources.md) and [ADR 017](../adr/017-composition.md). The rest of this document is not implemented.

Moving part of a resource, whether a field of a struct or an owner that lives in an element, needs a record of initialization for each place. For each place include overlapping projections, treating unknown indexes as overlapping. Reject such moves until that record exists in the validator too.

Named exclusive slices need a loan that can outlast a call. Allow many read loans or one exclusive loan. Freeze an owner against incompatible writes, moves and release until all conflicting loans end. Reject unresolved lifetime relationships.

Resources other than memory need a release that may fail and an effect in the caller's budget. A trap gives no guarantee of cleanup for them. Resource cycles, conditional flags, custom release code and lifetime inference require separate decisions.

## Outliving

Let A outlive B iff every execution point in B lies within A. A reference into A may be stored in B only under that relation. Reject escape through returns, captures or longer-lived containers without a caller-provided region and a checked outlives relation. Region release requires no live loans and prior discharge of external obligations. A file handle may require exactly one close or transfer even when storage is released in bulk.

Foreign buffers require trusted extent, validity interval, mutation and release contracts. Forbid cross-thread transfer until a race model can distinguish shareable reads from exclusive transfer and specify synchronization.
