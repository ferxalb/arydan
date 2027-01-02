# EryIR 14

EryIR 14 extends EryIR 13 with four reusable read-only bulk byte operations (`FIND_BYTE`, `COUNT_BYTE`, `EQUAL_BYTES`, `PREFIX_BYTES`), exposed only to the standard library as `bulk_find`, `bulk_count`, `bulk_eq` and `bulk_prefix`. All EryIR 13 instruction numbers and meanings are unchanged. None traps, none writes memory, and none touches any host resource.

* `FIND_BYTE` takes a `VIEW` or `LOAN` `u8[]` PARAM, a `u8` target byte and a `u64` start offset, and returns the first matching index `>= from` or `len(bytes)` (`from >= len(bytes)` returns `len(bytes)`).
* `COUNT_BYTE` takes the same operands and returns the count of matching bytes at indices `>= from` (`0` if `from >= len(bytes)`).
* `EQUAL_BYTES` takes two `VIEW` or `LOAN` `u8[]` PARAMs (aliasing allowed) and returns `true` iff both have equal length and bytes.
* `PREFIX_BYTES` takes two `VIEW` or `LOAN` `u8[]` PARAMs (aliasing allowed) and returns `true` iff the second is a prefix of the first.

# EryIR 13

EryIR 13 extends EryIR 12 with nine scalable networking and platform TLS operations (`NETX_BIND`, `NETX_CONNECT`, `NETX_ACCEPT`, `NETX_RECV`, `NETX_SEND`, `NETX_WAIT`, `NETX_CTL`, `NETX_TLS_CONFIG`, `NETX_RESOLVE`) behind `std::netx`, preserving all EryIR 12 instruction numbers and meanings. Written slice parameters (`NETX_RECV`, `NETX_WAIT`, `NETX_RESOLVE`) require `LOAN` access and are tracked as origin writes in validation and flow analysis; read-only parameters require `VIEW` or `LOAN`. `NETX_RESOLVE` forbids aliasing its two slice parameters. All outcomes pack `NetOutcome` above `OUTCOME_SHIFT` and a count or generational opaque handle below it; no OS descriptor or error number is exposed. `uses_network` and `inspect --schema 8` cover `std::netx`. The native backend calls `libery_netx.a` for them on every target that it has, and refuses them with `E504` only for a file [without a linker](native.md#without-a-linker).

# EryIR 12

A program is a module table, a type table and a list of functions. Each function owns contiguous ranges of blocks, instructions and typed slots, and functions partition each table in order. A function's first block is its entry. A block owns a contiguous instruction range and ends in exactly one terminator.

## Modules

There are 1 to 128 modules, numbered in dependency order: the root is last. A module records the length of its source, the position of that source among those compiled and the set of modules it imports, all of which have lower numbers. A program of one file records none of this. A function records its module, whether it is public and whether it is an instance of a generic function, and a type records its module. Spans are offsets in the source of the module that the function or type belongs to. Every instruction and block of a function belongs to its module.

Indices of instructions, blocks, slots, functions and operands are 32 bits. The five large tables are sized to the program and record how many entries they have room for. Generic functions do not exist here: an instance is a function, placed before the first function that needed it, with the name of its generic.

## Types

A type is one byte: `u64`, `bool`, `OWN` (owning element storage), `VIEW` (read-only window), `u8 u16 u32 i8 i16 i32 i64`, `LOAN` (exclusive writable window that lasts for one call), `HEAP` (independently owned buffer), `UNIT` (the result of a function that returns nothing), or `16 + k` for declaration `k`. A declaration records its kind, name identity, source span and a contiguous range of the field or variant table. An enum also records its unsigned backing type. A field records its type and name identity, a variant its name identity and discriminant. A field type is a primitive, an earlier declaration, or `BUFFER + t` (128 + t) for an owned buffer of the primitive `t`. That code exists only in the field table and as the member type of REPLACE.

A struct is an **owning struct** if one of its fields is a buffer or an owning struct. That follows from the field table alone and is recorded nowhere. Its **leaves** are its scalars and buffers in declaration order with nested structs expanded, counted from 0. Its buffers are counted the same way among themselves. No size or offset is stored: `compiler/ir/layout.c` computes them, and the validator, interpreter and emitter each call it. Types and access are always explicit here, whether or not the source wrote them.

A scalar is held in 64 bits, zero-extended when unsigned and sign-extended when signed. An enum is held as its backing type.

## Instructions

* **Registers.** Each instruction except STORE, SET, REGION_ENTER, REGION_EXIT, REFILL, DROP, REPLACE and a CALL of type `UNIT` defines the register with its own index. A register is a scalar, a struct, `OWN`, `VIEW`, `LOAN` or `HEAP`. An **owner** is a register of type `HEAP` or of an owning struct. It owns all it can own, or nothing.
* **Slots.** Typed mutable cells holding a scalar or a struct that owns nothing, private to one activation. LOAD copies a slot into a register. STORE writes one. Storage is never held in a slot. Of what holds storage only an owner is returned.
* **The element byte.** Besides its result type, an instruction has one `elem` byte: the element type of an `OWN`, `VIEW`, `LOAN` or `HEAP` result, of SET and of a REFILL of a `HEAP`, the operand type of a comparison, the source type of CAST, the slot type of STORE and the member type of REPLACE. It is zero everywhere else.
* **Buffers in structs.** LEN, INDEX, SET, SLICE and BORROW name either storage or an owning struct. For the second their target is the index of one of its buffers. For the first it is 0.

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
| MAKE | one register per field, in declaration order. A buffer field takes a `HEAP` of its element type | struct |
| FIELD | struct that owns nothing, member target | the member |
| INSERT | struct that owns nothing, member value, member target | a copy with that member replaced |
| EXTRACT | owning struct, first leaf as target | a copy of the member with the result type, which owns nothing |
| REPLACE | owning struct, member value, first leaf as target | none: the member of type `elem` is released if it owns something, then takes the value |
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
| MOVE | owner | an owner of the same type and `elem`: everything changes hands |
| REFILL | owner that owns nothing, owner of the same type and `elem` | none: the first takes what the second owns |
| DROP | owner | none: every buffer is released, in a struct the last one first |
| READ_IN | a PARAM of type `LOAN`, `elem` `u8` | `u64`, see [host operations](#host-operations) |
| WRITE_OUT, WRITE_ERR | a PARAM of type `VIEW` or `LOAN`, `elem` `u8` | `u64`, see the same |
| ARG_COUNT | none | `u64`, see [arguments and files](#arguments-and-files) |
| ARG_GET | `u64`, a PARAM of type `LOAN`, `elem` `u8` | `u64`, see the same |
| READ_FILE | a PARAM of type `VIEW` or `LOAN` and another of type `LOAN`, both `elem` `u8` | `u64`, see the same |
| CREATE_FILE | two times a PARAM of type `VIEW` or `LOAN`, `elem` `u8` | `u64`, see the same |

Writable storage is an `OWN`, a `HEAP`, a buffer of an owning struct or a PARAM of type `LOAN`. Readable storage is writable storage or a `VIEW`. The result of BORROW is neither: only a CALL can use it.

MAKE may have more operands than an instruction holds, so its operands are registers in a separate pool, starting at the index it names. MAKE instructions consume the pool in instruction order, without gaps.

### Host operations

These three reach the standard streams. The stream is the opcode, so no operand names a descriptor or a call of the system. The operand is a PARAM of the same function, whole. The instruction has no other operand and no target.

Each makes one transfer between the elements of that window, from the first on, and the standard input, output or error. The result is the number of bytes that moved, at most the length of the window, or HOST_CLOSED (2^64 - 1) if nobody reads the stream, or HOST_FAILED (2^64 - 2) for every other failure. A write that moves nothing gives HOST_FAILED. The interpreter gives it too for an answer larger than the window, which a system does not give. For an empty window nothing is asked and the result is 0. For READ_IN another 0 is the end of the input. READ_IN writes the elements that the result counts and no others, and it is a write to its origin like SET. None of the three can trap. In the interpreter its budget may end the run at one, with E003 and before the host is asked, as at any instruction.

They are observable. Each that is not ended so runs exactly once where control reaches it, in program order with all others and with traps, whether or not its result is used.

They came with EryIR 9. Operations, types and their numbers of EryIR 8 are unchanged, and a program without these three is the same in both.

### Arguments and files

These four reach the arguments and the working directory. An operand that is a slice is a PARAM of the same function, whole. No operand names a descriptor, a flag or a call of the system. ARG_COUNT gives the number of arguments. The others give an outcome in the upper 32 bits of the result and a count of bytes in the lower.

| Outcome | ARG_GET | READ_FILE | CREATE_FILE |
| --- | --- | --- | --- |
| 0, done | count bytes were written | the whole file, count bytes | the whole slice, count bytes |
| 1, missing | no such index | no such entry | no such directory |
| 2, small | count is what it needs, nothing was written | the slice is full, the file goes on | |
| 3, large | more than 65,536 bytes, nothing was written | | |
| 4, invalid | | the first operand is not one name, the host is not asked | the same |
| 5, exists | | | something has the name |
| 6, refused | | a link or no regular file | the same |
| 7, failed | | after count bytes | after count bytes, which stay |
| 8, not closed | | after all, count bytes | after all, count bytes |

What a name is and when a file has which outcome is stated for [programs](../language/files.md#files). ARG_GET and READ_FILE write the first elements of their last operand, as many as the outcome says and no others, and each is a write to its origin like SET. The interpreter gives 7 with 0 for an answer of its host that this table does not allow. None can trap. Its budget may end the run at one before the host is asked. They are observable, as the operations on streams are, and stand in one order with them.

They came with EryIR 10. Operations, types and their numbers of EryIR 9 are unchanged, and a program without these four is the same in both.

### Sockets and the clock

These ten are all else that reaches the host. A **cell** is a PARAM of the same function that is a slice of `u8`. The first byte of its window is what a socket belongs to. No operand names a descriptor or a call of the system. CLOCK gives nanoseconds of a clock that does not run backwards. The others give an outcome in the upper 32 bits of the result and a count in the lower.

| Operation | `arg[0]`, `arg[1]` | Does |
| --- | --- | --- |
| CLOCK | | reads the clock |
| NET_LISTEN, NET_CONNECT | endpoint `u64`, `LOAN` cell | puts a listener or a new connection there. The count of the first is the port. The second with a cell whose connection is under way asks after it |
| NET_WAIT | time `u64`, `LOAN` | waits for every socket whose cell is a byte of the window, as that byte asks, and writes what it found into those bytes |
| NET_READABLE, NET_WRITABLE | time `u64`, cell | waits for one |
| NET_ACCEPT | cell, `LOAN` cell | a connection of the first into the second |
| NET_RECEIVE | cell, `LOAN` | bytes into the window |
| NET_SEND | cell, slice | bytes of the window |
| NET_CLOSE | `LOAN` cell | closes the socket |

An endpoint is an IPv4 address above 16 bits of port, and a larger number is invalid. The outcomes are 0 done, 1 nothing now, 2 closed, 3 expired, 4 refused, 5 in use, 6 exhausted, 7 failed, 8 missing, 9 busy and 10 invalid, with the meaning that [programs](../language/network.md#sockets-belong-to-bytes) see. NET_RECEIVE with 0 bytes into a window that is not empty is the end of what comes.

A buffer can hold sockets if it is an owner's or a region's and has at most 1,024 elements. A cell elsewhere is invalid, and so is an empty one. Whatever releases the buffer, DROP, REGION_EXIT, REPLACE, a trap or the end of the program, closes its sockets first, in the order of their places. MOVE does not. A program has 64 places.

NET_LISTEN, NET_CONNECT, NET_WAIT, NET_ACCEPT, NET_RECEIVE and NET_CLOSE are writes to the origin of their `LOAN` like SET. Of those only NET_WAIT and NET_RECEIVE change elements. The interpreter gives 7 with 0 for an answer of its host that contradicts the request. None can trap. They cost what [arguments and files](#arguments-and-files) cost, are observable, and stand in one order with all others.

They came with EryIR 11. Operations, types and their numbers of EryIR 10 are unchanged, and a program without these ten is the same in both.

### Bulk bytes

PUT_BYTES takes a PARAM that is a `LOAN` of `u8`, a place `u64`, and another PARAM of the same function that is a `VIEW` or `LOAN` of `u8`, and gives a `bool`. If the place is at most the length of the first and all elements of the second fit from there to its end, it writes them there and gives true. Otherwise it writes nothing and gives false. The question is asked without a sum that could wrap, so every place has an answer. An empty slice fits at each place up to the length.

It never traps and reaches no host. It is a write to the origin of its first operand like SET, whatever it gives. The two slices share no element, since each call shows that of an exclusive slice and every other argument, and the operands are not the same PARAM. The interpreter takes a unit of its budget for it and, if the bytes fit, one for each 8 of them, rounded up, before it writes any.

It came with EryIR 12. Operations, types and their numbers of EryIR 11 are unchanged, and a program without it is the same in both. Only the library can name it, as `bulk_put`, for [`text::put`](../language/text.md) and the answers of `std::http`.

* **Terminators.** JUMP target. BRANCH condition, true target, false target. RETURN value, which is 0 in a function that returns `UNIT`. A function records its result type and, for `HEAP`, the element type.

A PARAM may be `VIEW`, `LOAN` or an owner. CALL passes a `VIEW` to the first, or a `LOAN` parameter of its own, shared for the call. It passes a `LOAN` to the second. It passes an owner of the same type to the third, whose register then owns nothing. The element types are equal in every case. Immutable bindings alias registers without copies. `let mut` uses a slot. A field store is LOAD, a FIELD per outer level, an INSERT per level and STORE. `&&` and `||` lower to a BRANCH around the right operand with the result in a private slot. There are no block parameters. A `region` block is a REGION_ENTER and REGION_EXIT pair in the ordinary block graph, and a RETURN inside regions is preceded by their exits, innermost first. Every release of an owned buffer is a DROP or part of a REPLACE in the block graph, so an emitter or interpreter decides nothing about lifetimes. An assignment to an owner is a DROP of what it still owns and a REFILL. An assignment to a field of one is a single REPLACE, however deep the field, since the struct stays in its register.

## Validation

`validate` is the only gate to execution and emission. It treats every count, identity and index as hostile and rejects unless:

* header counts are within the program limits and within the room of their tables, `main` is nullary, returns `u64` and, with several modules, is in the last one, and every span is nonempty and inside the source of its module;
* there are at most 128 modules, each at most 65,536 bytes, and each imports only modules with lower numbers;
* every function and type names a module that exists;
* a name of a module is one type, one function or several instances, which agree on whether they are public and differ from one another in the type or element type of some parameter, where a shared and an exclusive slice count as one;
* each function has at most 3,072 instructions, 1,024 blocks, 4,096 slots and 1,024 struct construction operands;
* each declaration is a struct or an enum, its members start where the previous one of its kind ended and account for the whole table, and member names are unique within it;
* an enum has an unsigned integer backing and distinct discriminants that fit it;
* each field is a primitive scalar, a buffer of one or an earlier declaration, and the recomputed layout is within the size and nesting limits, so no layout is cyclic and no struct holds more than 16 buffers;
* block, instruction and slot ranges are contiguous and complete;
* PARAMs are exactly the first `arity` instructions of the entry block;
* the inferred marks name only parameters that exist and the result;
* every opcode, result type, element byte, operand count, operand type and slot type is consistent, results are values or owners, and slots are values that own nothing;
* a constant is canonical for its integer or `bool` type, or a discriminant of its enum;
* a member index is inside its struct, MAKE names exactly the fields with their types and the operand pool is consumed exactly;
* FIELD and INSERT name a struct that owns nothing, EXTRACT and REPLACE one that owns something, with a leaf where a member of the stated type begins, and EXTRACT a member that owns nothing;
* an access to an owning struct names a buffer that it has, with that buffer's element type;
* the leaves of all struct registers and slots sum to at most 16,384;
* element types are integers or `bool`, and INDEX, SET, SLICE, BORROW, COPY, MOVE, REFILL, CALL, PARAM and RETURN agree on them;
* registers and slots named belong to the same function, and a storage operand precedes its use in instruction order;
* SET and BORROW name writable storage, LEN, INDEX and SLICE readable storage, COPY reads a fixed array and the extents of all ARRAY and COPY instructions sum to at most 4,096;
* PUT_BYTES names two different earlier PARAMs of its function with elements `u8`, the first a `LOAN`, and a `u64` between them, gives `bool` and states nothing else;
* READ_IN, WRITE_OUT and WRITE_ERR name an earlier PARAM of their function, a `LOAN` for the first and a `VIEW` or `LOAN` for the others, with elements `u8`, and state nothing else;
* ARG_GET, READ_FILE and CREATE_FILE name earlier PARAMs of their function in the same way, a `LOAN` for what is written, the index of ARG_GET is an earlier `u64`, the two of READ_FILE are not the same PARAM, and all four state no element type and no target;
* CLOCK has no operand. The other operations on sockets name an earlier `u64` where one stands above and earlier PARAMs with elements `u8`, a `LOAN` where one is asked for. The two of NET_ACCEPT and NET_RECEIVE are not the same PARAM. All give a `u64` and state no element type and no target. That two different parameters are separate when one is a `LOAN` is the rule for every CALL below;
* every region from 1 to the region count has exactly one REGION_ENTER;
* CALL names an earlier function and matches its arity, parameter types and access, and result type, and a function of another module only if it is public and the caller's module imports that module;
* the arguments of every CALL are [separate](#separation);
* every terminator is known, BRANCH takes a `bool`, RETURN matches the function type and every target is a non-entry block of the same function;
* every block is reachable from its entry;
* every block is entered with one region state along all edges, ALLOC names the innermost open region, REGION_EXIT closes the innermost region and no region is open at RETURN;
* along every path to a use, the register has been defined (equivalently, its definition dominates the use) and the slot has been stored;
* no use of a register follows the exit of the region that owns its storage, unless the register was defined again;
* no window, `VIEW` or BORROW result, is used after a write to its origin since the window was made, where a write is SET, READ_IN, ARG_GET, READ_FILE, one of the operations on sockets with a `LOAN`, a CALL that is passed a `LOAN` of that origin, a new execution of ALLOC, ARRAY or COPY, a REPLACE that releases the buffer, or the owner giving up what it owns;
* the [ownership rules](#ownership) hold on every path;
* 1 + instruction count + sum of callee costs at every call site ≤ 4,194,304, and no chain of calls has more than 64 functions active.

A struct is initialized as a whole: MAKE supplies every field and INSERT starts from a complete value, so no field can be read before it has one.

The path conditions are one forward dataflow to a fixed point, independent of how the frontend laid out blocks: facts that must hold on every path (register defined and live, slot stored) are intersected at joins, stale windows are united, and region states must be equal. Blocks are swept in reverse postorder and only those whose entry facts changed are visited again, so block layout cannot force one sweep per block. The bit sets are sized to each function's registers and slots, and writes and region exits follow per-owner and per-region lists. A host that cannot supply the workspace yields E004, never acceptance. The cost bound limits call expansion. It counts each instruction once, so it does not bound loops: the interpreter budget does. Functions cannot re-enter, so the interpreter and the emitted C give each register, slot and array one place per activation.

### Loans

The rules above give the ownership properties without trusting the frontend:

| Property | Follows from |
| --- | --- |
| Initialization | A loan is made only from storage defined on every path, and elements are always initialized. |
| Aliasing | Distinct origins of one activation are distinct storage or parameters the caller already kept apart, and windows of one origin are shown to be disjoint, so a callee's exclusive parameter overlaps none of its other parameters. |
| Lifetime | A loan of a buffer dies with its region. A CALL that takes a loan writes its origin, which ends that loan and every other window of the origin. |
| Width | A loan has the element type of its storage and of the parameter it is passed to, and SET stores exactly that type, so a callee cannot write elements of another width. |
| Escape | No slot, element, result or other instruction accepts a `LOAN`. A callee's own loan goes only to its callees. |

Two things are the frontend's alone: that a `let` without `mut` is not lent, stored to or assigned, since EryIR does not record `mut` for owners, and that a named slice blocks a loan or a move until its block ends even if it is not used again. Neither affects memory safety.

### Separation

The **origin** of a window is the storage it reaches: an array, a region buffer, an owned buffer, a parameter, or one buffer of an owning struct, named by the struct's register and the buffer's index. Windows of windows keep the origin. Two origins of one activation never share an element, because each buffer has one owner and each owner one register.

For every CALL:

* an argument that is an owner shares its register with no other storage argument, neither the same owner nor a window into any of its buffers;
* an argument for a `LOAN` parameter has another origin than every other storage argument, or the two are shown to be **disjoint ranges**.

Two arguments are disjoint ranges only if the validator can show it from the instructions that made them. Both must be SLICE or BORROW results that window their origin directly. Then:

1. A bound is expanded into a sum of registers and one number. `u64` ADD and SUB are taken apart, since they trap instead of wrapping and are therefore exact. A CONSTANT up to 4,294,967,295 adds to the number. Everything else, a product or a call included, is a register of its own. LOADs of one slot in one block with no STORE to it between them count as one register. A bound that has more than 16 parts proves nothing.
2. Window *a* ends before *b* begins if the low bound of *b* minus the high bound of *a* has no register with a negative count and a number of at least 0. Every register holds an unsigned value, so the difference is then at least 0.
3. "Ends before" is followed from one window of the CALL to the next, over those with the same origin. That is sound because each of them was checked to end no earlier than it begins.

The proof uses values and not paths. A bound's instruction dominates the window's, which dominates the CALL. If the bound ran again, so would the window before the CALL is reached, so the registers in the proof still hold what the window was made from. The path conditions establish that dominance separately.

EryIR records no claim that two loans are separate. The frontend decides the same question from its own data when it reads the source, and an error there is E301 and never an overlap. Whether the ranges are inside the storage is not part of the proof. SLICE and BORROW check that when they run, before the CALL.

### Ownership

An owner register is defined exactly while it owns something. For a struct that means every one of its buffers, so there is no partly moved state to describe: no instruction takes one buffer away without putting another in its place. The bit that says a register is defined and live therefore also says who owns what, and no second set is kept. The rules are:

* NEW, MOVE, a MAKE of an owning struct, a CALL that returns an owner and a PARAM that is one make their register an owner. The register must own nothing when one of the first four runs, on any path. REFILL has the same rule for its first operand.
* MOVE, REFILL, DROP, a CALL that is passed an owner, a RETURN of one, a MAKE for each owner among its operands, and a REPLACE for a value that is one take everything from that operand. It must own something, on every path, and every window made from it becomes stale. A MAKE that names one owner twice fails at the second.
* REPLACE leaves its struct an owner. It releases and refills the member in one step and makes windows of that member's buffers stale. Windows of the other buffers stay usable.
* Every edge into a block brings the same set of owners. Other facts are intersected at a join. A difference in owners is a rejection, because one path would lose a buffer or release it twice.
* At RETURN no register owns anything, except the returned one.

| Property | Follows from |
| --- | --- |
| One owner | A buffer is made by one instruction, for one register. Each instruction that gives it to another takes it from the first in the same step. EXTRACT copies only what owns nothing. |
| Complete structs | MAKE supplies every field, and REPLACE and moves act on whole members and whole structs, so an owning struct never lacks a buffer. |
| No use after move, no double release | Every use and every DROP needs an owner on all paths, and giving up a buffer ends that. |
| No leak | A register is never overwritten while it owns, joins agree and a RETURN leaves nothing. |
| No move during a loan | A CALL takes no owner that another argument of the same CALL reaches. Loans end with their CALL. A window cannot be used after its owner gave up the buffer. |
| No region storage escapes | Only owners move, are returned or become members, and nothing makes a `HEAP` out of an `OWN`. |
| Identity | A register or member takes a buffer only from NEW, from another owner or from a CALL, so none can be forged. Struct and element types are compared at each step. |
| One place for each buffer | An index names one buffer of a struct through the recomputed layout, so an access cannot reach padding, a scalar or a buffer of another type. |

These hold for paths that return. A trap ends the program at once: each engine then releases whatever is owned, from its own record of it. NEW can trap in two ways, over budget and without host memory, and its register owns nothing in either case. MAKE, MOVE, REFILL, REPLACE, EXTRACT and DROP cannot trap, so no trap finds a struct half made or half moved.

Each function records which positions of its signature were inferred. That is metadata for inspection and has no effect on execution.

Index, slice, budget, arithmetic and conversion conditions are not proven. Both engines check them when the instruction runs.

Validation trusts the frontend for spelling, identity association, term metadata and correspondence to source bytes. It does not decide whether a public signature names a private type, which affects no execution. It does not check that EryIR came from any particular source.

## Not provided

No serialized IR input. A proposed encoding would use canonical UTF-8 JSON with ordered arrays, explicit type and op tags, decimal string constants, source digest, byte spans and semantic declaration keys, rejecting unknown versions and validating after decoding. Never serialize padding, pointers or intern indexes as identities. See [invalidation](incremental.md).

Attach effect bounds and obligation identities to semantic operations. Today a program's effects are the host operations that its entry can reach through calls, which inspection computes. Permit check elimination only with replayable evidence. Revalidate transformations and compare values, effect order and first traps. Further backends and verification consumers must model the same operations or reject them.
