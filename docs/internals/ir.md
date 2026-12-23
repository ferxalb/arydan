# EryIR 2

A program is a list of functions. Each owns contiguous ranges of blocks, instructions and typed slots, and functions partition each arena in source order. A function's first block is its entry. A block owns a contiguous instruction range and ends in exactly one terminator.

* **Registers.** Each instruction except STORE defines the register with its own index, typed `u64` or `bool`.
* **Slots.** Typed mutable cells, private to one activation. LOAD copies a slot into a register. STORE writes one.
* **Instructions.** PARAM, CONSTANT, ADD, SUB, MUL, DIV, REM (checked, `u64`), EQ, NE, LT, LE, GT, GE (`u64` to `bool`), NOT (`bool`), LOAD, STORE, CALL.
* **Terminators.** JUMP target. BRANCH condition, true target, false target. RETURN value.

Immutable bindings alias registers without copies. `let mut` uses a slot. `&&` and `||` lower to a BRANCH around the right operand with the result in a private slot. There are no block parameters.

## Validation

`validate` is the only gate to execution and emission. It rejects unless:

* header counts are within limits, `main` is nullary and returns `u64`, function symbols are unique and every span is nonempty and inside the file;
* block, instruction and slot ranges are contiguous and complete;
* PARAMs are exactly the first `arity` instructions of the entry block;
* every opcode, result type, operand count, operand type and slot type is consistent, and STORE has no result type;
* registers and slots named belong to the same function;
* CALL names an earlier function and matches its arity, parameter types and result type;
* every terminator is known, BRANCH takes a `bool`, RETURN matches the function type and every target is a non-entry block of the same function;
* every block is reachable from its entry;
* along every path to a use, the register has been defined (equivalently, its definition dominates the use) and the slot has been stored;
* 1 + instruction count + sum of callee costs at every call site ≤ 100,000.

The path condition is a forward must-analysis over register and slot bits, iterated to a fixed point, independent of how the frontend laid out blocks. The cost bound limits call expansion and keeps activation depth at most 64. It counts each instruction once, so it does not bound loops: the interpreter budget does. Functions cannot re-enter, so the interpreter reuses disjoint register and slot ranges.

Validation trusts the frontend for spelling, identity association, term metadata and correspondence to source bytes. It does not check that EryIR came from any particular source.

## Not provided

No serialized IR input. A proposed encoding would use canonical UTF-8 JSON with ordered arrays, explicit type and op tags, decimal string constants, source digest, byte spans and semantic declaration keys, rejecting unknown versions and validating after decoding. Never serialize padding, pointers or intern indexes as identities. See [invalidation](incremental.md).

Memory operations must later name allocation identity, region, extent, offset, initialization and access authority. Thread resource state through edges and check joins before lowering. Attach effect bounds and obligation identities to semantic operations. Permit check elimination only with replayable evidence. Revalidate transformations and compare values, effect order and first traps. Further backends and verification consumers must model the same operations or reject them.
