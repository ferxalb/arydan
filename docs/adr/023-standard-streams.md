# ADR 023 · Accepted for System Foundation

Gives programs their standard streams. Contracts: [standard streams](../language/streams.md), [EryIR 9](../internals/ir.md#host-operations), [native runtime](../internals/native.md#runtime). Extends [ADR 003](003-effects.md) by the first external effects and [ADR 018](018-modules-and-generics.md) by a module that is no file.

## Context

A program could compute and print one number. To be of use it has to read and write bytes. Each way to do that opens a hole in something: the compiler library opens nothing, the validator accounts for every write to memory, and no native code runs that the witness did not follow. The interface had to be small enough that all of these still hold.

## Decisions

**Three operations and no more.** EryIR has READ_IN, WRITE_OUT and WRITE_ERR. The stream is the operation itself. There is no descriptor, number of a call or address among the operands, so there is nothing to forge and no check of a range of descriptors to forget. A fourth stream or a file would be a new operation or a handle with an owner, and a decision of its own.

**An operand is a parameter.** Each names one PARAM of its function that is a slice of `u8`, exclusive for READ_IN. The library has functions of exactly that form. So the validator needs no new account of storage: a read is a store to all elements of a loan, for which every rule exists. The interpreter, the emitter and the witness find address and length where the function received them, after the checks of the caller.

**A result is a count or one of two marks.** The operation gives a `u64`. HOST_CLOSED and HOST_FAILED are the two largest values, which no count can reach. The library turns them into the enum that programs see. The numbers of the host's errors end in the engine. They differ between systems, and a program that depends on one is not portable.

**The library is Erydan.** The loop of `write_all`, the end of the input and the statuses are ordinary code, checked, run and witnessed like any other. The compiler carries the source as bytes. It is a module like others in EryIR, with a revision, private items and a place in the order. Only within it do the names of the operations mean anything. A program that defines a function of the same name gets its own.

**`import std::io` is new syntax and no search path.** `std::` was an error after `import` before, so no program changes its meaning, and a local file `std.ery` stays what it was. The driver never looks for a file for it.

**Permission is a value.** `evaluate` has no host and refuses such a program. `evaluate_with` takes functions for reading and writing from its caller. The driver passes the real streams for `run --app` and nothing else does. Tests pass a script, so every partial transfer and failure is one that a test chose. What the host answers is checked like other input.

**The version of EryIR rises, and what was there stays.** The three operations follow the last one of EryIR 8, whose numbers and meanings are the same. The C that is emitted for a program without streams that is no application is the same byte for byte, and so are both native runtimes.

**Two more runtimes, each in two forms.** Programs that need no stream keep the runtimes they had. The others get versions 3 and 4, which are versions 1 and 2 with one more step at the start and three more routines. An application differs in three constants. The witness names each form by its digest and requires the one that was asked for, so a program cannot end in the way of the other mode.

**The witness asks everything again.** For each operation it requires a call of the one routine that belongs to it, in its turn, with the address and length of the parameter, and it requires the kind of the parameter from EryIR itself. After it no register but the kept ones holds anything, no element is known and, for a read, no window made before is one. The generator treats the operation as a call that cannot be left out.

**A status of its own for each end.** An application needs its status for itself. 0 to 119 are the program's. 120 says that the result does not fit, and 121 that a trap ended it. The numbers below 126 are free of the meanings that shells give. The older protocol, with the result on standard output, stays the default, since tools rely on it.

**A closed pipe is a result.** The runtime ignores SIGPIPE before `main`. Otherwise the most common failure of a filter would end the process before the program or a test could see it.

## Consequences

Native programs with streams trust 389 or 1,082 bytes of runtime, and they rely on `rt_sigaction`, `read` and `write` in addition. The suite `runtime` follows both in an emulator, in both modes, with every change of one instruction.

An operation is a system call. A program that writes one byte at a time is slow, and it has to keep a buffer of its own. Buffers in the library would need state or an owning struct with a flush that can fail at the end. That is left for later.

Effects are a fact about the whole program that inspection reports. Declared bounds and capabilities as ADR 003 proposes them are not implemented. `std::io` is ambient for every module of a program that has permission.
