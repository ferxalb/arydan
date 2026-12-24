# Native platform design

**Proposed.** Of what this directory describes, only the first part of [the native backend](backend.md#what-exists) is implemented. It describes how Erydan could drive the GPU, the display and windows on Linux and macOS from Erydan code, and how it could produce machine code without a C compiler. Current behavior is in [architecture](../../architecture.md) and [memory](../../language/memory.md). Where the two disagree, those documents describe the compiler.

| Document | Subject |
| --- | --- |
| this file | goals, limits, modules, order of work, open decisions |
| [foreign.md](foreign.md) | how a program reaches the operating system without pointers or ambient authority |
| [backend.md](backend.md) | machine code, object files and executables |
| [graphics.md](graphics.md) | GPU kernels, surfaces, windows and frames |

## What independence from C can mean

C appears in four separate roles. Each has its own answer.

| Role of C | Can Erydan remove it | How |
| --- | --- | --- |
| language of the platform layer | yes | the layer is written in Erydan on typed [interfaces](foreign.md) |
| intermediate code and compiler | yes | [own instruction selection, encoders and object writers](backend.md) |
| C library | on some paths | see below |
| C calling convention | no | it is the contract of the operating system and its libraries. Erydan implements it itself |

| Program | Linux | macOS |
| --- | --- | --- |
| computation and files | system calls only, static executable | system library required: system call numbers are not a supported interface |
| software drawing to a display or window | system calls only: kernel mode setting, or the window protocol over a socket | system library, Objective-C runtime and frameworks |
| GPU | the dynamic loader, the Vulkan loader and the vendor driver, and therefore the C library the driver needs | the same as above, and Metal |

The floor follows from how the platforms ship their drivers. Loading a vendor driver without the platform loader would mean reimplementing that loader and the parts of a C library the driver expects. This design rejects it: it is fragile, it cannot be validated and it widens the trusted base. The claim Erydan can make is precise: **an Erydan program contains no C and calls only the entries its interfaces name.**

Writing GPU drivers, meaning command streams for particular hardware, is out of scope.

## Rules the design keeps

* Execute or emit only EryIR that passed `validate`. Every new operation is an EryIR operation with validator rules.
* No pointer value exists in the language. Addresses are formed by the emitter from loans and handles.
* No authority without a capability that `main` receives. No ambient network or background work.
* The interpreter stays the reference. Effects are checked by comparing the sequence of foreign calls.
* A release happens at a place fixed at check time.
* Memory is bounded and limits are stated.
* The C backend stays as an independent oracle after a native backend exists.

## Modules

```text
language core     frontend, semantic           modules, handles, layouts, kernels
program form      compiler/ir                  EryIR, validator, interface table
descriptions      interfaces/<os>/<area>       data: entries, layouts, ownership, effects
emitters          backend/c                    oracle and bootstrap
                  backend/native/lower         EryIR to machine form
                  backend/native/{x64,arm64}   selection, encoding
                  backend/native/abi           one classifier for each convention
                  backend/object/{elf,macho}   relocatable files, later images
                  backend/shader/{spirv,msl}   kernels
platform layer    platform/linux/{sys,drm,wayland,vulkan}      written in Erydan
                  platform/macos/{sys,objc,appkit,metal}       written in Erydan
                  platform/gfx                                 portable surface, frame, buffer
```

```text
application -> platform/gfx -> platform/<os>/* -> interfaces/<os>/*
frontend -> ir <- backend/*
backend/native -> abi, object
```

`platform/gfx` is the only module that names both systems, and selection is made at build time by target, never at run time. No module of one system includes one of the other. A program may skip `gfx` and use a platform module directly, which is where the fine control lives: `gfx` hides nothing that the lower modules do not also offer.

## What the language lacks

Each item is a change to grammar, EryIR, validator, interpreter and both emitters, with its own ADR. None of the platform layer can be written before the first four.

| Need | Why | Today |
| --- | --- | --- |
| modules and more than one file | a platform layer is far past 64 functions and 65,536 bytes | one file |
| handles: opaque owned values with a named release | descriptors, mappings, devices, objects | only buffers are owned |
| errors as values | every foreign call can fail and a trap must not be the answer | traps only |
| layouts that match an interface: arrays in structs, explicit padding | kernel and framework structs | no arrays in structs |
| arrays of structs | lists of events, modes and formats | scalar elements only |
| named constants | numbers of requests and flags | none |
| more than 8 arguments | several GPU entries take more | 8 |
| exported functions with the platform convention | callbacks and delegates. Not needed for the first stages | none |
| `f32` | real graphics pipelines | integers only |
| storage outside the language budget | one 1920 by 1080 frame has 2,073,600 pixels, over the 1,048,576 element budget | one budget |

Limits grow only with boundary tests on both sides and updated documents. `f32` changes the evidence model, see [determinism](graphics.md#determinism).

## Order of work

Each stage ends with the gates and is useful alone. A stage starts when the one before has its evidence.

| Stage | Delivers | Exit evidence |
| --- | --- | --- |
| 0 | the decisions below | accepted ADRs |
| 1 | modules, constants, errors as values, handles, layouts | the usual positive, negative, boundary and differential tests, planted defects |
| 2 | interface table, foreign calls in EryIR, simulated host, lowering through the C backend | the same call sequence from interpreter and native for Linux system calls |
| 3 | pixels in memory: Linux shared memory window, macOS offscreen Metal clear and read back | pixels compared with an independent expectation, no display needed on macOS, a headless compositor on Linux |
| 4 | native backend for x86_64, then arm64 | agreement of interpreter, C and native on all existing suites and generated programs |
| 5 | GPU kernels: SPIR-V and Metal source | kernel results equal to the interpreter, binary modules accepted by a validator |
| 6 | presentation: window buffers shared with the GPU, kernel mode setting | frames on real hardware, recorded by host |
| 7 | own image writers, so no linker is needed | executables of stage 4 reproduced without it |

Stage 2 uses the C backend on purpose. It separates two risks, a wrong interface model and a wrong encoder, and it leaves the oracle that stage 4 needs. If removing C matters more than early pixels, stages 2 and 4 can be swapped, at the price of debugging both at once.

## Decisions a maintainer must make

1. Order: interfaces first through C (recommended), or native backend first.
2. New dependencies, each with a recorded license: Vulkan loader and headers, Apple frameworks, a SPIR-V validator and a headless compositor in CI.
3. Kernel mode setting, window system or both first. Recommended: shared memory window, because it runs without owning the display and can be tested headless.
4. Whether `f32` enters the language, and with what exactness.
5. How storage for frames and device buffers is bounded.
6. Loops in kernels: see [graphics](graphics.md#termination).
7. Whether macOS 26 becomes a floor for any module. Metal 4 needs it. Hosted CI runs macOS 15.

## Risks

* Descriptions are trusted. A wrong signature or layout breaks memory safety and the validator cannot see it. They are checked against system headers by a test, which covers layouts and numbers and not the meaning of an entry.
* The trusted base grows by the operating system libraries and drivers.
* GPU and display evidence needs real machines. Hosted runners may offer no GPU. A software driver is not evidence for hardware.
* A pull model of events cannot keep drawing during a modal resize on macOS.
* The effort is large. The language changes are the larger part, not the encoders.
