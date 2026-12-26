# ADR 027 · Accepted for Native Performance Core

Moves many bytes at once, and leaves out calls that can give only a constant. Contracts: [EryIR](../internals/ir.md#bulk-bytes), [native backend](../internals/native.md#copies-of-bytes), [text](../language/text.md). Extends [ADR 022](022-checked-optimization.md).

## Context

Of the 7,400 instructions that native code spent on a request of examples/system/server.ery, the largest part copied an answer byte by byte, with two checks of an index for each. The language has no operation on more than one element, and an optimizer that finds such loops would have to be shown right for every loop that it takes. The next parts were calls of functions like `fn room() { 8192 }`, which is how the language writes a named constant.

## Decision

* **One operation, PUT_BYTES.** It puts all bytes of one parameter into another one from a place on, or none if they do not fit, and says which. It has no trap, so nothing about the order of traps can change, and no program that does not ask for it is touched. Loops in a program stay loops.
* **Both slices are parameters.** The rule for loans that every call has already shows that two parameters are apart, one of them being exclusive. So there is no overlap to define, no direction to choose, and no new proof. The validator, and the witness again, only have to see that the operands are two parameters.
* **Only the library names it.** `text::put` and `std::http` are functions around it, as for all operations of the host. The language has no new word.
* **One sequence of 141 bytes.** The generator writes the same bytes for each copy, and the witness has its own list of them and knows them only as a whole. No register, length or distance in them depends on the program, so there is nothing to follow and nothing to parameterize. That they do what the contract says is shown by tests that follow them.
* **Sixteen bytes at a time through `xmm0`.** SSE2 belongs to the baseline of the target. What is not a multiple is done by a last move that overlaps the one before it, and below 16 by two overlapping moves of 8, 4 or fewer bytes. So no byte outside of either slice is touched, also not for a moment.
* **A call is left out only for a function of one instruction.** It takes nothing, has no slot, and returns the constant that is its only instruction. The claim names the call, and the witness looks at the function in EryIR itself. A function that computes, traps, allocates or loops never qualifies.

## Choices that were measured

Cycles for a copy of n bytes with its check, median of many runs on one machine. The mixed column has lengths from 0 to 48 in an order that is not regular, as the parts of an answer are.

| Way | n = 16 | 48 | 512 | 4,096 | 65,536 | mixed |
| --- | --- | --- | --- | --- | --- | --- |
| a byte at a time | 23 | 59 | 287 | 2,095 | 33,209 | 50.1 |
| words of 8 bytes | 3.6 | 7.1 | 61 | 356 | 6,237 | 7.9 |
| 16 bytes, SSE2 | 3.9 | 4.7 | 30 | 203 | 3,811 | 7.0 |
| `rep movsb` | 8.1 | 8.1 | 35 | 73 | 2,372 | 8.1 |

`rep movsb` is ahead only from about 4 KB on, and how far depends on the processor more than for any other way. No copy of a server's answer is that long. A second way for long copies would need a second sequence and a limit to choose between them, for a gain that no program here has. Words of 8 bytes are never ahead by more than the noise and take twice the time from 512 bytes on.

## Consequences

* EryIR has version 12. Everything of version 11 is as it was.
* The decoder of the witness knows no instruction more. The first bytes of the sequence are a form that it refuses anywhere else, so nothing else can begin like it.
* 141 bytes for each place that copies. A routine of the runtime would be smaller and would change the bytes of all runtimes that have it.
* A copy between ranges of one buffer that are [shown to be disjoint](../language/memory.md#disjoint-ranges) can use it, as in `text::put(a[..n], 0, a[n..])`. One between ranges that overlap, or that are not shown to be disjoint, is still a loop.
* A program can no longer be stopped by a limit of its interpreter between two bytes of a copy: it costs a unit and one more for each 8 bytes, before any is moved.
