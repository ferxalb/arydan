# Development

Use CMake 4.5+ and a hosted C17 compiler with exact 16/64-bit unsigned types and at least 32-bit unsigned int. Use the README commands for a single build. On macOS or Linux with a single-configuration generator run `cmake -P tooling/gates.cmake` from the root. It runs the publication check, then builds Release and Debug with ASan + UBSan in separate trees, limits each step to 180 seconds and stops on failure. The native memory, native resource, native composition, native typed, native module, mutation and four native scalar suites each run as their own step. Use fresh directories for qualification. Format C and headers with clang-format (LLVM style). No package installation step in CMake.

Hosted CI runner images carry an older CMake, so .github/workflows/ci.yml fetches one pinned Kitware release of CMake 4.5 per host with the preinstalled GitHub CLI and checks its SHA-256 before unpacking it. CMake is distributed under the BSD 3-Clause license. It is a build tool only and no part of it is stored in this repository. To change the release, update the file names and all three digests together from the published checksum list.

CTest limits suites to 120 seconds (170 for the memory, resource, composition, mutation and native suites), CLI children to 35 seconds and native programs to five. `cmake --build build --target bench` runs the [benchmarks](benchmarks/README.md) on POSIX. Windows is not covered by CI and has no native driver. Configure separate build directories for different compilers. Never infer target execution from cross compilation.

On a native Linux x86_64 build the driver links with the linker that CMake found for the compiler. Elsewhere the native backend and its witness are built and tested as a library, their code is not run, and the driver refuses `--backend native`.

Fuzz compile(bytes,length,&error) with a valid byte buffer and release each returned handle. For validator fuzzing populate initialized IR records via typed fields, mutating counts, spans, opcodes and indices independently. Do not cast arbitrary byte buffers to IR. Keep reproducers in tests and compare both execution paths before accepting a fix.

## Planted defects

A test that cannot fail proves nothing. `cmake -Dwork=DIR -P tests/defects.cmake` copies the sources to DIR, which must not exist, breaks one rule at a time and requires a suite to fail. Four processes with `-Dparts=4` and `-Dpart=0` to `3`, each with its own directory, take a few minutes. Run it on Linux x86_64 after a change to a rule for owners, loans, modules, instances or native code, in the validator, the witness or elsewhere, and add the defect that the change makes possible. It is not a gate, because it tests the tests.

## Comparing two builds

Before changing the compiler or interpreter, build the current tree into its own directory and keep it with its sources. Compile one and the same tests/differential/observe.c against each of the two libraries, with the headers of each, since what it prints can change too. `observe_tool SOURCE_CASES IR_CASES SEED.ery...` writes one line per mutated input, so two builds agree when their outputs are byte identical, except for sources that only the newer one accepts: `observe_tool 400000 200000 examples/*.ery examples/memory/*.ery benchmarks/kernels/*.ery`. It reaches the compiler through `compiler/ir/internal.h`, so both builds must share that interface. Give both the seeds that the older build accepts, since it reports the others as rejected. The EryIR mutations choose from the opcodes and limits of their build, so where those differ only the source part compares line by line. Performance comparisons are described with the [benchmarks](benchmarks/README.md).
