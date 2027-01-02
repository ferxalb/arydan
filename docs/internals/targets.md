# Host and target

Host means where erydan runs. Target means where its artifact runs. The C backend uses the configured compiler's default target and takes no `--target`. The native backend always states its target. Disable native invocation for CMake cross builds.

## C backend

| Intended target | ABI and artifact | Evidence |
| --- | --- | --- |
| macOS x86_64 | Darwin C ABI, Mach-O, hosted libSystem | built and executed before version 0.3. No CI job |
| Linux x86_64 | SysV, ELF, selected libc | built and executed |
| Linux arm64 | AAPCS64, ELF, selected libc | built and executed on Ubuntu 24 arm64 by the [ARM Lab](../../DEVELOPMENT.md#arm-lab) |
| Windows x64 | Microsoft x64, COFF to PE, UCRT | cross-compiled and linked with the MinGW ABI before version 0.3, not executed, no CI job, native driver unavailable |
| macOS arm64 | Darwin arm64, Mach-O, libSystem | hosted CI job in Release and with sanitizers, both passed for version 0.3. For later versions see the jobs of the commit |
| Freestanding | board-specific calling convention, image and entry | design only |

## Native backend

A target of `--backend native` names architecture, convention, system, object format, processor features and runtime together. The pointer width is 64 bits and the byte order little-endian in all of them.

| `--target` | Convention, object, runtime | State |
| --- | --- | --- |
| `x86_64-linux` | [a private convention](native.md#conventions), ELF64, baseline features, `write`, `exit_group`, for buffers `mmap` and `munmap` , for streams `read` and `rt_sigaction` for files `openat`, `fstat` and `close` and for sockets [their own](native.md#runtime). Objects and libraries for C follow [System V AMD64](native.md#libraries) | supported for [all of EryIR 12](native.md#coverage), and for [`std::netx`](native.md#stdnetx-on-linux), which needs the C library and a linker. Built and executed on Linux x86_64 of its own architecture, without emulation |
| `aarch64-linux` | AAPCS64, ELF64 | named, refused with E503 |
| `x86_64-macos` | the same private convention, Mach-O, baseline features, [documented functions of libSystem](native.md#macos) and no system call of its own. Objects and libraries for C follow System V AMD64 | supported for all of EryIR 12, from macOS 13. Built and executed on macOS 26 x86_64, and in hosted jobs on macOS 15 x86_64 |
| `aarch64-macos` | the same private convention in registers of ARM64, Mach-O, [a runtime of its own](native.md#macos-on-arm64) by the convention of Darwin. Objects and libraries for C follow [the convention of Darwin](native.md#libraries) | supported for what `x86_64-macos` is, `std::netx` included, from macOS 13. Built and executed on macOS 15 and macOS 26 arm64, without translation, in hosted jobs |
| any other name | | unknown, refused with E503 |

The object for a target is the same on every host, and the library emits it on all of them. Linking needs a host that is the target, so a driver refuses any other with E503. For `x86_64-linux` there is also a file [without a linker](native.md#without-a-linker), for `x86_64-macos` there is none. On macOS the linker, C compiler and SDK are resolved dynamically at runtime on the destination machine via `xcrun` (with standard `/usr/bin` fallbacks) rather than baking build-machine paths into `erydan`. On Linux, standard system paths (`/usr/bin/cc`, `/usr/bin/ld`, etc.) are probed before configured defaults. Packaged tests can set `ERY_FIXED_TOOLS` at build time for deterministic mock tool tests. That file and a library are the same from every host with files. No emulator is part of any evidence for this backend.

## WebAssembly

`--backend wasm` has one target, `wasm32-core`: core WebAssembly of version 1 with addresses of 32 bits, no imports and [a contract with its host](../language/portable.md). It is made on any host by [an emitter in Erydan](wasm.md). For what ran in an engine see HANDOFF.md. A target with WASI does not exist.

## Requirements of others

Windows needs wide paths, explicit argument quoting, job limits and atomic output publication. Freestanding requires a specified result sink and startup code. None inherits hosted stdout by default.
