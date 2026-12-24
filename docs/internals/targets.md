# Host and target

Host means where erydan runs. Target means where its artifact runs. The current C driver selects the configured compiler's default native target. It forwards no cross flags. No target selector exists. Disable native invocation for CMake cross builds. A future descriptor must independently name ISA and features, OS, byte order, pointer width, ABI, object format, linker, SDK and runtime/import profile.

| Intended target | ABI and artifact | Evidence |
| --- | --- | --- |
| macOS x86_64 | Darwin C ABI, Mach-O, hosted libSystem | built and executed before version 0.3. No CI job |
| Linux x86_64 | SysV, ELF, selected libc | built and executed |
| Linux arm64 | AAPCS64, ELF, selected libc | cross-compiled and executed under user-mode emulation, not on hardware |
| Windows x64 | Microsoft x64, COFF to PE, UCRT | cross-compiled and linked with the MinGW ABI before version 0.3, not executed, no CI job, native driver unavailable |
| macOS arm64 | Darwin arm64, Mach-O, libSystem | hosted CI job in Release and with sanitizers, both passed for version 0.3. For later versions see the jobs of the commit |
| wasm32 | Wasm module, explicit imports or WASI | design only |
| Freestanding | board-specific calling convention, image and entry | design only |

Windows needs wide paths, explicit argument quoting, job limits and atomic output publication. Wasm needs explicit checked add and trap imports. Freestanding requires a specified result sink and startup code. None inherits hosted stdout by default.
