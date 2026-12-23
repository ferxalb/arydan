# ADR 014 · Accepted for the Inference and Ownership Core

Extends [ADR 013](013-memory.md), whose "no mutable slices" now means no named ones. Rules are in [semantics](../language/semantics.md#inference) and [memory](../language/memory.md#exclusive-loans).

**Whole signatures, one per function.** A function's types may be decided by its body or by its callers, and all calls share them. This needs no copies of functions and no choice among them. The cost is that one function cannot serve two types.

**Candidate sets with unification.** There are three possible types and at most 576 unknowns, so a set of candidates per unknown and a table of representatives is enough. It runs inside the existing single pass. A separate typed tree would cost memory and a second walk with nothing yet to use it.

**No defaults.** An undecided type is an error. Choosing `u64` would let a later edit elsewhere change the meaning of a function silently.

**Calls still go to earlier functions.** Access modes and arity are then complete at every call, recursion stays impossible and the call graph needs no fixed point.

**Access is inferred from the body and never from callers.** A signature that writes says so in the inspection output and in EryIR, however it is used. A caller cannot make a function's access stronger.

**Lending looks like slicing.** `f(a[..])` already marks at the call that `f` reaches the elements. A second mark for exclusive access would repeat what the signature states, and an inferred signature would then force edits at every caller. The rules that protect the caller do not depend on the mark: `let mut`, no overlap, no named slice. An owner's bare name remains an error as an argument, so passing storage is never silent.

**Loans last for one call.** Nothing can name a loan, so its lifetime is the call and no lifetime analysis or annotation is needed. Named exclusive slices would need one.

**Overlap by storage, not by range.** Bounds are run-time values. Splitting a buffer needs an operation that proves its parts apart, which does not exist yet.

**A new register type and a new instruction.** Reusing `VIEW` with a flag would let a consumer that ignores the flag treat a writable window as read-only. With `LOAN` and BORROW such a consumer rejects the program.

**No new trap.** A loan has the bounds check of a slice (E404) and stores have theirs (E403).

**No `restrict` in generated C.** The validator's proof would justify it. A mistake there would then become undefined behavior instead of a wrong value, and no measured workload asks for it.
