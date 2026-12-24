# Native backend

`emit_native` takes a validated Program and a target and returns a relocatable object, or an error and nothing. The driver has the system linker make an executable of it. No C, assembler, code generation library or run-time code generation takes part. [ADR 019](../adr/019-native-backend.md) records the decisions, [targets](targets.md) the matrix of targets.

```sh
erydan build FILE --backend native --target x86_64-linux --out PROGRAM [--json]
```

The backend and the target are always stated. The C backend stays the default way to build and is complete. This one has a profile.

## Scalar profile

| In | Out, refused with E504 |
| --- | --- |
| every integer width, signed and unsigned, and `bool` | structs and enums as values |
| checked and wrapping arithmetic, comparison, conversion, bitwise operators, shifts, `sizeof`, `alignof` | fixed arrays, region and owned buffers, slices, loans |
| `let`, `let mut`, `if`, `while`, `return`, short circuit | the operations on them |
| functions of up to eight scalar parameters that return a scalar or nothing | functions with a parameter or result of another type |
| calls inside and across modules, instances of generic functions | |

The profile is decided for the whole program before any code is made. One function outside it refuses the program, used or not, and the error names the operation, its span and its module. There is no fallback to C.

## Stages

| Stage | File under compiler/backend | Turns | Into |
| --- | --- | --- | --- |
| profile | native/profile.c | validated EryIR | the same, or E504 |
| liveness | native/live.c | one function | which values need a place, their intervals, what lives across blocks |
| allocation | native/allocate.c | intervals | a register or a frame word for each value, and the frame |
| selection | native/x64/select.c | EryIR with places | machine instructions with final operands |
| encoding | native/x64/encode.c | machine instructions | bytes, and links for calls |
| witness | check/witness.c, machine.c, meaning.c, term.c, decode.c | bytes, EryIR and a claim | accepted or E505 |
| runtime | native/x64/runtime.c | | the entry and the trap routine |
| object | native/elf.c | text and links | an ELF64 relocatable file |
| object check | check/object.c | the file and what the witness saw | accepted or E505 |
| link | driver/posix.c | the file | an executable, by the configured linker |
| image check | check/object.c | the executable and the object | accepted or E505 |

Functions go through the first six one at a time. The workspace is one allocation for each of the allocator, the selection and the witness, sized to the largest function, so memory follows the largest function and the size of the text. Nothing refers to an address, a time or the host, so equal programs give equal bytes, whichever compiler built Erydan.

**Liveness.** A slot is a value like a register. A LOAD whose slot does not change while its result is used is the slot, and a result that is only stored goes straight to the slot. The dataflow has one bit for each value that crosses a block. It ends after one round for each loop around a block as the frontend lays blocks out, and after at most as many rounds as there are blocks for any other order. Intervals cover a value from its first definition to its last use and never have holes, which is conservative.

**Allocation.** Linear scan. A value has one place for its whole life, so no code ever moves it between two. Twelve registers are lent out: `rsi`, `rdi`, `r8` to `r11`, and `rbx`, `rbp`, `r12` to `r15`, which a function saves if it uses them. A value that lives across a call gets one of the latter or a frame word. `rax`, `rcx` and `rdx` never hold a value between instructions. When registers run out the value goes to the frame that is touched least for the time it lives, with a use counted eight times for each loop around it, up to five.

**Selection.** Constants are operands where the architecture has room for them. A comparison that only its branch uses leaves its answer in the flags. A narrow operation is computed in 64 bits and checked by extending its low part again. Unsigned division by a constant is a multiplication where the constant allows it, and a shift for a power of two. No operation is moved, merged or left out, so the order of traps is that of EryIR. A check is left out only when it tests a constant that is written in the operand and passes.

**Encoding.** Every instruction has one form, the shortest. A jump starts short and grows if it must. After eight rounds the rest grow at once.

## Conventions

Functions follow System V AMD64 for integers: six arguments in registers, the rest on the stack from the first, the result in `rax`, `rbx`, `rbp` and `r12` to `r15` preserved, the stack aligned to 16 bytes at each call. The whole register holds the canonical form of [EryIR](ir.md), so a narrow value is extended by whoever makes it. That is stricter than the convention asks, so a caller from outside must extend its arguments. No red zone is used, and no frame pointer.

A frame is taken after the registers are saved, at most a page at a time, and each page is touched before the next is taken, so a stack that is too small ends at its guard page. See [below](#the-stack-and-its-guard).

The code of a trap stands after the last block of its function. It puts `start | code << 20` in `edi` and `end | (module + 1) << 20` in `esi`, with 0 for the root module, and calls the trap routine, which does not return.

The runtime is 223 bytes, the same in every program but for the call of `main`. It uses the kernel's `write` and `exit_group` and no library. A result is printed in decimal with a newline and status 0, a trap as `E401 start end` with ` m2` for a module that is not the root and status 1. An interrupted or partial write is continued. One that fails ends with status 2, or 1 after a trap. This is the behavior of the C backend and of [`run`](../language/semantics.md).

## Witness

The witness shares no code, table or conclusion with the generator. It reads the validated EryIR, the final bytes and a claim: where blocks start, which values cross them and where those lie. The claim is not believed. Each function is checked before the next is made:

1. **Bytes.** Only instructions that a function may contain are known, each in one form. Memory is `rsp` plus a constant that is a whole word of the function's own frame, or one of its stack arguments, which are only read. There is no other base, index or absolute address.
2. **Values.** Every register, frame word and flag holds a term over the values that entered the block, or nothing known. Machine code and EryIR are followed together, and each check, call, result and branch condition of EryIR must have the same term as what the code tests, passes or returns. A word that was not written in this block or claimed at its entry cannot be read.
3. **Edges.** A value that a block expects must be in its claimed place on every way in. A branch goes to the start of the block that EryIR names, or to a trap with the code, span and module of the check at hand.
4. **Convention.** Registers of the caller are changed only if saved, and are restored in order. Nothing survives a call but what the convention preserves. The stack is aligned, taken in touched steps and released whole.
5. **Object.** The file holds exactly the text that was checked, one relocation for each call with the right target, no symbol from outside and no section that is writable or executable besides. The relocation field was 0 when checked.
6. **Image.** The linked file is a static executable whose one executable segment is that text with every link resolved, followed at most by `int3`. No segment is writable, the stack is not executable, there is no interpreter and the entry is the runtime's. Segments lie as a loader needs them: in ascending order, at the same distance into a page in file and memory, on no page of another segment, above the lowest 64 KiB and below 4 GiB. What is published is a copy of the bytes that passed and not the linker's file.

Terms are equal if they are built alike, and by a short list of rules in check/term.c: operands of commutative operations in any order, the negation of a condition, a power of two as a shift or mask, a remainder as `a - a / b * b`, and a multiplication that stands for a division. The last is accepted only after the witness has worked out the divisor from the multiplier in full width and found the error small enough.

**What this shows.** For an accepted function, each block of the code computes the terms of its EryIR block, under the witness's own account of the architecture and of EryIR. It is a structural check made on every build. It is not a proof of equivalence, and nobody has verified the witness. It is tested: see [testing](../testing.md).

**What it does not cover:**

* the terms rules, the account of each instruction and of each operation, and the decoder, which are trusted;
* the 223 bytes of the runtime, which are compared but not interpreted;
* what else lies in the file on the first and last page of the text. The system maps whole pages, so such bytes can be executable, but no checked instruction leads to them and the runtime ends the process;
* termination and time, and the depth of the stack, which validation bounds by calls and by names;
* the kernel's loader, the processor and the file after it is published.

## The stack and its guard

No path writes below a guard page of 4,096 bytes without a fault in it. Every write of the machine code is one aligned word of 8 bytes. A write that lies at most 4,096 bytes below the lowest word written before cannot land under a page that lies between them. So it is enough that no first write to a new depth goes further than that, and the witness checks it for each function:

* `gap` is the distance from the lowest word written so far down to `rsp`. A function begins with 0, because the call has just written its return address there.
* A push writes the word that `rsp` comes to be at. The gap stays 0.
* A step of `sub rsp` is at most 4,096 bytes and allowed only while the gap is 0. The write to `[rsp]` after it makes it 0 again.
* What is left at the end of the prologue may be at most 4,088 bytes. The body moves `rsp` only by a call, to a function or to the trap routine, which writes one word below it, at most 4,096 bytes below the lowest one. A function that calls nothing writes only within its frame.
* The epilogue only goes up, and a later call starts from a depth that has been written or passed in this way.

The runtime's own steps are at most 72 bytes. Up to version 0.7.0 the witness allowed 4,096 bytes at the end, so that a call could write 4,104 bytes below the last word. The frames that its generator made never held more than 4,088 there, since a frame that large saves all six registers and has an odd number of words. Now both sides state the rule.

This assumes that `rsp` is aligned to 8 bytes at the start and that the kernel, which writes signal frames, keeps the stack of the process above its guard. Erydan installs no signal handler. The suite `guard` runs frames of every size around a page on a stack of its own, with one page without access below it, from every distance to that page.

## Bounds

| | |
| --- | --- |
| text of one program | 256 MiB, then E504 |
| frame of one function | the values that EryIR allows and 32 words, at most 57,600 bytes |
| terms of one block | 48 for each instruction and 64 besides, then E505 |
| linked file | the object and 1 MiB |
| linker | the 30 second deadline of the driver |

Offsets and sizes in the object are computed in 64 bits from counts that these bounds keep far below 2^32.

## Another target

A target is one entry of native/target.c that states architecture, convention, system, object format, processor features and runtime. Profile, liveness and allocation read a table of registers and nothing else about the architecture. A new architecture adds a directory beside x64 with selection, encoding and a runtime, and its own decoder and account of the machine beside those of the witness, whose account of EryIR is shared. A new object format adds a writer and a reader. An entry without these is refused with E503.
