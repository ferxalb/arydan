# ADR 016 · Accepted for the Resource Core

Extends [ADR 013](013-memory.md), whose "owners are never values" now holds for arrays and region buffers only, and [ADR 015](015-inference.md), whose inference now covers ownership and functions that return nothing. Rules are in [memory](../language/memory.md#owned-buffers) and [semantics](../language/semantics.md#functions-that-return-nothing).

**A second kind of buffer, beside regions.** A region frees many buffers at one place and needs no moves. A function that builds storage for its caller needs the opposite: one buffer whose end the callee does not know. Letting region buffers move would make every region exit depend on what was moved out. So regions keep their meaning, and `own` makes a buffer that belongs to no region.

**`move` is written, always.** Passing a bare name stays an error, as it was. The reader sees at the call that the name is dead afterwards, and an edit to a callee's signature cannot silently change what a caller still owns. Values that have no name, such as `own(n)` and a call, need no mark because nothing is left behind.

**`own` and `move` are not reserved.** They are builtins where no function has the name, like `cast`. No accepted program changes.

**Whole buffers only.** Moving a part would need a run-time or compile-time record of which part is left. Owners in structs or in buffers would need the same record per field or element. Neither exists here, and neither do hooks that run on release: a release can then never trap or loop, and a program observes it only through the memory budget it gives back.

**No flags at run time.** The compiler knows at each point whether an owner holds its buffer. Where two branches disagree, the one that kept it releases it at its end. The alternative, a flag per owner tested at scope end, hides the point of release from the reader and from the validator. The cost is that an owner moved on one branch cannot be used after the join, even if the program could know it is still there.

**A loop leaves what it found.** The first iteration and the next one start from the same owners. A buffer moved in a body must be replaced before the body ends.

**Assignment releases after evaluation.** `x = grow(move(x))` and `x = next(x[..])` both work, and a trap in the value leaves the old buffer to the trap. The cost is that both buffers count against the budget for a moment.

**Ownership of a parameter is inferred from `move` alone.** The body says that it gives the buffer away, so the signature needs no annotation. A function that only ends a buffer's life must say `own T[]`, because the same body with a slice is a valid and different function. As with exclusive access, callers never decide it.

**Read again instead of a tree.** The parser may learn late that a parameter is an owner. Reading that one function again costs nothing to any program without such a parameter. Keeping a tree would cost every program.

**Nothing is not a type in the source.** A function without a result has the result `()` in inspection and `UNIT` in EryIR, and no way to spell it. An annotation would say what the absent one says already. A unit value could be bound, passed and compared to no use, so none exists.

**Only a call that returns nothing is a statement.** Dropping a result silently is a common mistake, and dropping an owned buffer silently would hide a release. A program that wants to ignore a result binds it.

**One budget.** Region and owned buffers share the limits of 1,048,576 elements and 4,096 live allocations. A program then has one bound on its memory. Code E405 keeps its meaning. Its message says which kind asked.

**Four instructions and one register type.** `HEAP` differs from `OWN` because everything that may hold an `OWN` relies on its never changing hands. Release is an instruction, so all three consumers see the same points of release and none has to derive them.

**The validator reuses the bit for "defined".** A register that gave up its buffer is as unusable as one never written. That gives use after move, double release and use on a path without a buffer in one test that already ran. New are only the comparison of owners at joins, the check that no owned register is overwritten and the check at RETURN. Programs without `HEAP` skip all three.

**Traps release too.** Generated C ends the process on a trap, so the host would reclaim the memory in any case. Releasing it keeps the tests able to count: after every run, trap or not, allocations and releases are equal in both engines.

**Inspection version 3.** Version 2 has no word for a moved parameter or for an absent result, and a published version never changes. It answers E013 for such files. A wrong answer such as `exclusive` would let a tool keep using a buffer that is gone.

## Not decided

Owners in structs, arrays and buffers. Splitting a buffer. Growing one in place. Resources other than memory, with a release that can fail. Any function that serves several element types.
