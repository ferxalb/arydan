# Native backend

**Partly built**, see [what exists](#what-exists). The rest is proposed. Part of the [native platform design](README.md). It reopens the choice of generated C in [ADR 011](../../adr/011-foundation.md) for a stated reason: foreign conventions, device code and independence from a C toolchain.

## Pipeline

```text
validated EryIR
  -> lower      machine form: virtual registers, explicit blocks, explicit checks
  -> legalize   operations and widths the target has
  -> abi        arguments and results placed by a classifier
  -> allocate   linear scan over the machine form
  -> verify     independent check of the result
  -> encode     bytes and relocations
  -> object     ELF or Mach-O relocatable
  -> link       system linker, later the own image writer
```

Each step is a module with one input and one output. The machine form is the only interface between shared and target code.

## Target descriptor

A target is stated, never guessed from the host: architecture, operating system, convention, object format, page size and the baseline instruction set. Adding one means a descriptor, an encoder, a classifier and an object writer, with no change to lowering.

| Target | Convention | Points that differ |
| --- | --- | --- |
| Linux x86_64 | System V | 128 byte red zone, `al` holds the vector count of a variadic call |
| Linux arm64 | AAPCS64 | indirect result in `x8`, homogeneous float aggregates |
| macOS arm64 | AAPCS64 with platform changes | `x18` reserved, frame pointer required, variadic arguments on the stack, stack arguments packed by size, caller extends narrow arguments |
| macOS x86_64 | System V | Mach-O relocations, names with an underscore, the system only through libSystem |

An Objective-C message is a call of the runtime's dispatch function **with the convention of the method**, so the classifier places its arguments from the description and never treats it as variadic.

## Meaning the backend must keep

The [backend contract](../../internals/backend.md) applies unchanged: written order, first trap wins with its code and span, every check before its operation, no assumption that a loop ends, no `restrict` style reliance on the exclusivity proof. Checks use the flags the hardware sets. Each trap site is a short stub that records code and span and enters one shared path that releases and exits. Stacks deeper than a page are probed.

## Verification of output

The encoder and the allocator are new trusted code, so they get their own witnesses:

* a verifier of the machine form that knows nothing of the allocator: each use reads the value its definition wrote, on every path, across calls and spills;
* a table test of each encoding against bytes from an independent assembler;
* the three way differential: interpreter, C backend, native backend;
* defects planted in the allocator and the classifiers, with the suite that notices each;
* calls in both directions against C functions of every signature shape, for each convention.

## Objects and images

Relocatable objects come first and the system linker joins them with the libraries. Own image writers come last:

* Linux, programs without libraries: a static ELF with its entry point and no interpreter.
* Linux, programs with libraries: a dynamic ELF with an interpreter, symbol and relocation tables.
* macOS: a Mach-O with its load commands for the loader and libraries. arm64 refuses to run unsigned code, so the writer reserves space and writes an ad hoc signature, which is a hash of each page and needs no identity.

Output keeps the existing publication rule: a private scratch directory and a hard link to a fresh path.

## What exists

The [native backend](../../internals/native.md) for all of EryIR 12 on Linux x86_64 and macOS x86_64. It departs from this proposal in four points, for reasons that [ADR 019](../../adr/019-native-backend.md) and [ADR 021](../../adr/021-native-memory.md) give: there is no machine form shared between architectures and so no separate legalization, the verifier reads the final bytes instead of that form, the object is written beside the other native files, and functions call each other by a private convention instead of a classifier. Since then came libraries that C can call, an [image writer](../../adr/028-direct-executable.md) for Linux, and [Mach-O and the runtime for macOS](../../adr/029-native-macos.md) on x86_64, where the system linker makes the executable. What those share with a later target is `Target`, the check of what a text may call by the name of a function of the system, and the reader and writer of the format. Calls of foreign functions, arm64, signed files and an image writer for macOS remain proposals.
