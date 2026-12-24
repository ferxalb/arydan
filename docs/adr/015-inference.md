# ADR 015 · Accepted for the Inference and Ownership Core

Extends [ADR 013](013-memory.md), whose "no mutable slices" now means no named ones, and [ADR 014](014-types.md), whose exact types it infers. Rules are in [semantics](../language/semantics.md#inference) and [memory](../language/memory.md#exclusive-loans).

**Whole signatures, one per function.** A function's types may be decided by its body or by its callers, and all calls share them. This needs no copies of functions and no choice among them. The cost is that one function cannot serve two types.

**Candidate sets with unification.** There are 9 primitive types, slices of them and at most 64 declared types, and at most 1,088 unknowns, so a set of candidates per unknown and a table of representatives is enough. It runs inside the existing single pass. A separate typed tree would cost memory and a second walk with nothing yet to use it.

**Numbers do not take a type from context.** [ADR 020](020-context.md) changed this for sources that this rule refuses. A number without a suffix is `u64`, as ADR 014 decided, so it is evidence and never an unknown. A function over `u8` writes `1u8`. Letting numbers adapt would change which programs trap when a distant line changes.

**Structs and enums by name.** A structural match would conflict with nominal identity, so operators never decide a declared type. A field read must know its struct to give its own type. Waiting for later evidence would need a second pass or a list of pending reads. Instead the read decides if one declared struct has the field, and is E224 if several do.

**Element types are separate unknowns.** `len(x)` proves a slice and nothing about its elements. Two variables per parameter express that without a compound term.

**No defaults.** An undecided type is an error, also when only the width of an integer is open. Choosing `u64` would let a later edit elsewhere change the meaning of a function silently.

**Calls still go to earlier functions.** Access modes and arity are then complete at every call, recursion stays impossible and the call graph needs no fixed point.

**Access is inferred from the body and never from callers.** A signature that writes says so in the inspection output and in EryIR, however it is used. A caller cannot make a function's access stronger.

**Lending looks like slicing.** Since [ADR 020](020-context.md) a name alone stands for the whole slice. `f(a[..])` already marks at the call that `f` reaches the elements. A second mark for exclusive access would repeat what the signature states, and an inferred signature would then force edits at every caller. The rules that protect the caller do not depend on the mark: `let mut`, no overlap, no named slice. An owner's bare name remains E213 where the parameter takes ownership, so storage is never given away without `move(x)`.

**Loans are typed.** A loan has the element type of its storage and the validator compares it at BORROW, SET and CALL. A store through a loan of another width would write past or beside the element.

**Loans last for one call.** Nothing can name a loan, so its lifetime is the call and no lifetime analysis or annotation is needed. Named exclusive slices would need one.

**Overlap by storage, not by range.** Bounds are run-time values. Splitting a buffer needs an operation that proves its parts apart, which does not exist yet.

**A new register type and a new instruction.** Reusing `VIEW` with a flag would let a consumer that ignores the flag treat a writable window as read-only. With `LOAN` and BORROW such a consumer rejects the program.

**No new trap.** A loan has the bounds check of a slice (E404) and stores have theirs (E403).

**No `restrict` in generated C.** The validator's proof would justify it. A mistake there would then become undefined behavior instead of a wrong value, and no measured workload asks for it.
