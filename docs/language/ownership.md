# Ownership proposal

Only copyable integers and booleans exist. No ownership checker runs. Reject reference syntax until its full dataflow path is implemented.

Start with affine owners and deterministic destruction. A non-copy assignment, argument or return moves the resource and invalidates its old place. At CFG joins require initialization on all predecessors and conservatively union active loans. Reject partial moves initially. For each place include overlapping projections, treating unknown indexes as overlapping. Allow many read loans or one exclusive loan. Freeze an owner against incompatible writes, moves and destruction until all conflicting loans end. Start with lexical regions and no escaping local borrows. Reject unresolved lifetime relationships.

Stack storage expires with its activation. Heap storage requires an explicit allocator capability and a unique owner. Allocation failure is recoverable. Drop live owners in reverse construction order on normal exits and error returns, including early exits. Never drop moved values. Require cleanup effects in the caller's budget. No cleanup guarantee on fatal traps. Resource cycles, conditional drop flags, custom destructors and lifetime inference require separate decisions.

## Region and resource experiment

Hypothesis only. Compare lexical bulk regions against individually released explicit allocations using retained bytes at scope exit, peak storage, rejected safe programs and check count. Let A outlive B iff every execution point in B lies within A. A reference into A may be stored in B only under that relation. Reject escape through returns, captures or longer-lived containers without a caller-provided region and a checked outlives relation. Region release requires no live loans and prior discharge of external obligations. A file handle may require exactly one close or transfer even when storage is released in bulk.

For an access require live allocation identity and generation, initialized byte range, permission, alignment and offset ≤ size with width ≤ size − offset. Do not form an address first. Prove or dynamically guard numeric bounds in a checked profile. A static profile rejects missing proofs. Reject unknown alias authority or ownership statically. Foreign buffers require trusted extent, validity interval, mutation and release contracts. Forbid cross-thread transfer until a race model can distinguish shareable reads from exclusive transfer and specify synchronization.

Candidate mechanisms include region constraints, exact discharge for external resources and move or borrow rules for alias rejection. Measure annotation cost and test checker gaps. Evaluate each against the same escape, double-close, join and reuse cases. Avoid assuming inferred lifetimes or one universal ownership mechanism.
