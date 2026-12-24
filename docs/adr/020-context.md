# ADR 020 · Accepted for Pure Syntax & Safety Core

Changes one decision of [ADR 014](014-types.md) and [ADR 015](015-inference.md), that a number without a suffix is always `u64`, and one of [ADR 015](015-inference.md) and [ADR 013](013-memory.md), that lending all of a storage is written `x[..]`. Contract: [numbers](../language/semantics.md#numbers-without-a-suffix), [memory](../language/memory.md#lending-all-of-a-storage). EryIR stays at version 8.

## Context

Code over bytes carried a suffix on almost every number, `[..]` on almost every argument, and had no way to write text. None of it told the reader anything that the types nearby did not. Programs that check today must keep their types, traps and cost, so the rules could only grow where sources were refused.

## Decisions

**The old reading first, the new one only after its failure.** One set of rules for both would change programs: a `let a = 300` whose later use is generic, or a result that only a number decided, could turn out differently. Each module and each instance is therefore read as before. Only if that ends in a type mismatch, and a number without a suffix had been read, is it read again with contextual numbers. Whatever the old rules accept never sees the new ones, which is why compatibility needs no argument about the solver.

**One solver.** A contextual number is a variable like that of a parameter, with a mark that it prefers `u64`. The mark survives while constraints leave more than one type, and is settled after the source has been read. A preference is no constraint, so no error can come from it. The contextual constraints are the old ones with the type of the numbers left out. So where both readings could succeed they would agree.

**At most two readings.** A unit is read again once, by a flag and not by a counter that could grow. A module waits for no other and drops all it had made. An instance drops only itself: the instances made for it are complete and are found again, so nesting adds readings and does not multiply them. An undo of single constraints was not needed and would have put a log on the path of every program.

**Instances and generic declarations settle what is open.** An instance is found by types, so a number that decides one must have a type there. It takes the preferred one. Waiting for the end of the caller would make the identity of an instance depend on code after the call. The generic declaration fixes the functions before it for the same reason, as it already did.

**Fit is checked at the end, at the number.** The range of a number is known only with its type. Nothing folds: an operator on two numbers is an operation at run time with its traps.

**A name or a path to a buffer lends, and only as a whole argument.** The parameter says whether it is a slice and how it is lent, and an exclusive loan was already invisible at the call. What a reader must see is that a buffer is given away, and `move` still says so. It must be the whole argument, since a storage in an operator or a `let` would raise the question of a copy. The frontend emits the instructions of `x[..]`, so loans, separation, stale slices and the validator have no new case.

**A byte literal is an array.** An own kind of storage, or bytes in the text of the program, would need an instruction, a lifetime without an owner and an account in the validator. As an array it has all of these. The price is three instructions for each byte and a store when it runs, which bounds a literal to what a function may hold. As an argument it is an array without a name. Its slice is marked read-only where it is made, so it cannot be lent exclusively, and no other expression accepts it, so nothing can hold it.

**No `mut` for a literal.** `let mut x = b"..."` would look like a string that can grow. `copy(x)` says what happens.

**The whole literal is ASCII or numbers.** Text of other characters would make its length depend on an encoding that the source does not state.

**`starts_with` is a function.** It is written in the language, with an index check for each byte, in examples/modules/text.ery. A builtin would be one more operation in two engines, the witness and the validator, for a loop of four lines.

**Both sides of the native backend state the stack rule.** The [rule](../internals/native.md#the-stack-and-its-guard) for the last step of a frame was missing in the generator and in the witness, and no frame from a source could show it. The generator now touches the last page when a call could pass it, and the witness refuses a function that does not.

## Consequences

* A source that is refused for a mismatch costs up to two readings.
* A diagnostic can come from a later place than before in a source with several errors.
* `let a = -5` without another use, and `f(-5)` for a generic `f`, still need a suffix.
* A file can change from the first kind of reading to the second by an edit far away. Types of numbers that nothing decides stay `u64` in both, so no accepted meaning moves. A number that something else decides was refused before.
