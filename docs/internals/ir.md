# EryIR 4

A program is a list of functions. Each owns contiguous ranges of blocks, instructions and typed slots, and functions partition each arena in source order. A function's first block is its entry. A block owns a contiguous instruction range and ends in exactly one terminator.

* **Registers.** Each instruction except STORE, SET, REGION_ENTER and REGION_EXIT defines the register with its own index. A register is `u64`, `bool`, `OWN` (owning element storage), `VIEW` (read-only window) or `LOAN` (exclusive writable window that lasts for one call). Elements are always `u64`. Types and access are always explicit here, whether or not the source wrote them.
* **Slots.** Typed mutable cells of `u64` or `bool`, private to one activation. LOAD copies a slot into a register. STORE writes one. Storage is never held in a slot or returned.
* **Scalar instructions.** PARAM, CONSTANT, ADD, SUB, MUL, DIV, REM (checked, `u64`), EQ, NE, LT, LE, GT, GE (`u64` to `bool`), NOT (`bool`), LOAD, STORE, CALL.
* **Memory instructions.**

| Instruction | Operands | Result |
| --- | --- | --- |
| REGION_ENTER r, REGION_EXIT r | none | none |
| ALLOC r | length `u64` | `OWN`, zeroed, belongs to region r |
| ARRAY | constant extent | `OWN`, zeroed, belongs to the activation |
| COPY | an ARRAY or COPY register | `OWN` with equal elements |
| LEN | readable | `u64` |
| INDEX | readable, `u64` | `u64`, checked |
| SET | writable, index `u64`, value `u64` | none, checked |
| SLICE | readable, low `u64`, high `u64` | `VIEW`, checked |
| BORROW | writable, low `u64`, high `u64` | `LOAN`, checked |

Writable storage is an `OWN` or a PARAM of type `LOAN`. Readable storage is writable storage or a `VIEW`. The result of BORROW is neither: only a CALL can use it.

* **Terminators.** JUMP target. BRANCH condition, true target, false target. RETURN value.

A PARAM may be `VIEW` or `LOAN`. CALL passes a `VIEW` to the first, or a `LOAN` parameter of its own, shared for the call. It passes a `LOAN` to the second. Immutable bindings alias registers without copies. `let mut` uses a slot. `&&` and `||` lower to a BRANCH around the right operand with the result in a private slot. There are no block parameters. A `region` block is a REGION_ENTER and REGION_EXIT pair in the ordinary block graph, and a RETURN inside regions is preceded by their exits, innermost first.

## Validation

`validate` is the only gate to execution and emission. It rejects unless:

* header counts are within limits, `main` is nullary and returns `u64`, function symbols are unique and every span is nonempty and inside the file;
* block, instruction and slot ranges are contiguous and complete;
* PARAMs are exactly the first `arity` instructions of the entry block;
* the inferred marks name only parameters that exist and the result;
* every opcode, result type, operand count, operand type and slot type is consistent, and results and slots are scalar;
* registers and slots named belong to the same function, and a storage operand precedes its use in instruction order;
* SET and BORROW name writable storage, LEN, INDEX and SLICE readable storage, COPY reads a fixed array and the extents of all ARRAY and COPY instructions sum to at most 4,096;
* every region from 1 to the region count has exactly one REGION_ENTER;
* CALL names an earlier function and matches its arity, parameter types and access, and result type;
* for every `LOAN` a CALL passes, no other storage argument of that CALL has the same root, where the root of a window is the owner or parameter it was made from;
* every terminator is known, BRANCH takes a `bool`, RETURN matches the function type and every target is a non-entry block of the same function;
* every block is reachable from its entry;
* every block is entered with one region state along all edges, ALLOC names the innermost open region, REGION_EXIT closes the innermost region and no region is open at RETURN;
* along every path to a use, the register has been defined (equivalently, its definition dominates the use) and the slot has been stored;
* no use of a register follows the exit of the region that owns its storage, unless the register was defined again;
* no window, `VIEW` or BORROW result, is used after a write to its root since the window was made, where a write is SET, a CALL that is passed a `LOAN` of that root, or a new execution of ALLOC, ARRAY or COPY;
* 1 + instruction count + sum of callee costs at every call site ≤ 100,000.

The path conditions are one forward dataflow to a fixed point, independent of how the frontend laid out blocks: facts that must hold on every path (register defined and live, slot stored) are intersected at joins, stale windows are united, and region states must be equal. Blocks are swept in reverse postorder and only those whose entry facts changed are visited again, so block layout cannot force one sweep per block. The bit sets are sized to each function's registers and slots, and writes and region exits follow per-owner and per-region lists. A host that cannot supply the workspace yields E004, never acceptance. The cost bound limits call expansion and keeps activation depth at most 64. It counts each instruction once, so it does not bound loops: the interpreter budget does. Functions cannot re-enter, so the interpreter and the emitted C give each register, slot and array one place per activation.

### Loans

The rules above give the ownership properties without trusting the frontend:

| Property | Follows from |
| --- | --- |
| Initialization | A loan is made only from storage defined on every path, and elements are always initialized. |
| Aliasing | Distinct roots of one activation are distinct storage or parameters the caller already kept apart, so a callee's exclusive parameter overlaps none of its other parameters. |
| Lifetime | A loan of a buffer dies with its region. A CALL that takes a loan writes its root, which ends that loan and every other window of the root. |
| Escape | No slot, element, result or other instruction accepts a `LOAN`. A callee's own loan goes only to its callees. |

Two things are the frontend's alone: that a `let` without `mut` is not lent or stored to, since EryIR does not record `mut` for owners, and that a named slice blocks a loan until its block ends even if it is not used again. Neither affects memory safety.

Each function records which positions of its signature were inferred. That is metadata for inspection and has no effect on execution.

Index, slice and budget bounds are not proven. Both engines check them when the instruction runs.

Validation trusts the frontend for spelling, identity association, term metadata and correspondence to source bytes. It does not check that EryIR came from any particular source.

## Not provided

No serialized IR input. A proposed encoding would use canonical UTF-8 JSON with ordered arrays, explicit type and op tags, decimal string constants, source digest, byte spans and semantic declaration keys, rejecting unknown versions and validating after decoding. Never serialize padding, pointers or intern indexes as identities. See [invalidation](incremental.md).

Attach effect bounds and obligation identities to semantic operations. Permit check elimination only with replayable evidence. Revalidate transformations and compare values, effect order and first traps. Further backends and verification consumers must model the same operations or reject them.
