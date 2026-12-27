# ADR 022 · Accepted for Native Performance & Assurance

Changes what [ADR 019](019-native-backend.md) and [ADR 021](021-native-memory.md) say of generated code: that nothing is left out, that nothing is known of an element, and that a division needs a multiplier of one word. Contract: [native backend](../internals/native.md#what-may-be-left-out). The language, EryIR 8, the public interface, the schemas, the diagnostics and the emitted C do not change.

## Context

Three costs separated native code from optimized C with the same checks: the division instruction for constants such as 1000003, elements that were read again, and checks that repeat what a check or a loop condition has shown. Removing any of them needs a reason, and a wrong reason is a missing bounds check. So each had to become something that the witness can work out for itself. The audit of version 0.8.0 also left three questions open: changes of the runtime that its emulator did not notice, the nesting of regions, and loans of one call.

## Decisions

**A conclusion is a claim and never evidence.** The generator says which checks and reads are missing and what holds when a block starts. The witness shows each of these again from EryIR and from the terms of the code, with a method of its own, and refuses the function otherwise. It is never told why something holds.

**Orders between values, and nothing more general.** All that is used is of one form: a value and a constant are at most another value, as whole numbers. Such orders come from checks that passed, from branches, from a few operations, and from a claim. A question is a longest path in a small graph. That covers a repeated index, an index under a loop condition, a neighbour of a checked index, a sum that cannot carry because it stays under a length, and a divisor that is not 0. It is bounded, always ends and needs no solver. A 64-bit product needs no check if the bounds of both operands exclude a carry. Other products, signed values and overflow of types below 64 bits have no such order, and their checks stay.

**Loops by induction, on every edge.** A fact at the start of a block has to be shown on each way in, the way back of a loop included. The first block of a function has no facts. This is the same rule that already places values, so loops are no special case for the witness. The generator finds the facts by taking those of the first way in and striking out what another cannot show, until nothing changes.

**Checks are left out and never moved.** A check that stays is where EryIR has it. So the first trap, its code and its span are those of the program in every case, and there is no question of a trap that comes too early.

**An element is known for as long as nothing may have written it.** What was read or written at an address is remembered as a term. A write forgets every element that is not shown to lie apart from it, which is shown only for two arrays of one frame and for two constant distances from one index of one address. Calls, allocations, releases, moves of an owner and the ends of regions forget all. That two loans of a call are apart is not used.

**A multiplier with one bit more.** Every constant divisor of an unsigned division now has a multiplier, if need be one of 65 bits, applied with a subtraction, a halving and an addition. The witness knows the form of that sequence and then finds the divisor from the multiplier. The bound that makes it exact is checked in full width with three words, and nothing is accepted on the word of the generator. A division by a value that is no constant keeps the instruction, and so do a signed one and one of two constants.

**A refusal costs speed and not safety.** If the witness refuses a function in which something is left out, the function is made again with every check and shown to the witness again, once. If it refuses that too, the build ends with E505. No code is published that was not accepted, and there is no way around the witness. The tests and the campaigns require that no program needs the second attempt, so a disagreement of generator and witness fails them and does not hide as slow code. Campaigns of millions of programs found a handful that way, about constants near 2^64 and values that were never read, and each is a test now. More of that kind may exist. They cost the one function its speed.

**The allocator stays a linear scan with one place for each value.** Measured over the programs of the repository, almost no value of a hot loop is spilled, and the program of 95,881 lines spills none. Splitting intervals would add moves on edges, which the witness would have to follow, for nothing that was measurable. It was not added. A preference for registers weighted by loops was tried and gave no gain, and was removed. What remained were moves at joins: a value that is computed only to be stored, and the result of a call that an owner takes over, now have the place they go to.

**Regions and loans are shown twice.** The witness follows which region is open from block to block, so that alloc, which takes the innermost one, takes the one that EryIR names. For a call it takes the bounds of two loans of one root apart into sums and requires that one ends before the other begins. Both were the word of the validator alone before.

**The runtime is run by the tests, in a processor of their own.** The witness still names the runtimes by digest and does not follow them. But the suite `runtime` now runs their bytes in an emulator in which every byte of memory and every system call has to be allowed, beside a model, and does so again after each change of one instruction. Each change that nothing notices has to be on a list, with the reason. The list is exact in both directions.

**No other allocator.** A mapping of its own for each buffer above 1,024 bytes still costs about 3 microseconds. None of the kernels spends its time there, so nothing was changed. Since version 0.15.2 the adapters of macOS x86_64 keep a bounded number of mappings ([rules](../internals/native.md#mappings-that-are-kept)).

## Consequences

The witness grew by the orders, the elements, the wider division and the two rules above, and so did what has to be trusted. In return it relies on the validator for less.

A build takes longer, since two more analyses run for each function. The [results](../../benchmarks/results.md) state how much, beside what the code gains.

Checks that a stronger method could show to pass stay in the code: products whose operands have no bounds that are small enough, ranges of signed values, facts that need two unknown values added, and whatever passes the limits on orders and facts. They cost time and nothing else.
