# Graphics

**Proposed.** Part of the [native platform design](README.md).

## Kernels

A kernel is a function that the GPU runs once for each index. It is written in Erydan, checked by the same frontend and validator and carried in EryIR.

```erydan
kernel invert(i, source: u32[], target: mut u32[]) {
    target[i] = source[i] ^ 0x00ffffffu32
}
```

Rules that make it safe by construction:

* An exclusive buffer is read and written only at the invocation index. No two invocations can then reach one element, so there is no data race and no barrier to get wrong. Shared buffers are read anywhere.
* No allocation, foreign call, capability or recursion.
* Bounds and arithmetic are checked in the kernel as on the CPU.

Shared memory between invocations, barriers and atomics are later features that need a memory model first.

### Traps

Each invocation that would trap stores its index with an atomic minimum and stops. If any did, the dispatch fails as a whole and its outputs are discarded. The code and span come from running that one invocation again on the CPU, which is exact because a kernel is deterministic and its shared inputs did not change. The result is the trap of the lowest index, whatever the hardware did first.

### Termination

A kernel that does not return loses the device. Native code has no budget by rule, so kernels need a rule of their own. Proposed: only loops whose trip count is a constant at check time. A budget that is part of program meaning is the alternative.

### Emitters

| Output | For | Notes |
| --- | --- | --- |
| interpreter | reference | one invocation after another, in index order |
| SPIR-V binary | Vulkan | a documented binary format, written directly |
| Metal source text | Metal | compiled by the system at run time, or offline by the platform tools. The compiled formats are not a documented interface and Erydan does not write them |

64 bit integers are optional on GPUs. The first kernels use widths up to 32 bits, and a target without a needed width rejects the program at build time.

### Determinism

Integer kernels give equal results on every device, so the differential test is exact. With `f32` it is not: rounding and contraction differ. Floating point needs a stated error bound for each operation, or an exact mode that forbids contraction and names the operations allowed, before it enters.

## Linux

| Module | Reaches | Needs |
| --- | --- | --- |
| `sys` | files, mappings, sockets, waiting, clocks | system calls |
| `drm` | modes, planes, page flips, plain buffers | system calls on the card device. Changing the display needs to be its master, so it works on a free console and not under a compositor |
| `wayland` | windows, input, shared memory buffers, shared GPU buffers | the wire protocol over a Unix socket, with descriptors passed beside the data |
| `vulkan` | devices, memory, compute, images | the Vulkan loader and a driver |

Protocol entries are generated from the protocol definitions into descriptions by a generator written in C or CMake.

Speaking the wire protocol directly has a consequence: the window system integration of Vulkan expects the handle of the C client library, which Erydan would not have. Presentation therefore allocates exportable images, passes them to the compositor as shared buffers with their layout modifier and orders the two sides with explicit synchronization objects. That is more work and more control. If a compositor or driver lacks it, the surface reports that, and there is no silent copy path.

## macOS

| Module | Reaches | Needs |
| --- | --- | --- |
| `sys` | files, mappings, waiting, clocks | the system library |
| `objc` | classes, selectors, messages, object ownership | the Objective-C runtime |
| `appkit` | application, windows, events, the layer that shows GPU images | AppKit, on the initial thread |
| `metal` | devices, queues, buffers, pipelines, drawables | Metal |

* An autorelease pool is a `region`: entering makes it, leaving drains it.
* Events are pulled from the application in a loop, so no callback is needed to open a window, draw and close it. Delegates come with exported functions.
* The layer hands out one drawable at a time and may block. A drawable is a handle that presentation consumes.
* The newer command interface of Metal 4 leaves all resources untracked and asks the program for its barriers. It fits this design, since submissions already move what they use, but it needs macOS 26 and is a second module beside the first, not a replacement.

## The portable surface

`platform/gfx` is small and holds only what both systems share:

| Type | Meaning |
| --- | --- |
| `Surface` | a window or a whole display |
| `Frame` | the one image being drawn, owned from `acquire` until `present` consumes it |
| `Buffer` | device memory of a stated element type |
| `Pipeline` | a kernel prepared for a device |
| `Pending` | submitted work that owns its buffers until waited for |

```erydan
fn draw(surface, pipeline, source: Buffer) {
    let frame = acquire(surface)?
    let pending = dispatch(pipeline, source, move(frame))?
    present(surface, wait(move(pending))?)
}
```

The syntax is illustrative: `?`, handles and `Buffer` do not exist yet. What matters is that the mistakes this interface usually invites do not check: presenting twice, drawing after present, writing a buffer the device holds and keeping a frame past its surface.

## Fine control

The levels are separate modules, and a program chooses one:

| Level | Controls | Gives up |
| --- | --- | --- |
| `gfx` | surfaces, frames, kernels | platform features |
| `metal`, `vulkan`, `drm` | every described entry: memory kinds, queues, synchronization, planes | portability |
| new description | an entry nobody described | nothing is checked until a maintainer adds it with its tests |

There is no inline assembly and no raw address at any level. An instruction the backend does not select, such as a particular vector operation, is added as a typed intrinsic with an interpreter definition.
