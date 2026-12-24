# EryIR 6

A program is a type table and a list of functions. Each function owns contiguous ranges of blocks, instructions and typed slots, and functions partition each arena in source order. A function's first block is its entry. A block owns a contiguous instruction range and ends in exactly one terminator.

## Types

A type is one byte: `u64`, `bool`, `OWN` (owning element storage), `VIEW` (read-only window), `u8 u16 u32 i8 i16 i32 i64`, `LOAN` (exclusive writable window that lasts for one call), `HEAP` (independently owned buffer), `UNIT` (the result of a function that returns nothing), or `16 + k` for declaration `k`. A declaration records its kind, name identity, source span and a contiguous range of the field or variant table. An enum also records its unsigned backing type. A field records its type and name identity, a variant its name identity and discriminant. No size or offset is stored: `compiler/ir/layout.c` computes them, and the validator, interpreter and emitter each call it. Types and access are always explicit here, whether or not the source wrote them.

A scalar is held in 64 bits, zero-extended when unsigned and sign-extended when signed. An enum is held as its backing type.

## Instructions

* **Registers.** Each instruction except STORE, SET, REGION_ENTER, REGION_EXIT, REFILL, DROP and a CALL of type `UNIT` defines the register with its own index. A register is a scalar, a struct, `OWN`, `VIEW`, `LOAN` or `HEAP`. A `HEAP` register owns a buffer or owns none.
* **Slots.** Typed mutable cells holding a scalar or a struct, private to one activation. LOAD copies a slot into a register. STORE writes one. Storage is never held in a slot, and only a `HEAP` is returned.
* **The element byte.** Besides its result type, an instruction has one `elem` byte: the element type of an `OWN`, `VIEW`, `LOAN` or `HEAP` result, of SET and of REFILL, the operand type of a comparison, the source type of CAST and the slot type of STORE. It is zero everywhere else.

| Instruction | Operands | Result |
| --- | --- | --- |
| PARAM, CONSTANT | none | a scalar. PARAM also a struct, `VIEW`, `LOAN` or `HEAP` |
| ADD SUB MUL DIV REM | T, T | integer T, checked |
| NEG | T | signed T, checked |
| BAND BOR BXOR, WADD WSUB WMUL | T, T | integer T |
| BNOT | T | integer T |
| SHL SHR | T, `u64` | integer T, checked |
| EQ NE, LT LE GT GE | `elem`, `elem` | `bool`. EQ and NE also compare one enum |
| NOT | `bool` | `bool` |
| CAST | `elem` | integer from integer or enum, or enum from its backing, checked |
| SIZE_OF, ALIGN_OF | none, the type is the target | `u64` |
| MAKE | one register per field, in declaration order | struct |
| FIELD | struct, member target | the member |
| INSERT | struct, member value, member target | a copy with that member replaced |
| LOAD, STORE | slot | the slot type |
| CALL | arguments | the callee's result |
| REGION_ENTER r, REGION_EXIT r | none | none |
| ALLOC r | length `u64` | `OWN` of `elem`, zeroed, belongs to region r |
| ARRAY | constant extent | `OWN` of `elem`, zeroed, belongs to the activation |
| COPY | an ARRAY or COPY register | `OWN` with equal elements |
| LEN | readable | `u64` |
| INDEX | readable, `u64` | the element, checked |
| SET | writable, index `u64`, element value | none, checked |
| SLICE | readable, low `u64`, high `u64` | `VIEW` of the same `elem`, checked |
| BORROW | writable, low `u64`, high `u64` | `LOAN` of the same `elem`, checked |
| NEW | length `u64` | `HEAP` of `elem`, zeroed, owned by this register |
| MOVE | `HEAP` | `HEAP` of the same `elem`: the buffer changes owner |
| REFILL | `HEAP` that owns none, `HEAP` of the same `elem` | none: the first takes the buffer of the second |
| DROP | `HEAP` | none: the buffer is released |

Writable storage is an `OWN`, a `HEAP` or a PARAM of type `LOAN`. Readable storage is writable storage or a `VIEW`. The result of BORROW is neither: only a CALL can use it.

MAKE may have more operands than an instruction holds, so its operands are registers in a separate pool, starting at the index it names. MAKE instructions consume the pool in instruction order, without gaps.

* **Terminators.** JUMP target. BRANCH condition, true target, false target. RETURN value, which is 0 in a function that returns `UNIT`. A function records its result type and, for `HEAP`, the element type.

A PARAM may be `VIEW`, `LOAN` or `HEAP`. CALL passes a `VIEW` to the first, or a `LOAN` parameter of its own, shared for the call. It passes a `LOAN` to the second. It passes a `HEAP` to the third, whose register then owns none. The element types are equal in every case. Immutable bindings alias registers without copies. `let mut` uses a slot. A field store is LOAD, a FIELD per outer level, an INSERT per level and STORE. `&&` and `||` lower to a BRANCH around the right operand with the result in a private slot. There are no block parameters. A `region` block is a REGION_ENTER and REGION_EXIT pair in the ordinary block graph, and a RETURN inside regions is preceded by their exits, innermost first. Every release of an owned buffer is a DROP in the block graph, so an emitter or interpreter decides nothing about lifetimes. An assignment to an owner is a DROP of what it still owns and a REFILL.

## Validation

`validate` is the only gate to execution and emission. It treats every count, identity and index as hostile and rejects unless:

* header counts are within limits, `main` is nullary and returns `u64`, function and type symbols are unique and every span is nonempty and inside the file;
* each declaration is a struct or an enum, its members start where the previous one of its kind ended and account for the whole table, and member names are unique within it;
* an enum has an unsigned integer backing and distinct discriminants that fit it;
* each field is a primitive scalar or an earlier declaration, and the recomputed layout is within the size and nesting limits, so no layout is cyclic;
* block, instruction and slot ranges are contiguous and complete;
* PARAMs are exactly the first `arity` instructions of the entry block;
* the inferred marks name only parameters that exist and the result;
* every opcode, result type, element byte, operand count, operand type and slot type is consistent, and results and slots are values;
* a constant is canonical for its integer or `bool` type, or a discriminant of its enum;
* a member index is inside its struct, MAKE names exactly the fields with their types and the operand pool is consumed exactly;
* the scalar members of all struct registers and slots sum to at most 16,384;
* element types are integers or `bool`, and INDEX, SET, SLICE, BORROW, COPY, MOVE, REFILL, CALL, PARAM and RETURN agree on them;
* registers and slots named belong to the same function, and a storage operand precedes its use in instruction order;
* SET and BORROW name writable storage, LEN, INDEX and SLICE readable storage, COPY reads a fixed array and the extents of all ARRAY and COPY instructions sum to at most 4,096;
* every region from 1 to the region count has exactly one REGION_ENTER;
* CALL names an earlier function and matches its arity, parameter types and access, and result type;
* for every `LOAN` or `HEAP` a CALL passes, no other storage argument of that CALL has the same root, where the root of a window is the owner or parameter it was made from;
* every terminator is known, BRANCH takes a `bool`, RETURN matches the function type and every target is a non-entry block of the same function;
* every block is reachable from its entry;
* every block is entered with one region state along all edges, ALLOC names the innermost open region, REGION_EXIT closes the innermost region and no region is open at RETURN;
* along every path to a use, the register has been defined (equivalently, its definition dominates the use) and the slot has been stored;
* no use of a register follows the exit of the region that owns its storage, unless the register was defined again;
* no window, `VIEW` or BORROW result, is used after a write to its root since the window was made, where a write is SET, a CALL that is passed a `LOAN` of that root, a new execution of ALLOC, ARRAY or COPY, or the root giving up its buffer;
* the [ownership rules](#ownership) hold on every path;
* 1 + instruction count + sum of callee costs at every call site ≤ 100,000.

A struct is initialized as a whole: MAKE supplies every field and INSERT starts from a complete value, so no field can be read before it has one.

The path conditions are one forward dataflow to a fixed point, independent of how the frontend laid out blocks: facts that must hold on every path (register defined and live, slot stored) are intersected at joins, stale windows are united, and region states must be equal. Blocks are swept in reverse postorder and only those whose entry facts changed are visited again, so block layout cannot force one sweep per block. The bit sets are sized to each function's registers and slots, and writes and region exits follow per-owner and per-region lists. A host that cannot supply the workspace yields E004, never acceptance. The cost bound limits call expansion and keeps activation depth at most 64. It counts each instruction once, so it does not bound loops: the interpreter budget does. Functions cannot re-enter, so the interpreter and the emitted C give each register, slot and array one place per activation.

### Loans

The rules above give the ownership properties without trusting the frontend:

| Property | Follows from |
| --- | --- |
| Initialization | A loan is made only from storage defined on every path, and elements are always initialized. |
| Aliasing | Distinct roots of one activation are distinct storage or parameters the caller already kept apart, so a callee's exclusive parameter overlaps none of its other parameters. |
| Lifetime | A loan of a buffer dies with its region. A CALL that takes a loan writes its root, which ends that loan and every other window of the root. |
| Width | A loan has the element type of its storage and of the parameter it is passed to, and SET stores exactly that type, so a callee cannot write elements of another width. |
| Escape | No slot, element, result or other instruction accepts a `LOAN`. A callee's own loan goes only to its callees. |

Two things are the frontend's alone: that a `let` without `mut` is not lent, stored to or assigned, since EryIR does not record `mut` for owners, and that a named slice blocks a loan or a move until its block ends even if it is not used again. Neither affects memory safety.

### Ownership

A `HEAP` register is defined exactly while it owns a buffer. The bit that says a register is defined and live therefore also says who owns what, and no second set is kept. The rules are:

* NEW, MOVE, a CALL that returns `HEAP` and a PARAM of type `HEAP` make their register an owner. The register must not own a buffer when one of the first three runs, on any path. REFILL has the same rule for its first operand.
* MOVE, REFILL, DROP, a CALL that is passed a `HEAP` and a RETURN of one take the buffer from their operand. The operand must own one, on every path, and every window made from it becomes stale.
* Every edge into a block brings the same set of owners. Other facts are intersected at a join. A difference in owners is a rejection, because one path would lose a buffer or release it twice.
* At RETURN no register owns a buffer, except the returned one.

| Property | Follows from |
| --- | --- |
| One owner | A buffer is made by one instruction, for one register. Each instruction that gives it to another takes it from the first in the same step. |
| No use after move, no double release | Every use and every DROP needs an owner on all paths, and giving up a buffer ends that. |
| No leak | A register is never overwritten while it owns, joins agree and a RETURN leaves nothing. |
| No move during a loan | A CALL takes no buffer whose root another argument of the same CALL reaches. Loans end with their CALL. A window cannot be used after its root gave up the buffer. |
| No region storage escapes | MOVE, REFILL and DROP take only `HEAP`, a RETURN of storage only `HEAP`, and nothing makes a `HEAP` out of an `OWN`. |
| Identity | A register takes a buffer only from NEW, from another owner or from a CALL, so none can be forged. Element types are compared at each step. |

These hold for paths that return. A trap ends the program at once: each engine then releases whatever is owned, from its own record of it. NEW can trap in two ways, over budget and without host memory, and its register owns nothing in either case.

Each function records which positions of its signature were inferred. That is metadata for inspection and has no effect on execution.

Index, slice, budget, arithmetic and conversion conditions are not proven. Both engines check them when the instruction runs.

Validation trusts the frontend for spelling, identity association, term metadata and correspondence to source bytes. It does not check that EryIR came from any particular source.

## Not provided

No serialized IR input. A proposed encoding would use canonical UTF-8 JSON with ordered arrays, explicit type and op tags, decimal string constants, source digest, byte spans and semantic declaration keys, rejecting unknown versions and validating after decoding. Never serialize padding, pointers or intern indexes as identities. See [invalidation](incremental.md).

Attach effect bounds and obligation identities to semantic operations. Permit check elimination only with replayable evidence. Revalidate transformations and compare values, effect order and first traps. Further backends and verification consumers must model the same operations or reject them.
