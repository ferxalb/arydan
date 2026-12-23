# Development

Use CMake 3.20+ and a hosted C17 compiler with exact 16/64-bit unsigned types and at least 32-bit unsigned int. Use the README commands for a single build. On macOS or Linux with a single-configuration generator run `cmake -P tooling/gates.cmake` from the root. It runs the publication check, then builds Release and Debug with ASan + UBSan in separate trees, limits each step to 180 seconds and stops on failure. Use fresh directories for qualification. Format C and headers with clang-format (LLVM style). No package installation step in CMake.

CTest limits suites to 120 seconds (170 for the native suite), CLI children to 35 seconds and native programs to five. `cmake --build build --target bench` runs the [benchmarks](benchmarks/README.md) on POSIX. For Windows use the CI multi-config commands with Release. Only core and CLI observation tests are configured there. The Windows artifact driver is unavailable. Configure separate build directories for different compilers. Never infer target execution from cross compilation.

Fuzz compile(bytes,length,&error) with a valid byte buffer and release each returned handle. For validator fuzzing populate initialized IR records via typed fields, mutating counts, spans, opcodes and indices independently. Do not cast arbitrary byte buffers to IR. Keep reproducers in tests and compare both execution paths before accepting a fix.
