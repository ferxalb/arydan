# ADR 019 · Accepted for the Native Execution Core

Answers the pilot that [ADR 007](007-backend.md) asked for and reopens the choice of generated C in [ADR 011](011-foundation.md) for scalar programs. Contract: [native backend](../internals/native.md). The profile and the runtime described here were extended by [ADR 021](021-native-memory.md), and what code may leave out by [ADR 022](022-checked-optimization.md).

## Context

A program goes to machine code through a C compiler. That costs most of the time of a build, fails for large programs at the driver's deadline, and leaves the meaning of the output to a tool that nothing here checks.

## Decisions

**A second backend and not a replacement.** The C backend stays the default, stays complete and emits the same bytes as before. It is also an oracle: tests compare both and the interpreter.

**A profile that is refused as a whole.** Integers, booleans, control flow and calls come first, because they need no memory but the frame. A program outside the profile is refused before any code exists. A silent fallback to C would hide which tools a build trusts.

**The target is stated.** Architecture, convention, system, object format, features and runtime are separate fields of one description. None is taken from the host. A build for a target that is not implemented is refused, also when the host is that target.

**Bytes and not assembly.** The encoder writes instructions and the object writer writes ELF. The system linker stays: it is on every host with a C toolchain, and its output for one object without libraries is simple enough to read back in full.

**No general machine form.** Instructions between selection and encoding have final operands and are private to the architecture. Virtual registers with passes over them would serve optimizations that do not exist yet.

**One place for each value.** Splitting intervals makes faster code and puts moves on edges, which are where allocators go wrong. Without them the claim that a checker needs is one place for each value.

**The witness reads bytes, not the generator's data.** A checker of the machine form would leave the encoder trusted, and tables shared with the generator would repeat its errors. The witness decodes the final bytes and follows them beside EryIR in terms. It asks for equal terms, so it accepts only code that follows EryIR closely. That is enough for this generator, takes time in proportion to the code and needs no solver. An optimization that it cannot follow must bring a rule that it can check, as division by a constant did.

**The whole chain is checked.** Function, object and linked file are checked in turn and the bytes that passed are the bytes that are published. The linker is therefore not trusted for the content of the program, though the kernel is trusted to load it as the format says.

**A small runtime in bytes.** Printing a number and leaving takes two system calls. A C library would bring an interpreter, relocations and start code that the image check would have to believe. The 223 bytes are written once, listed with their meaning and trusted.

**Failure is closed.** Refusal by the witness is an error of the compiler with a code of its own, E505. It is never a warning, there is no option to go on, and the time of the check is part of every build and every measurement.

## Consequences

Builds of scalar programs need no C compiler at run time, only a linker, and take milliseconds. Large programs that C could not build within the deadline can be built.

The code is slower than that of an optimizing C compiler. Measurements are in [results](../../benchmarks/results.md).

The witness and the generator must both learn each new operation. Storage, owned buffers and structs need a memory model in the witness before they can be generated, which is the next step and larger than this one.

The experimental emitter of assembly text, which handled one block of wrapping `u64` arithmetic, stays as `emit_x64_body`, because the public header declares it. It is not part of this backend and nothing builds on it.
