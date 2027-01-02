# Native backend

`emit_native` takes a validated Program and a target and returns a relocatable object, or an error and nothing. The driver has the system linker make an executable of it, or `emit_program` makes [one without](#without-a-linker). No C, assembler, code generation library or run-time code generation takes part. [ADR 019](../adr/019-native-backend.md), [ADR 021](../adr/021-native-memory.md), [ADR 022](../adr/022-checked-optimization.md), [ADR 023](../adr/023-standard-streams.md), [ADR 024](../adr/024-arguments-and-files.md), [ADR 025](../adr/025-sockets.md), [ADR 026](../adr/026-c-libraries.md), [ADR 027](../adr/027-bulk-bytes.md), [ADR 028](../adr/028-direct-executable.md), [ADR 029](../adr/029-native-macos.md) and [ADR 030](../adr/030-darwin-native-core.md) record the decisions, [targets](targets.md) the matrix of targets.

```sh
erydan build FILE --backend native --target x86_64-linux [--app] --out PROGRAM [--no-linker] [--json]
erydan build FILE --native [--app] --out PROGRAM [--no-linker] [--json]
erydan build FILE --host [--app] --out PROGRAM [--json]
erydan build FILE --native (--library | --object) --out OUT --header HEADER [--json]
```

`--native` stands for `--backend native --target x86_64-linux` and for nothing else, on every host. `--host` stands for the system that the driver runs on. For macOS the target is `x86_64-macos` in the first form, without `--no-linker`, and in the third with `--backend native --target x86_64-macos`. What is said here of the file and the system is for Linux, and [below](#macos) for macOS. The rest is the same for both. [ARM64](#macos-on-arm64) has a part of it. The C backend stays the default way to build. `--app` makes an [application](../language/streams.md#applications). The third form makes a [library](#libraries).

## Coverage

Every operation of EryIR 12 on every type that validation lets it have:

| Group | Operations |
| --- | --- |
| scalars | PARAM, CONSTANT, ADD, SUB, MUL, DIV, REM, EQ, NE, LT, LE, GT, GE, NOT, BAND, BOR, BXOR, SHL, SHR, BNOT, NEG, WADD, WSUB, WMUL, CAST, SIZE_OF, ALIGN_OF |
| slots and calls | LOAD, STORE, CALL |
| storage | ARRAY, COPY, LEN, INDEX, SET, SLICE, BORROW, REGION_ENTER, REGION_EXIT, ALLOC |
| structs | MAKE, FIELD, INSERT |
| owners | NEW, MOVE, REFILL, DROP, EXTRACT, REPLACE |
| streams | READ_IN, WRITE_OUT, WRITE_ERR |
| arguments, files | ARG_COUNT, ARG_GET, READ_FILE, CREATE_FILE |
| sockets, clock | CLOCK, NET_LISTEN, NET_CONNECT, NET_WAIT, NET_READABLE, NET_WRITABLE, NET_ACCEPT, NET_RECEIVE, NET_SEND, NET_CLOSE |
| bulk bytes | PUT_BYTES |

Terminators are JUMP, BRANCH and RETURN. Types are all integer widths, `bool`, enums, structs, owning structs, views, loans, region buffers, owned buffers and fixed arrays, as parameters and results wherever EryIR allows them, in one module or across modules, and in instances of generic functions.

The list in native/profile.c is written out. An operation or type that a later EryIR adds is refused with E504 for the whole program, before any code exists, until every stage and the witness know it. There is no fallback to C.

## Stages

| Stage | File under compiler/backend | Turns | Into |
| --- | --- | --- | --- |
| profile | native/profile.c | validated EryIR | the same, or E504 |
| short functions | native/inline.c, check/inline.c | EryIR | the same without calls of [short functions](#short-functions), once for the generator and once for the witness |
| values | native/parts.c | registers and slots | numbered values, and what each instruction reads, writes and copies |
| liveness | native/live.c | one function | which values need a place, their intervals, what lives across blocks |
| facts | native/orders.c, facts.c, carry.c | one function | which checks, reads and divisions the code can do without, and what holds at each block for that |
| allocation | native/allocate.c | intervals | a register or a frame word for each value, an area for each array, and the frame |
| selection | native/x64/select.c, call.c, storage.c, bulk.c | EryIR with places | machine instructions with final operands |
| loops | native/turn.c, native/x64/steady.c | blocks and selected code | the condition of a loop at its end, constants of a loop kept in registers |
| encoding | native/x64/encode.c, native/arm64/encode.c | machine instructions | bytes, and links for calls |
| witness | check/witness.c, machine.c, meaning.c, storage.c, lifetime.c, memory.c, together.c, facts.c, parts.c, term.c, reciprocal.c, bulk.c, decode.c, for ARM64 machine_arm64.c and decode_arm64.c | bytes, EryIR and a claim | accepted or E505 |
| runtime | native/x64/runtime.c, memory.c, host.c, access.c, network.c | | the entry, the trap routine, for programs that allocate the buffers, for those with streams the transfers, and for others arguments, files and sockets |
| library | native/library.c, native/x64/library.c, check/library.c | a program without operations on the host | what it exports, the header, the entries for C and their runtime, and the check of these |
| object | native/elf.c | text and links | an ELF64 relocatable file |
| object check | check/object.c, digest.c | the file and what the witness saw | accepted or E505 |
| link | driver/posix.c | the file | an executable, by the configured linker |
| or image | native/image.c | text and links | an executable without a linker |
| image check | check/object.c, for what is loaded with something check/linked.c | the executable and the object | accepted or E505 |

Functions go through the stages up to the witness one at a time. The workspace is one allocation for each of the allocator, the selection and the witness, sized to the largest function, so memory follows the largest function and the size of the text. Nothing refers to an address, a time or the host, so equal programs give equal objects, whichever compiler built Erydan. How an executable is laid out around that text is up to the configured linker.

**Values.** A register or slot of EryIR is one value if it is a scalar, two if it is storage, an address and then a length, and for a struct one for each scalar in it and two for each buffer, in order of declaration with nested structs expanded. A struct never exists as bytes. It has no address and no padding, so nothing can read padding, and one that is passed or replaced is only a few moves. Element widths and the layouts that `sizeof` and `alignof` report are those of [memory](../language/memory.md#layout).

**Descriptors.** An address and a length are a view, a loan, a region buffer or an owned buffer alike. What may be done with one is decided before the program runs, by the validator and again by the witness, so no tag, count of borrows or flag of ownership exists at run time. SLICE and BORROW add to the address and copy no element. INDEX and SET are one load or store with a scaled index.

**Liveness.** A slot is a value like a register. A LOAD whose slot does not change while its result is used is the slot, and a result that is only stored goes straight to the slot. The dataflow has one bit for each value that crosses a block. It ends after one round for each loop around a block as the frontend lays blocks out, and after at most as many rounds as there are blocks for any other order. Intervals cover a value from its first definition to its last use and never have holes, which is conservative. The result of a call that an owner takes over at once goes to the place of the owner.

**Allocation.** Linear scan. A value has one place for its whole life, so no code ever moves it between two. Twelve registers are lent out, eleven in programs that allocate, where `r15` belongs to the runtime: `rsi`, `rdi`, `r8` to `r11`, and `rbx`, `rbp`, `r12` to `r15`, which a function saves if it uses them. A value that lives across a call gets one of the latter or a frame word. `rax`, `rcx` and `rdx` never hold a value between instructions. When registers run out the value goes to the frame that is touched least for the time it lives, with a use counted eight times for each loop around it, up to five.

**Selection.** Constants are operands where the architecture has room for them. A comparison that only its branch uses leaves its answer in the flags. A narrow operation is computed in 64 bits and checked by extending its low part again. Unsigned division of a value by a constant is a multiplication, with one more bit where the constant needs it, and a shift for a power of two, as is a product by one whose carry nobody asks for. Its remainder is what is left after that quotient, and a quotient and a remainder of the same two values are computed once. A check, a read of an element, a division or a call is left out only as [below](#what-may-be-left-out). No operation is moved, so the order of traps is that of EryIR. Nothing is assumed about loans that may not overlap.

**Encoding.** Every instruction has one form, the shortest. A jump starts short and grows if it must. After eight rounds the rest grow at once.

## Conventions

The convention is private to the functions of one program. Nothing outside can be called, and only the [entries of a library](#libraries) can be called from there. It is the same for every signature:

* The values of the arguments, in order, go to `rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9` and then to words that the caller owns, the first at `rsp` when it calls.
* The values of the result come back in `rax`, `rdx`, `rcx` and then in the same words of the caller, the first of them again at `rsp`. The caller has room for the larger of both.
* An owner is handed over as its address and length. From the call on it is the callee's, and an owner that comes back is the caller's. A loan or view ends with the call or in it.
* `rbx`, `rbp` and `r12` to `r15` are preserved. The stack is aligned to 16 bytes at each call. No red zone and no frame pointer are used.
* A whole register or word holds the canonical form of [EryIR](ir.md), so a narrow value is extended by whoever makes it.

For at most eight scalars and a scalar result this is what System V AMD64 says of integers, but for the extension, which is stricter. For structs, storage and results of more than one value it is not that convention.

No address of a frame is ever handed over for arguments or results, so there is no area whose bounds, alignment or lifetime a callee would have to trust. An address of a fixed array reaches a callee only as a view or a loan of it.

A frame has, from the top: saved registers, the areas of fixed arrays, spilled values, the words for calls. An array takes whole words, and one more above them, so that the address just past its last element is still its own. It is filled or copied when EryIR makes it, a small one word by word and a larger one with one `rep stosq` or `rep movsq`. A frame is taken after the registers are saved, at most a page at a time, and each page is touched before the next is taken, so a stack that is too small ends at its guard page. See [below](#the-stack-and-its-guard).

The code of a trap stands after the last block of its function. It puts `start | code << 20` in `edi` and `end | (module + 1) << 20` in `esi`, with 0 for the root module, and calls the trap routine, which does not return.

## Runtime

A program carries one of eight runtimes, each the same bytes in every program but for the call of `main`. They use no library. Unless the program is an application, they print and end in the same way: a result in decimal with a newline and status 0, a trap as `E401 start end` with ` m2` for a module that is not the root and status 1. An interrupted or partial write is continued. One that fails ends with status 2, or 1 after a trap. This is the behavior of the C backend and of [`run`](../language/semantics.md).

| | Version 1 | Version 2 | Version 3 | Version 4 |
| --- | --- | --- | --- | --- |
| for programs | that allocate nothing | with a region or an owned buffer | as 1, with streams or as an application | as 2, with streams or as an application |
| bytes | 223 | 1,207 | 389 | 1,373 |
| system calls | `write`, `exit_group` | also `mmap` and `munmap` | as 1 and `read`, `rt_sigaction` | as 2 and `read`, `rt_sigaction` |
| state | none | 304 bytes at the bottom of the stack, which `r15` points to | none | as 2 |
| routines | trap | trap, enter, leave, alloc, new, drop | as 1 and read, write, error | as 2 and read, write, error |

| | Version 5 | Version 6 |
| --- | --- | --- |
| for programs | with an operation on arguments | with one on files |
| bytes | 1,506 | 1,894 |
| system calls | as version 4 | also `openat`, `fstat` and `close` |
| state | as version 2, and one word for where the process's arguments are | as 5 |
| routines | as version 4 and count, argument | as 5 and read file, create file |

| | Version 7 | Version 8 |
| --- | --- | --- |
| for programs | with an operation on sockets or the clock | with one on files too |
| bytes | 2,879 | 3,267 |
| system calls | as version 5 and `clock_gettime`, `socket`, `setsockopt`, `bind`, `listen`, `getsockname`, `connect`, `accept4`, `ppoll`, `close` | also `openat` and `fstat` |
| state | as version 5, and 8 bytes for each of 64 [sockets](#sockets) | as 7 |
| routines | as version 5 and those for sockets and the clock | as 7 and read file, create file |

Version 9 is that of a [library](#libraries).

The versions with memory end in the same 291 bytes, which keep [mappings](#mappings-that-are-kept) for the next request.

A program without allocations does no work for memory: no state, no mapping and no reserved register. Fixed arrays need no runtime. Versions 5 to 8 always have the state, as `r15` leads to the arguments through it.

Versions 3 to 8 make the system ignore SIGPIPE before they call `main`, and 5 to 8 SIGXFSZ too. Version 5 is version 4 with another entry, from its call of `main` on the same bytes, and two routines after them. Version 6 is version 5 and one routine with two beginnings after it. Versions 7 and 8 are 5 and 6 with one more part of 1,373 bytes, a larger state and other beginnings of leave and drop. Each of these six has two forms that differ in three constants: whether the end is that of an application, the status of a trap and the descriptor that text goes to. As an application they write nothing for a result and end with it as the status, or with 120 above 119. A trap goes to standard error, with status 121 whatever becomes of the text. The witness knows each form by its own digest.

### Contracts

The witness checks what is asked of a routine. What the routine then does is trusted, and it is this. Any of them may change every register that a call may.

| Routine | Takes | Does |
| --- | --- | --- |
| enter | nothing | opens a region |
| leave | nothing | releases the buffers that alloc made since the last enter that is still open, the newest first, and closes that region |
| alloc | `rdi` elements, `esi` logarithm of their width, `edx` and `ecx` the two halves of the trap without its code | a buffer of the innermost open region |
| new | the same | a buffer that is released by drop |
| drop | `rdi` an address that new returned, once | releases it |
| trap | `edi`, `esi` | releases everything, prints and ends the process |
| read | `rdi` address, `rsi` length | one transfer of at most that many bytes from descriptor 0 to there |
| write, error | the same | one transfer from there to descriptor 1 or 2 |
| count | nothing | how many arguments there are, without the first |
| argument | `rdi` index, `rsi` address, `rdx` length | copies one argument to there |
| read file | `rdi`, `rsi` address and length of the name, `rdx`, `rcx` of the buffer | opens the file, reads it into the buffer and closes it |
| create file | the same, with the data for the buffer | makes the file, writes the data and closes it |
| clock | nothing | the time in nanoseconds |
| listen, connect | `rdi` endpoint, `rsi`, `rdx` cell | makes a socket for the cell, or asks how a connection is |
| wait | `rdi` time, `rsi`, `rdx` cells | waits for all that ask, and answers in their bytes |
| readable, writable | `rdi` time, `rsi`, `rdx` cell | waits for one |
| accept | `rdi`, `rsi` cell of the listener, `rdx`, `rcx` cell | the next connection |
| receive, send | `rdi`, `rsi` cell, `rdx`, `rcx` slice | one transfer |
| close | `rdi`, `rsi` cell | closes the socket |
| return | nothing, with `rsp` at the state | only in a library: ends a call |

read, write and error give in `rax` what a [host operation](ir.md#host-operations) results in. For length 0 they make no system call. They repeat a call that a signal interrupted. No other memory changes. They cannot trap.

count, argument, read file and create file give in `rax` the result of [their operation](ir.md#arguments-and-files). The argument routine reads what the system put above the stack of the process: it believes the number of arguments and that each ends with a null, and it looks at no more than 65,537 bytes of one. The file routine copies the name to its own frame of 264 bytes while it checks it, so the file that is opened has the name that was checked. It puts the status of the file into the same place, looks only at the kind, and then makes one call of `close` on every way out after a successful `openat`. A call that a signal interrupted is made again, `close` excepted. Neither writes past the length it was given, and the byte that is read to find the end of a file goes to that frame. They keep the registers that every call keeps.

alloc and new return in `rax` the address of that many elements. All are 0, they are aligned to 8 bytes, and they overlap no other live buffer, no frame and not the state. An empty buffer has an address too and counts as one. Before anything changes they check, in this order:

1. More than 1,048,576 live elements, or more than 4,096 live buffers, both counted over regions and owners together: E405.
2. No memory from the system: E406.

After either, all counts are as before, and the first trap is what the process reports. The number of elements is bounded before it is multiplied by the width.

### Sockets

The state has 64 places. One holds a descriptor and how far the byte that the socket belongs to is from the start of the blocks. A buffer that can hold sockets has at most 1,024 bytes and so lies in the block of its record, and the address of a byte leads to the buffer without a search. In versions 7 and 8, drop and leave close the sockets of each buffer before they release it, and the end of the process closes the rest. Programs without sockets have the routines without this.

Every descriptor is made nonblocking and closed on `exec`. Only wait, readable and writable wait, with one `ppoll` on a table of at most 64 entries on the stack. The time left is computed again after a signal. No routine allocates, maps memory or keeps anything but the places. All use at most 640 bytes of the stack.

A program that takes its buffers at the start and reuses them so makes no request for memory afterwards. For [server.ery](../../examples/system/server.ery) the tests of a run count four mappings at the start and none for a request.

### Memory

The first allocation maps the **arena**: a table of 4,096 records and as many blocks of 1,024 bytes. A buffer of at most 1,024 bytes lies in the block of its record and is cleared when it is handed out. There is a block for every buffer that the budget allows, so blocks cannot run out while the budget has room, and no request is refused because of them. A larger buffer has an anonymous mapping of its own, which comes back to the system when it is released, [with some kept](#mappings-that-are-kept) for the next request. All mappings are private, readable and writable and never executable.

Blocks are there because of a measurement: a mapping made and returned costs about 3 microseconds and a block about 25 nanoseconds.

At the end of the program and before a trap is printed, every mapping is returned. That needs no record of what a pending function owns: a value in transit between two functions, a struct half made or an owner whose release was not reached lies in a mapping that the runtime knows. The order of releases cannot be observed then. State that contradicts itself, a release of something that is no live buffer and a buffer that is left when `main` returns stop the process at `ud2`. No accepted program reaches one.

The state lies in the frame of the entry. No function may name `r15`, form an address from `rsp` outside its own areas or make one of a number, so none reaches it.

## Witness

The witness shares no code, table or conclusion with the generator. It reads the validated EryIR, the final bytes and a claim: where blocks start, which values cross them, where those lie and where arrays lie. The claim is not believed, and one with another number of values or blocks than the function has is refused unread. Each function is checked before the next is made:

1. **Bytes.** Only instructions that a function may contain are known, each in one form, the shortest. No address is absolute or relative to the instruction, and only moves, stores, extensions and `lea` may name memory other than a word of the frame.
2. **Values.** Every register, frame word and flag holds a term over the values that entered the block, or nothing known. Machine code and EryIR are followed together, and each check, call, result and branch condition of EryIR must have the same term as what the code tests, passes or returns. A word that was not written in this block or claimed at its entry cannot be read.
3. **Memory.** See [below](#the-memory-model).
4. **Edges.** A value that a block expects must be in its claimed place on every way in, loops included. A branch goes to the start of the block that EryIR names, or to a trap with the code, span and module of the check at hand.
5. **Calls.** A call goes to the function that EryIR names or to the routine that the operation needs, with every argument in its place, and to nothing else. Nothing survives it but what the convention preserves.
6. **Convention.** Registers of the caller are changed only if saved, and are restored in order. `r15` is never named in a program that allocates. The stack is aligned, taken in touched steps and released whole.
7. **Object.** The file holds exactly the text that was checked, one relocation for each call with the right target, no symbol from outside and no section that is writable or executable besides. The runtime is one of those that were reviewed, in the form for the mode that was asked for, by the SHA-256 of all its bytes, and a call can reach it only at the start of a routine that this version has. The relocation field was 0 when checked.
8. **Image.** The linked file is a static executable whose one executable segment is that text with every link resolved, followed at most by `int3`. No segment is writable, the stack is not executable, there is no interpreter and the entry is the runtime's. Segments lie as a loader needs them: in ascending order, at the same distance into a page in file and memory, on no page of another segment, above the lowest 64 KiB and below 4 GiB. What is published is a copy of the bytes that passed and not the linker's file.

### The memory model

**An address is a term of its own kind.** It has a name at its root and then an index, a scale and a distance. The only roots are an array of the frame, a parameter or value that EryIR types as an address, and the result of alloc, new or a call. Arithmetic, comparison, extension and division of an address have no term, so code that does any of them is refused, and no number ever becomes an address. An address is therefore never printed, stored in an element or branched on.

**Accesses.** Each read, write, fill and copy of memory is an event. It must come in the order of EryIR and have the root, index, scale, distance, width and extension that EryIR says there. A write must hold the term of the value. No event of the code may be left over. An element is known only as [below](#what-may-be-left-out).

**Bounds.** Before an access the code must have tested the index against the length that belongs to that address, with the trap of that operation, and before a window its two bounds in order. A check may be missing only if it cannot fail: one constant against another, `x < x` or `x < 0`, both without sign, or what the [orders](#what-may-be-left-out) of the block show. A window's length is the difference of its tested bounds, so it cannot wrap. The index is below the length and the length is bounded by the allocation, so scaling the index cannot wrap either.

**Initialization.** alloc and new return zeroed memory by contract. An array of the frame counts as made only on blocks that every path reaches through its ARRAY or COPY, which the witness works out for itself, and those must write every word of it.

**Permission.** A write through a view, a loan from one and a view for a parameter that is written are refused.

**Regions.** alloc takes the innermost open region. The witness works out from EryIR which region is open at the start and end of each block, the same on every way in, and refuses an allocation that names another one, a region that closes before one opened later, one that opens inside of itself, and a return while one is open.

**Loans of one call.** Two loans, or a loan and a view, that come from the same storage have to be shown apart: the bound where one ends, taken apart into sums and differences of values that cannot have wrapped, is at most the one where the other begins. Two owners, or an owner and a window into it, are refused.

**Lifetime.** The witness forgets a value when what it refers to ends: an owner when it is moved, released, passed or returned, a region's buffers at its exit, and every window into a buffer when that buffer is written, lent for writing, given up or made again. A forgotten value has no term, so no later use can match, and a block may not expect one. Which windows come from which buffer is worked out from EryIR.

**Ownership.** No operation may leave an owner in two places. A call may not take one owner twice, nor together with a window into it. A new owner may not take the place of one that is still held. When a function returns it may hold none, and a block that can still lead to a return must be told of every owner that is held when it is entered. drop must get the address of the very buffer, and the buffers of a struct go last to first. So on every path that returns, each buffer is released or handed on once.

**What this shows.** For an accepted function, each block of the code computes the terms of its EryIR block and touches memory as that block says, under the witness's own account of the architecture, of EryIR and of the contracts above. It is a structural check made on every build. It is not a proof of equivalence, and nobody has verified the witness. It is tested: see [testing](../testing.md).

Terms are equal if they are built alike, and by a short list of rules in check/term.c: operands of commutative operations in any order, the negation of a condition, operations on two constants, a power of two as a shift or mask, a remainder as `a - a / b * b`, and a multiplication that stands for a division. The last has two forms, with a multiplier of one word and with one of a bit more. Either is accepted only after the witness has worked out the divisor from the multiplier in full width and found the error small enough for every operand.

### Host operations

For READ_IN, WRITE_OUT and WRITE_ERR the witness requires, from EryIR and the bytes alone:

* a call of the routine for that very stream, at the place of the operation. A second call, a missing one, one of another routine and one in another order are refused, because each call in the code must be the next that EryIR has;
* the operand to be a parameter of the kind that the operation allows, with elements `u8`, whatever validation said;
* `rdi` and `rsi` to be the address and the length of that parameter, all of it;
* that the window is still one;
* the result to be a new value that nothing is known of.

After the call only the registers that a call keeps hold anything, and no element is known, for writes too. After READ_IN no window that was made from that storage before may be used. No claim can leave out a host operation, and nothing about its length or its result needs to be believed: a program that uses the count as an index has its check like any other.

### Arguments and files

For ARG_COUNT, ARG_GET, READ_FILE and CREATE_FILE it requires the same, with the registers of [each routine](#contracts): the value of the index, and of each slice the address and the whole length, of parameters of the right kind that are not the same one where a file is read. After ARG_GET and READ_FILE no window made before from what they write may be used. That the name and the buffer lie apart rests on the checks of every call, which the witness makes for all exclusive slices.

A program's object must have the runtime with exactly the routines that its operations need. One without files that could open some is refused, and so is one without arguments that could read them, though its code calls neither.

### Sockets and the clock

For the ten operations it requires the same: the routine of the operation, the endpoint or time in its register, the address and the whole length of each parameter, of the right kind and not the same one where two are named and one is written. After an operation with a loan no window made before from its storage may be used. The object must have a runtime with sockets if and only if the program has such an operation.

### Copies of bytes

PUT_BYTES is one fixed sequence of 141 bytes, the same at every place. native/x64/bulk.c has it for the generator with a comment for each instruction, and check/bulk.c once more for the witness. It takes the address and length of what is written in `rdi` and `rsi`, the place in `rdx`, and the address and length of what is read in `rcx` and `r8`, and gives 1 or 0 in `rax`.

* The place is compared with the length and then the length of the source with the rest, before any address is formed.
* From 1024 bytes on `rep movsb` copies them all. Fewer, but 16 and more, go 16 at a time through `xmm0`, by `movups`, which needs no alignment. The last 16 go once more as a whole, over bytes that are there already.
* 8 to 15 bytes are two moves of 8 that overlap, 4 to 7 two of 4, and 1 to 3 the first, the last and the middle one.

So no byte outside of either slice is read or written, whatever the length, and no word of the stack. `rax`, `rcx`, `rdx`, `rsi`, `rdi`, `r8`, `r9`, `xmm0` and the flags hold nothing known afterwards, all of which a call may change too. No other generated code or runtime uses an `xmm` register.

The witness does not follow the sequence: it has a loop and instructions that the decoder refuses. It takes the 141 bytes as one step if all of them are there, within one block, and refuses everything else that begins like them. No jump can lead into the middle, since each goes to the start of a block or to a trap. Then it requires, from EryIR alone:

* two parameters that are not the same one, the first a loan and both of `u8`, whatever validation said, so the check of each call has shown them apart;
* each of the five registers to be the address, the length or the place that the operation names;
* the result to be a new value that nothing is known of, and no element and no window into what is written to be known after it.

What the 141 bytes do is trusted like the contract of a routine, and tests follow them through every length up to 70 and longer ones with an account of each byte.

### Read-only bulk byte operations

`FIND_BYTE`, `COUNT_BYTE`, `EQUAL_BYTES` and `PREFIX_BYTES` lower to four fixed machine-code sequences in `native/x64/bulk.c` (independently mirrored in `check/bulk.c`) and to four in `native/arm64/bulk.c` (mirrored in `check/decode_arm64.c`), [described below](#macos-on-arm64). On x86_64:

* Parameters arrive in `rdi`, `rsi`, `rdx` and `rcx`; the result is returned in `rax`.
* Each sequence preserves `rbx`, `rbp`, `rsp` and `r12`–`r15`, touches no stack word, and reads strictly within `[ptr, ptr + len)` with zero out-of-bounds vector loads (including tails and page boundaries).
* SSE2 is the baseline. `FIND_BYTE`, `EQUAL_BYTES` and `PREFIX_BYTES` look at the first 16 bytes alone, so an early answer costs no more, and then at 64 at a time from an address that is a multiple of 16. `COUNT_BYTE` has a branchless scalar tail.
* Only `FIND_BYTE` and `COUNT_BYTE` have an AVX2 loop, for 8192 bytes or more that remain. Each verifies `CPUID(1)` (`OSXSAVE` and `AVX`), `XGETBV(0)` (OS saves XMM and YMM) and `CPUID(7,0)` (`AVX2`) before it, preserves `rbx` in a register, falls back to SSE2 otherwise, and issues `vzeroupper` after it. The question is asked by each such call, because a program without buffers has no writable state that could hold the answer. The comparisons ask nothing.
* The sizes are 415, 364, 316 and 322 bytes. `PUT_BYTES` has 164 and uses `rep movsb` from 1024 bytes.
* Each x86_64 sequence begins with a `0x31` opcode form refused by `check/decode.c` and is accepted by the witness only as a complete exact byte match inside one block. None invalidates existing memory windows or known elements.

### Short functions

A call is replaced by the body of its function if the function

* is in the module of the caller, as a trap names the module of the function that it is in;
* has a parameter, one block and no slot, and gives something that is not a parameter;
* takes, computes and returns only integers and truth values, with CONSTANT, NOT, CAST, arithmetic, comparisons and operations on bits, and with calls that are replaced themselves;
* has at most 12 instructions after that, its parameters not counted.

Calls are taken in written order while the caller stays within the limit of instructions for a function and the program within that for a program. A later one stays a call. `+`, `-`, `<<` and `>>` without sign of a body that is put in become a constant if the call gives them constants and they do not trap. Each instruction keeps its place in the source, so traps are the same.

The generator does this in a copy of EryIR for itself. The witness does it from the validated program, by another implementation in check/inline.c, and compares the code with what it has read. A claim counts registers and instructions of that program. The functions themselves stay in the text. Tests compare the two copies for every generated program and require that validation accepts them.

### What may be left out

A claim may say that a check of an instruction is missing, or its read of an element, or a call, and it may state facts for the start of a block. All of it is refused unless the witness shows it, from EryIR and the terms that the code has computed.

**Orders.** An order says that a value and a constant are at most another value, as whole numbers without sign. A block starts with the orders claimed for it. A check that passed adds one, whether the code has it or not, and so do the branch that was taken and the operations whose result has an evident bound: addition, subtraction, remainder, division, shift and `&`. A check may be missing if the longest path along the orders, from 0 too, shows that it passes. An addition or a multiplication may do without its check of the carry only in 64 bits, if bounds of both operands or an order above one of them exclude it. Orders that contradict each other mean that the block is never reached.

**Facts on edges.** A fact is an order, an element that a value is equal to, or a division whose result is already in its place. The first block has none. For every other block, each edge that leads to it has to show each of its facts with what holds at the end of the block it leaves and with the branch taken. For a loop that is induction: the way in shows the beginning and the way back the step.

**Elements.** What is read or written at an address stays known until a write that may reach it. Two addresses are apart only if they lie in different arrays of the frame, or in the same storage at the same index but for constants, at least a width from each other. A read may be missing if the address, as a term, and the type are the same. A call, an allocation, a fill, a copy, a release, a replacement and the end of a region forget every element.

**Calls.** A call may be missing if it hands over nothing and its function has no slot, one block and one instruction, which is CONSTANT, SIZE_OF or ALIGN_OF and what it returns. The witness looks at the function in EryIR for each such call, and the result is that constant wherever it is used. Such a function cannot trap, write or go on without end, so nothing else is lost with it. The function itself stays in the text.

**Bounds.** A block has at most 32 facts, the witness keeps at most 640 orders over 512 values and 16 elements, and the generator fewer. What does not fit is not left out. An order whose constant passes 2^61 is not used.

**When a claim is refused.** The generator makes the function once more with every check, read, division and call, and the witness judges that code as it does any other. A second refusal is E505. Lack of memory is reported as such and never leads to either.

What is not left out, though it could be: checks of products beyond 64-bit bounds, checks on signed values, the overflow of narrow signed operations or narrow unsigned operations without proven bounds (proven unsigned narrow `ADD`/`SUB` bounds are checked by `narrow_fits`), reads across calls, and calls that are neither of a constant nor of a [short function](#short-functions).

### What it does not cover

* The rules for terms, the account of each instruction and of each operation, and the decoder, which are trusted.
* The bytes of the runtimes and of a copy of bytes. The witness compares them and does not follow them. Tests run them in an emulator beside a model, and the copy also between pages without access.
* That EryIR is well formed: the types of operands, parameters and slots, and the place of each operation.

* A buffer that is still held where the program can no longer return. Nobody is told of it, it cannot be used wrongly, and a trap releases it.
* The limits of a whole program, such as its struct members and call depth, which the validator counts.
* What else lies in the file on the first and last page of the text. The system maps whole pages, so such bytes can be executable, but no checked instruction leads to them and the runtime ends the process.
* Termination and time, and the depth of the stack, which validation bounds by calls, names and array elements.
* The kernel with its loader and its mappings, the processor and the file after it is published.

## Without a linker

With `--no-linker` native/image.c writes the executable from the text and links of the object, and no tool is started. The file has:

| Bytes | |
| --- | --- |
| 0 to 63 | the header: ELF64, x86-64, an executable at a fixed address, its entry, and two segments |
| 64 to 119 | the segment of the code, from 4,096 in the file at `0x401000`, to be read and run |
| 120 to 175 | a stack that does not run |
| 176 to 4,095 | 0 |
| from 4,096 | the text of the object with the distance of each call filled in, and `int3` to the end of its last page |

It has no section, symbol, note, data, interpreter or date. Only the pages of the code are mapped, and each byte of them is in the file, so nothing else can be executable, as it can in [a file of a linker](#what-it-does-not-cover).

The object is made and checked as always. The file then has to pass the check of a linker's file against that object, which compares the code, each link and the entry. For a linker's file that check has to allow what linkers do differently. For this one there is a second one, `witness_direct`, that states each field of the headers, the zeros and the size, so one object has one file and any other bit is E505. What the driver publishes are those bytes.

The driver takes the option on every host with files, also where no linker for the target is there, and the bytes are the same. The [record](../../schemas/build.v7.json) has the digests of both.

## `std::netx` on Linux

The nine operations of EryIR 13 are calls of `ery_netx_*` by System V AMD64, in `libery_netx.a`, which is C and made with Erydan. The driver links the one that stands beside it, as it does [for macOS](#macos). A program without these operations is static and has nothing of what follows.

**The start.** The archive stands on the C library, which has to be ready first. So the text begins at `_start` with 36 bytes (native/x64/linked.c) that call `__libc_start_main` by its documented interface, with what the kernel and the loader gave them. That calls `main` of the C library's view, which is two pushes: the count of the arguments is then where every runtime looks for it, and the same runtime as in a static program follows. Only the address of the arguments is one step further away, so the one instruction that reads it is a call of a routine of 10 bytes at the end. The runtime still enters the kernel by itself and ends the process with `exit_group`, so the C library runs nothing at the end. The distances of the routines from the entry grow by 36 and their contracts are unchanged.

**The object** has undefined global symbols behind the entry for the functions that it calls, in the order of check.h, and their relocations are `R_X86_64_PLT32` like all others.

**The executable** is one that the loader puts anywhere (`-pie`), linked without any file of the C compiler. It needs the C library and, if Erydan was built with OpenSSL, `libssl` and `libcrypto`. All pointers into them are filled in before the program starts and then protected (`-z now -z relro`).

**The witness** has each of the eleven runtimes that such a program can have by a digest of its own, which also covers the place of the one call of `__libc_start_main`. Whether that form has to be there follows from EryIR. Of the file (check/linked.c) it requires:

* segments on pages of their own, of which one can be run and another one written, a stack that is not executable, no storage of threads, and the loader of the system by its path;
* a dynamic table with no entry but those that the list in check/linked.c has. So no code runs at the start or the end but that of the libraries, no place is named to look for them, and none changes the code. Every library is the C library, its threads or OpenSSL;
* that the loader changes only pointers in the segment that is written, in four forms;
* the text of the object, byte for byte but for its distances, each of which leads where the object says. The call of `__libc_start_main` leads to one jump through a pointer that is protected and that the loader fills with the address of the function of that name and with nothing else. Each call of `std::netx` leads to a function of that name in the symbol table, outside of the text and inside of the segment that runs.

Not compared is the code of the archive, which the driver vouches for, as on macOS. `--no-linker` stays E504 for these programs.

## macOS

A program for `x86_64-macos` has the functions of the one for Linux, byte for byte, and is judged by the same witness. What differs is what is around them.

**The runtime** is that of the table [above](#runtime), at the same distances. Each `syscall` with the number before it is a call of an adapter that follows the runtime, in native/x64/darwin.c. The entry has two instructions more, as the loader calls it with the count and the address of the arguments. An adapter

* keeps the registers that the kernel of Linux keeps, gives its result or an error below 0 by its number in Linux, and 5 for one that has none;
* calls one or a few documented functions of libSystem, with the stack at a multiple of 16, and uses at most 144 bytes of the stack besides what they do;
* makes the differences between the systems good: the flags of a file, where `fstat` puts the mode, the flags of a socket after it was made, the bytes of an address, a deadline in milliseconds, which is rounded up, a connection that was refused, and `accept` without a free descriptor.

| Program | Runtime with adapters, bytes | Functions of libSystem |
| --- | --- | --- |
| allocates nothing | 384 | `write`, `_exit`, `__error`, which has the address of `errno` |
| with buffers | 1,493 | also `mmap`, `munmap` |
| streams, without and with buffers | 647, 1,756 | also `read`, `sigaction` |
| arguments | 1,899 | as with streams and buffers |
| files | 2,434 | as arguments, and `openat`, `fstat`, `close` |
| sockets or the clock | 4,612 | as arguments, and `clock_gettime`, `socket`, `fcntl`, `kqueue`, `accept`, `setsockopt`, `bind`, `listen`, `getsockname`, `connect`, `getsockopt`, `poll`, `kevent`, `close` |
| both | 5,115 | all of these |
| a library | 1,308 | `mmap`, `munmap`, `__error` |

#### Mappings that are kept

A mapping made and returned costs about 4 microseconds here, and about 2 on Linux, so both keep some for the next request: the adapters of `mmap` and `munmap` here, and there two routines behind the runtime that stand in the place of the two system calls (native/x64/kept.c). A mapping of up to 256 KiB is made as large as its class, a power of two from 4 KiB, of which there are seven. At its release it goes on the list of its class if that has less than 256 KiB: 64 mappings of the first class and one of the last, so at most 1,792 KiB are kept. The next request of the class takes the one released last and clears every byte that was asked for. A larger mapping goes to the system both ways.

The heads of the lists and their lengths are in a page behind the arena, which is mapped and returned with it. A mapping on a list has the address of the next in its first 8 bytes. When the arena is returned, at the end and before a trap is printed, all that is on the lists is returned first. A mapping that the system refuses is refused to the program as before, and the lists are not emptied for another try. What the runtime asks for is the same on both systems, so its routines, their distances and their contracts are too. ARM64 has [its own classes](#macos-on-arm64).

**The object** is a Mach-O relocatable file with one section of code, for macOS 13 or later. Calls within the text are complete in it. A relocation is there only for a call of the system. It has the global symbol `_main`, or `_ery_NAME` for each export of a library, and the undefined ones for what it calls. Before these it has a local symbol for the start of each function, `_ery_f0` and on, and of each routine. No name comes from the source but those of exports.

**A wait** for more than one socket asks a kqueue that the program opens once and keeps (native/x64/queue.c). It is told only what changed since the last wait. `poll` is asked for one socket, after any failure of the queue, and while a quarter of the sockets or more had an answer the last time. `accept` without a free descriptor lends the one of the queue for its question. The queue ends with the process.

**The executable** is made by the linker that the configure found, with its SDK. The driver gives it no path of the user and nothing from the environment.

**The witness** has the bytes of each runtime with its adapters by a digest of their own, which also covers where each function of libSystem is called and which one it is. So no call can go to another function than the one that was reviewed. The object has one form, and any other bit is refused. In the executable these are required: the segments `__PAGEZERO`, `__TEXT`, `__DATA_CONST` and `__LINKEDIT` in this order without a gap, of which one can be run and it cannot be written; in the one that runs, the text of the object with its distances, one jump for each function and zeros elsewhere; a pointer for each jump, bound by name to `/usr/lib/libSystem.B.dylib` and to nothing else; the entry at `_main`; and no load command besides those listed in check/macho.c, so no second library, no search path, no initializer and no variables for the loader. Not compared, as nothing follows them to code, are symbols, the export table, the identity, the versions of the SDK, the tools and the library, and the indirect symbol numbers.

**Not there:** a file without a linker, lines of the source for a debugger, and a signature, which this processor does not ask for.

### macOS on ARM64

`aarch64-macos` takes every program that `x86_64-macos` does: arguments, files, sockets, the clock, `std::netx` and libraries for C included. `--no-linker` is E503. The record is [version 9](../../schemas/build.v9.json), or [version 12](../../schemas/build.v12.json) for a library and a program with files or sockets.

Everything up to the selection is that of x86-64. native/arm64/encode.c turns each selected operation into one or a few instructions, with `x16` and `x17` for what one of them needs in between. `x18` is the system's and is never touched, `x29` and `x30` are kept as Darwin asks, and `sp` is a multiple of 16. A result of a function is in `x8`. Pages are 16 KiB, and a frame is still taken in steps of 4 KiB.

native/arm64/runtime.c, kept.c, access.c and network.c are a runtime of its own that calls libSystem by the convention of the system: the stack at a multiple of 16, arguments behind the named ones of `fcntl` and `open` on the stack, `x18` untouched. The state is in `x24`, which C keeps. Its sources are C for the reader in host_source.c, which no build compiles. The witness knows it by digests and reads functions with a decoder and an account of the processor of its own, which gives terms to the same rules for EryIR. In the executable it also requires the three instructions of each jump to the system and a signature, which the linker makes and the kernel checks. The witness does not read the signature.

| Program | Runtime, bytes |
| --- | --- |
| allocates nothing, without and with streams | 284, 476 |
| with buffers, without and with streams | 1,604, 1,796 |
| arguments | 2,000 |
| files | 3,000 |
| sockets or the clock | 5,560 |
| both | 6,560 |

**`std::netx`** is nine calls into `libery_netx.a` by the convention of Darwin, whose result is in `x0`. The generator moves it to `x8`. The driver links the archive that stands beside it, and the witness follows each `bl` and each jump of three instructions as for the system.

**Operations on bytes** use vectors of 16 bytes, which every ARM64 processor has, so nothing is asked of the processor. A slice of 16 bytes or more is read 16 at a time by loads that need no alignment, and what is left at its end is read once more as its last 16 bytes. A shorter one goes a byte at a time, and `PUT_BYTES` in two or three moves that overlap. No byte outside of a slice is read or written. They change `v0` to `v2`, which nothing else here uses, and none of the registers that C keeps. The witness accepts each only as a whole.

**Mappings that are kept** have five classes, from the page of 16 KiB to 256 KiB, and up to 256 KiB on the list of each: 16 of the first and one of the last, so at most 1,280 KiB. All else is as [above](#mappings-that-are-kept).

## Libraries

What C sees is stated for [users](../language/library.md). The functions are made and judged as those of a program that allocates, whether they do or not, so `r15` is the state's in all of them. The text then has an entry for each exported function and the runtime, version 9 with 1,168 bytes. `main` has code and no entry.

**An entry**, which is all that is called from outside:

1. pushes `rbx`, `rbp` and `r12` to `r15`, takes 312 bytes and points `r15` at them. These are the 304 bytes of the state and a word for the address of the result. It clears the five words of the state that are read before they are written;
2. compares the length of each slice with 1,048,576 and goes to the trap routine with code 410 and span 0 if one is above;
3. keeps the address of the result, which is the last argument;
4. puts the arguments where the private convention has them, which are the same registers and then the stack, each narrow one extended from its own width and a `bool` from its lowest bit, with 8 bytes more where the stack would not be aligned;
5. calls the function, puts `rsp` back at the state, stores the result with its own width and jumps to return.

For macOS the global symbols have one more underscore, as every name of C has there, the object is [Mach-O](#macos), and its only undefined symbols are `_mmap`, `_munmap` and `___error`. The first two set `errno` where the system refuses, so their adapters put back what it was, and it stays the caller's as on Linux.

**The runtime** has the routines for buffers of version 2 at other distances, with one change: a mapping that the system does not take back is left. return checks that no buffer or region is left, unmaps everything and gives 0 in `rax` and `rdx`. trap unmaps everything from wherever it is called, drops all frames below the entry and gives the code and start in `rax` and the end and module in `rdx`, as C returns a struct of four 32-bit integers. Both restore the registers of the caller. There is no `syscall` but for `mmap` and `munmap`.

**The witness** decides from EryIR which functions have an entry, writes down the bytes that each has to have from the types alone, and compares them, the extension and the check of every argument included. It requires that every call of a function and every jump to a routine is one of the links it saw. In the object it requires a global symbol `ery_` and the name in the source for each entry, at its beginning, no other global one and none that is undefined. The archive is made by the driver around the object that passed.

**On ARM64** the same holds with these differences. The entry keeps `x19` to `x30` in 96 bytes, takes 320 for the state and the address of the result, and points `x24` at them. C hands over eight integers in registers and lays each further one at a multiple of its own size, as Darwin has it and AAPCS64 does not. The functions take six, so the entry moves the others. The trap comes back in `x0` and `x1`. check/library_arm64.c says again what each instruction of an entry has to be.

An entry goes down 368 bytes with its return address and the registers, and the pushes for arguments write each word, so the rule for the [guard](#the-stack-and-its-guard) holds from the caller's frame on.

**A dynamic library** of Linux is made with `-shared` from the same object and needs no other library. check/linked.c requires a name that is that of the file, no loader, no library and no change by the loader at all, a segment that runs with exactly the text of the object, and a hash table by which each global symbol of the object is found at its place, and no other symbol.

**A dynamic library** of macOS is compared with the object as an executable is ([above](#macos)), with these differences: it has no zero page, loader or entry, it has a name, its export trie offers exactly the global symbols at their code, and one whose code calls nothing of the system has no pointers and no jumps. Only check/macho.c decides.

## The stack and its guard

No path writes below a guard page of 4,096 bytes without a fault in it. Every write to a frame is one aligned word of 8 bytes, or lies in an area of the frame that the function has taken already. A write that lies at most 4,096 bytes below the lowest word written before cannot land under a page that lies between them. So it is enough that no first write to a new depth goes further than that, and the witness checks it for each function:

* `gap` is the distance from the lowest word written so far down to `rsp`. A function begins with 0, because the call has just written its return address there.
* A push writes the word that `rsp` comes to be at. The gap stays 0.
* A step of `sub rsp` is at most 4,096 bytes and allowed only while the gap is 0. The write to `[rsp]` after it makes it 0 again.
* What is left at the end of the prologue may be at most 4,088 bytes. The body moves `rsp` only by a call, to a function or to the trap routine, which writes one word below it, at most 4,096 bytes below the lowest one. A function that calls nothing writes only within its frame.
* The epilogue only goes up, and a later call starts from a depth that has been written or passed in this way.

The runtime takes 304 bytes for its state at the start, below the arguments of the process that the kernel has written, and its other steps are at most 72 bytes. Up to version 0.7.0 the witness allowed 4,096 bytes at the end, so that a call could write 4,104 bytes below the last word. The frames that its generator made never held more than 4,088 there, since a frame that large saves all six registers and has an odd number of words. Now both sides state the rule.

This assumes that `rsp` is aligned to 8 bytes at the start and that the kernel, which writes signal frames, keeps the stack of the process above its guard. Erydan installs no signal handler. The suite `guard` runs frames of every size around a page, frames with arrays of up to eight pages and frames up to the bound below, on a stack of its own, with one page without access below it, from every distance to that page.

A fixed array is written after the prologue, inside the frame and so at most 4,088 bytes below a word that has been written. It needs no rule of its own.

## Bounds

| | |
| --- | --- |
| live elements, live buffers | 1,048,576 and 4,096, then E405 |
| text of one program | 256 MiB, then E504 |
| frame of one function | the values and arrays that EryIR allows and the words for calls, at most 418,048 bytes, of which 418,040 are the most that are aligned, then E505 |
| terms of one block | 48 for each instruction, 3 for each value that a call hands over, 12 for each run of discriminants, and those of its values, then E505 |
| linked file | the object and 1 MiB |
| linked file for macOS | the object and 1 MiB |
| file without a linker | 4,096 bytes and the text, rounded up to 4,096 |
| linker | the 30 second deadline of the driver |
| mapped by a running program | the arena of 4,259,840 bytes, of which a page is used once it is touched, and each larger buffer rounded up to pages |

Offsets and sizes in the object are computed in 64 bits from counts that these bounds keep far below 2^32.

## Another target

A target is one entry of native/target.c that states architecture, convention, system, object format, processor features and runtime. Profile, values, liveness and allocation read a table of registers and nothing else about the architecture. A new architecture adds a directory beside x64 with selection, encoding and a runtime, and its own decoder and account of the machine beside those of the witness, whose account of EryIR is shared. A new object format adds a writer and a reader. An entry without these is refused with E503.
