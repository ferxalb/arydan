# ADR 021 · Accepted for the Native Memory & Ownership Core

Completes [ADR 019](019-native-backend.md), which left storage, structs and owners to a later step, and replaces its scalar profile and its one runtime. Contract: [native backend](../internals/native.md). The language, EryIR 8, the public interface, the schemas and the emitted C do not change. [ADR 022](022-checked-optimization.md) later let code reuse elements and leave out checks.

## Context

Native code covered scalars, because the witness knew no memory but words of the frame. Most programs of the language hold an array, a buffer or a struct. Memory is also where a wrong backend does the most harm, so the witness had to learn it before the generator could be believed.

## Decisions

**All of EryIR at once.** A program is accepted or refused as a whole, so half of the operations would have covered few programs. The profile stays as a written list, which makes a later addition to EryIR fail closed.

**A struct is its values and not bytes.** Each scalar, address and length of a struct has a place of its own. A layout in memory would have needed copies, an address for each struct, rules for padding and a proof that areas for arguments and results do not overlap. Now a struct that is moved costs nothing or a few moves, padding does not exist, and the witness treats its parts like any other value. The price is more values, which the limits on struct members keep bounded. Arguments and results that find no register go through words of the caller at `rsp`, whose place follows from the signature. No pointer to them exists that could be wrong.

**One private convention.** Up to three result values come back in registers. It agrees with System V for scalars, so their code stays as it was. It is not offered to the outside: a foreign interface has to follow the platform's rules for structs, and mixing the two would bind this one to them.

**Permissions and lifetimes only before the run.** A descriptor is an address and a length. The validator proves borrowing and ownership and the witness follows them once more on the machine code, so a tag or a borrow count at run time would only check what has been decided.

**Addresses are terms that nothing else can make.** The witness could have proved ranges of numbers. Instead an address has a named root, and any arithmetic outside base, index, scale and distance has no term. That excludes the conversion of a number to an address by construction, and makes "the same address" a comparison of terms. It accepts only code that computes addresses as this generator does, which is the bargain of ADR 019.

**No assumption about aliasing.** The witness checks the order of all accesses. So the generator may not keep an element in a register or move a load, and the proof that loans are separate is not needed for native code to be right. Speed is lost where a C compiler would reuse a load. An optimization that wants it must bring its rule.

**A lifetime is forgetting.** When a buffer is moved, released or closed, or a window goes stale, its term is gone, and every use fails like any use of an unknown value. There is no second state machine beside the values. The claim about what a block expects doubles as the statement of what is held there, and each edge is checked against it.

**Traps release mappings and not owners.** The C backend keeps a table of what each pending function owns, because C offers no other way to it. The native runtime knows every buffer that it made, so generated code records nothing for traps and a value in transit or a struct half made needs no care. The order of release at a trap cannot be observed.

**The simplest allocator that measurement allows.** One mapping for each buffer was the start. It cost about 3 microseconds for a pair, a hundred times what a small buffer needs. So buffers of at most 1,024 bytes have blocks of one size. There are as many blocks as the budget allows buffers, which costs addresses and no memory, and makes it impossible for a pool to run out before the budget does. There are no size classes, no splitting and no joining, and larger buffers keep their mapping of their own.

**Two runtimes and not one.** Programs without buffers keep the 223 bytes that were reviewed and all twelve registers. The one with memory is separate and larger. Neither has options, so each is one sequence of bytes that a digest names.

**The runtime is trusted by contract.** To follow it, the witness would have to know loops over records, system calls and pointers read from memory. That is another proof than that of generated code. It is written once, commented instruction by instruction, compared by digest and tested against a model, and its contracts are stated beside the code that relies on them. Its bytes are part of the trusted base, and the documents say so.

**Budgets before memory.** E405 is decided from counters before the system is asked, as the interpreter and the C backend do. So the trap of a program does not depend on the memory of the host unless the budget has room.

## Consequences

Every program that validation accepts can be built natively for Linux x86_64 without a C compiler, unless its size passes a [bound](../internals/native.md#bounds). The C backend stays the default and stays an oracle.

The trusted base grew by the runtime of 916 bytes and by the account of memory in the witness.

The speed against optimized C differs with the program and is in the [results](../../benchmarks/results.md). Code that allocates often is faster. Loops over elements reach from equal time to about three times that of optimized C, mostly where the C compiler divides by a constant for which native code uses the division instruction, or keeps in a register what native code loads again.

A buffer that a program can never release, because no return follows, is not reported.
