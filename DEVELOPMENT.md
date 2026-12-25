# Development

Use CMake 4.5+ and a hosted C17 compiler with exact 16/64-bit unsigned types and at least 32-bit unsigned int. Use the README commands for a single build. On macOS or Linux with a single-configuration generator run `cmake -P tooling/gates.cmake` from the root. It runs the publication check, then builds Release and Debug with ASan + UBSan in separate trees, limits each step to 180 seconds and stops on failure. `heap`, `context`, the four parts of `runtime`, the four campaigns, the native memory, resource, composition, typed, module and stream suites, the mutation and witness suites and four native scalar suites each run as their own step. Use fresh directories for qualification. Format C and headers with clang-format (LLVM style). No package installation step in CMake.

Hosted CI runner images carry an older CMake, so .github/workflows/ci.yml fetches one pinned Kitware release of CMake 4.5 per host with the preinstalled GitHub CLI and checks its SHA-256 before unpacking it. CMake is distributed under the BSD 3-Clause license. It is a build tool only and no part of it is stored in this repository. To change the release, update the file names and all three digests together from the published checksum list.

CTest limits suites to 120 seconds (170 for the memory, resource, composition, mutation and native suites), CLI children to 35 seconds and native programs to five. `cmake --build build --target bench` runs the [benchmarks](benchmarks/README.md) on POSIX. Windows is not covered by CI and has no native driver. Configure separate build directories for different compilers. Never infer target execution from cross compilation.

On a native Linux x86_64 build the driver links with the linker that CMake found for the compiler. Elsewhere the native backend and its witness are built and tested as a library, their code is not run, and the driver refuses `--backend native`.

Fuzz compile(bytes,length,&error) with a valid byte buffer and release each returned handle. For validator fuzzing populate initialized IR records via typed fields, mutating counts, spans, opcodes and indices independently. Do not cast arbitrary byte buffers to IR. Keep reproducers in tests and compare both execution paths before accepting a fix.

## Campaigns

The `campaign_*` suites compile the C of only a part of their programs, because a C compiler takes about 30 milliseconds for each. To compare all of them with the C backend too, run each campaign by hand from a build directory, with `compiled` as large as `count` and one C file (`units`) for about every 1,000 programs, for example:

```sh
cmake -Dname=memory -Dtool=$PWD/memory_generated -Dcli=$PWD/erydan -Dcc=/usr/bin/cc \
  -Dstrict=ON -Ddirect=ON -Dfirst=100000 -Dcount=26000 -Dcompiled=26000 -Dunits=26 \
  -Dhosted=40 -Dleast=26000 -P ../tests/differential/campaign.cmake
```

`name` is `memory`, `resource`, `compose` or `typed`. The registered seeds and counts are in CMakeLists.txt, and another `first` gives programs that nobody has run.

When the witness refuses a program that it should take, `REASONS=1 witness_test` lists the reasons that it can give and how often its suite saw each.

## Planted defects

A test that cannot fail proves nothing. `cmake -Dwork=DIR -P tests/defects.cmake` copies the sources to DIR, which must not exist, breaks one rule at a time and requires a suite to fail. Four processes with `-Dparts=4` and `-Dpart=0` to `3`, each with its own directory, take more than an hour. `-Donly=` with a list of numbers separated by semicolons repeats only those. Run it on Linux x86_64 after a change to a rule for owners, loans, modules, instances or native code, in the validator, the witness or elsewhere, and add the defect that the change makes possible. It is not a gate, because it tests the tests.

## Comparing two builds

Before changing the compiler or interpreter, build the current tree into its own directory and keep it with its sources. Compile one and the same tests/differential/observe.c against each of the two libraries, with the headers of each, since what it prints can change too. `observe_tool SOURCE_CASES IR_CASES SEED.ery...` writes one line per mutated input, so two builds agree when their outputs are byte identical, except for sources that only the newer one accepts: `observe_tool 400000 200000 examples/*.ery examples/memory/*.ery benchmarks/kernels/*.ery`. It reaches the compiler through `compiler/ir/internal.h`, so both builds must share that interface. Give both the seeds that the older build accepts, since it reports the others as rejected. The EryIR mutations choose from the opcodes and limits of their build, so where those differ only the source part compares line by line. Performance comparisons are described with the [benchmarks](benchmarks/README.md).
