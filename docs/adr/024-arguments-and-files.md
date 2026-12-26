# ADR 024 · Accepted for Files & Process Core

Gives programs their arguments and whole files. Contracts: [arguments and files](../language/files.md), [text](../language/text.md), [EryIR 10](../internals/ir.md#arguments-and-files), [native runtime](../internals/native.md#runtime). Extends [ADR 023](023-standard-streams.md).

## Context

A program could filter its input. It could not be told which file to read, nor write one under a name. Both need more of the host than a stream does: a path chooses what is opened, and an open file is a resource that has to be closed on every path. A general interface would bring handles, their owners and their states into the language. The common need is smaller: take a few words from the command, read a bounded file, write a new one.

## Decisions

**Four operations, each complete.** EryIR gets ARG_COUNT, ARG_GET, READ_FILE and CREATE_FILE after the last operation of EryIR 9. An operation on a file opens it, moves the bytes and closes it. No descriptor exists before or after, so a program cannot leak, forge, share or confuse one, and there is no state between two operations that a check would have to follow. The cost is that a file has to fit into a buffer. Handles would be a decision of their own.

**Operands are parameters, as for the streams.** The bytes of an operation are a whole PARAM of `u8`, exclusive where they are written. What is written is one more store to all elements of a loan. READ_FILE has two slices, and nothing may write over the name that is being read. The validator requires two different parameters. That they do not overlap follows from the rule for calls, which has proven it for every caller.

**The result is an outcome and a count in one number.** The outcome is in the upper half and the count of bytes in the lower. Both are needed at once: a write that fails has moved something, and a buffer that is too small should say what it takes. The nine outcomes are those that a program can act on. The host's error numbers end in the engine, as for streams.

**A path is one name.** It has 1 to 255 bytes, without a null or a separator, and is neither `.` nor `..`. Each engine checks that before anything reaches the host. So a program can reach entries of its working directory and nothing else, and no path has to be normalized. The check is of bytes and has nothing to do with text.

**Opening is one step.** The name is opened without following a link, without waiting and without taking a terminal, and the open file itself is asked what it is. No check of a name comes before the use of that name, so there is no moment between the two. A new file is created exclusively. A link that stands there, even one that leads nowhere, counts as something that exists.

**A failure is told as it happened.** The first one counts. What moved before it is counted and stays: a file that could not be written to its end is left, since the program knows its name and nothing here removes files. A close that fails after everything moved has an outcome of its own, because on some systems it is the only notice that bytes were lost. It is not repeated, since the descriptor may already be another's.

**Permission is asked for by name.** `--app` gives a program its streams and arguments, which whoever starts it chose. Files are more than that, so an application that is run or built and has an operation on files needs `--allow-files`. The build asks although the built program can do nothing yet, so that its command says what it can do. The record of the build says it too. compile, check and inspect never need it and never touch a file for the program.

**The interface of the library grows and does not change.** `evaluate_with` and `Host` stay as they are. `evaluate_granted` takes `Grants`: a `Host`, `Files` and arguments, each of which may be missing. Tests pass files that answer as they choose. An answer that contradicts the request becomes a failure.

**Only what is imported is a module.** The library has four modules now. A program gets those it imports. Otherwise every program with streams would have changed its module numbers, its inspection and its machine code.

**Two more runtimes.** Programs without the new operations keep the bytes they had. Version 5 is version 4 behind an entry that keeps where the arguments are, with two routines for them. Version 6 is version 5 with two routines for files. The witness knows each by its digest and requires the one whose routines are those that the operations of EryIR need. A program without files that carries the routines for them is refused.

**The library `std::text` is Erydan alone.** Comparing slices and turning numbers into digits need no operation. Every failure is a status, and nothing converts without being asked.

## Consequences

Native programs with arguments or files trust 1,215 or 1,603 bytes of runtime, and with files rely on `openat`, `fstat` and `close` in addition. The suite `runtime` follows them in an emulator with every change of one instruction.

A file is read or written whole. A program cannot append, replace, rename, remove or list, and it cannot copy a file that is larger than its buffer. `std::args` and `std::fs` are ambient for every module of a program that has permission, as `std::io` is. This is not a sandbox. [What it does not protect from](../security-model.md#arguments-and-files) is written down.
