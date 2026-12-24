# ADR 017 · Accepted for the Resource Composition Core

Extends [ADR 016](016-resources.md), whose "whole buffers only" still holds and now covers structs, and [ADR 015](015-inference.md), whose exclusive loans may now share a storage. Rules are in [memory](../language/memory.md#structs-that-own-buffers).

## Structs that own

**A struct that has a buffer is an owner as a whole.** It is made complete, moves complete and is released complete. The alternative, moving single fields out, needs a record for each field of what is left, in the source, in EryIR and at every join. With whole structs the one bit per register that ADR 016 introduced stays sufficient, and the rules for joins, loops and returns did not change at all.

**Moving a part has its own code.** `move(p.body)` is a natural thing to write, so it gets E229 and not a syntax error. Permitting it later changes no accepted program.

**Replacing a field is the way to change a buffer.** `p.body = value` never leaves a hole, because the new buffer exists before the old one goes. That is the order that assignment to a buffer already has, with the same cost: both count against the budget for a moment.

**Fields without buffers stay copyable.** Reading `p.kind` or a plain nested struct copies it as before. A read of a field from an owner that has no name is rejected, since the rest of it would be released at a place the source does not show.

**No loan of a whole struct.** A function that only reads takes the buffers and numbers it needs. A reference to a struct would be the first reference to something other than elements, with its own rules for writing scalars through it. Instead each buffer of a struct is a storage of its own, so several can be lent to one call.

**A struct parameter owns, even if it only reads.** Its type says that it owns, and copying is not possible, so there is nothing else a value of that type could mean. The caller writes `move`, so it sees the loss.

**Destruction is fixed and runs no code.** Fields go last declared first, like owners in a scope. The order can be seen only by a tool that watches the allocator, but tests compare it between both engines, and an order that is written down cannot drift. Traps promise only that everything is released once.

**An aggregate costs nothing in the budget.** The budget counts elements and allocations, and a struct makes neither.

**A handle is 16 bytes everywhere.** An address and a length of 8 bytes each, also where addresses are shorter. `sizeof`, the size limit and the acceptance of a program then do not depend on the target. A struct of 256 bytes holds at most 16 buffers, which also bounds each release.

## Disjoint loans

**Slices, not a splitting operation.** `f(a[..k], a[k..])` says what is meant and exists already. A built-in split would return two references, which the language has no way to hold.

**Accept what can be proven from sums.** The rule compares bounds that differ by names, `+`, `-` and numbers. It decides splits at a computed point, blocks at an offset and neighbours in a row, and a reader can predict it. Checked arithmetic makes it exact: a sum that would wrap has trapped before. Conditions such as `if i < j` are not used, so `a[..i]` and `a[j..]` stay rejected there. Using them would make acceptance depend on the path to the call.

**No check at run time.** A test before the call for whether two ranges overlap would make every such call able to trap at a place that has no operation in the source. An unproven pair is therefore an error at check time.

**The order of evaluation is unchanged.** Arguments are evaluated and their slices checked as written. The proof looks at the instructions that did it.

**The evidence is the program.** EryIR carries no assertion of disjointness, since one could be forged, and a checked assertion would be a second representation of what the bounds already say. The validator expands the bounds itself. It shares no code with the frontend, both have the same limit of 16 parts, and a test compares each with an independent model that enumerates the values.

**A variable read twice.** Two reads of one slot are one value only with no write between them in one block. Requiring a name for anything further apart keeps the rule local. Fixed names are single registers and always equal.

**Windows into windows stay whole.** A slice of a named slice would need its base added to its bounds, and a base may itself be a slice. Until that is needed, only slices of the storage itself take part.

## Representation

**Two instructions and wider meanings.** EXTRACT and REPLACE are new. MOVE, REFILL and DROP work on any owner. The element operations take the index of a buffer where they name a struct. FIELD and INSERT keep their exact meaning and refuse owners, because INSERT makes a copy of a struct, which an owner cannot have.

**A member is named by its first leaf and its type.** One number then reaches any depth, no intermediate copies are needed, and the pair is unique because no struct contains itself.

**Ownership of a type is computed.** It follows from the field table. A flag in the type would be a second representation that hostile input could set wrongly.

**Inspection version 4.** Version 3 defines `move` as an owned slice and says nothing of a result that owns. For files that need neither the content of versions 1 to 3 is unchanged. Otherwise they answer E013 and name the version to ask for.

## The parser

The parser had one file past 1,000 lines and another near it. They are divided by what the parts decide: statements and joins, functions and their readings, declarations, storage, operators and literals, access to named things, calls with their loans, owners, and the test for disjoint ranges. They keep one state, since they are one recursive descent. The validator is divided the same way into tables, single instructions, paths and separation. [Architecture](../architecture.md#subsystems) records who owns what, and the engineering contract now has a rule for file size.

## Not decided

Moving a part out, exchanging two fields, borrowing a struct, owners in arrays and buffers, growing in place, proofs that use conditions, resources whose release can fail.
