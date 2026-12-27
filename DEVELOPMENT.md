# Development

Use CMake 4.5+ and a hosted C17 compiler with exact 16/64-bit unsigned types and at least 32-bit unsigned int. Use the README commands for a single build. Locally on macOS Intel x86_64, run the host-relevant `local` profile (`cmake -Dprofile=local -Djobs=2 -P tooling/gates.cmake`) with an incremental Release build, at most 2 compilation jobs, 1 test suite at a time, and no overlapping builds, tests or benchmarks. Do not run `full` gates locally; full Release and Debug ASan + UBSan qualification, Linux and ARM64 validation, cross-compilation, exhaustive differential tests, large mutation campaigns and stress tests run in CI only. On other hosts or in CI, `cmake -P tooling/gates.cmake` runs the publication check, then builds Release and Debug with ASan + UBSan in separate trees and runs every suite of each. It stops at the first build whose suites fail, after all of them ran. Use fresh directories for qualification. Format C and headers with clang-format (LLVM style). No package installation step in CMake.

## Profiles

[tests/profiles.cmake](tests/profiles.cmake) lists every registered suite once, with its profile and where it exists. A configure fails if a suite is registered and not listed, or listed and not registered. Each suite runs in a directory of its own below `test-work` of the build tree, so suites can run at the same time. One build tree takes one `ctest` at a time.

| Profile | Holds | Command |
| --- | --- | --- |
| local | host-relevant suites for local development (Release, 1 suite at a time; excludes arm64, Linux-only, cross-target, campaigns and large generated workloads) | `ctest --test-dir build-release --parallel 1 -L '^local$' --no-tests=error` |
| fast | short suites, for use while working, Release | `ctest --test-dir build --parallel 2 -L '^fast$' --no-tests=error` |
| pr | what a pull request has to pass. Every suite today | `ctest --test-dir build --parallel 2 -L '^pr$' --no-tests=error` |
| full | every suite (CI qualification) | `ctest --test-dir build --parallel 2 --no-tests=error` |
| exhaustive | longer runs, Linux x86_64 (CI only) | `cmake -Dpart=PART -Dwork=DIR -P tooling/exhaustive.cmake` |

The gates and the profiles use two places unless `-Djobs=` or `--parallel` says otherwise, which is meant for working on a machine that does other things too. `cmake -Djobs=4 -P tooling/gates.cmake` uses four. A scalar or campaign suite runs `ERYDAN_LANES` C compilers at once, 2 unless the configure says otherwise, and takes as many places. The gates keep their build trees, so a second run builds only what changed. They use Ninja where it is found, and CMake's `CMAKE_C_COMPILER_LAUNCHER` in the environment names a compiler cache. Neither is a requirement.

`cmake -Dprofile=local -Djobs=2 -P tooling/gates.cmake` runs the publication check, an incremental Release build (up to 2 jobs), and the `local` suites one at a time. `cmake -Dprofile=fast -P tooling/gates.cmake` and `-Dprofile=pr` run the gates with those profiles. `PART` of exhaustive is `campaigns`, `mutation` or `defects`: all three together are the exhaustive profile, beside the full gates. Hosted CI runs `pr` for a pull request and `full` (Release and ASan/UBSan across Ubuntu 24, macOS arm64 and macOS Intel x86_64) for a push to `main` (.github/workflows/ci.yml), and exhaustive weekly and on request (.github/workflows/exhaustive.yml). A release is qualified only when CI passes the complete matrix.

Hosted CI runner images carry an older CMake, so .github/workflows/ci.yml fetches one pinned Kitware release of CMake 4.5 per host with the preinstalled GitHub CLI and checks its SHA-256 before unpacking it. CMake is distributed under the BSD 3-Clause license. It is a build tool only and no part of it is stored in this repository. To change the release, update the file names and all three digests together from the published checksum list.

CTest limits suites to 120 seconds (170 for the memory, resource, composition, mutation and native suites), CLI children to 35 seconds and native programs to five. `cmake --build build --target bench` runs the [benchmarks](benchmarks/README.md) on POSIX. Windows is not covered by CI and has no native driver. Configure separate build directories for different compilers. Never infer target execution from cross compilation. A cross build runs `stage` while it builds and needs CMAKE_CROSSCOMPILING_EMULATOR for that ([ADR 031](docs/adr/031-erydan-in-erydan.md)).

On a native Linux x86_64 build the driver links with the linker that CMake found for the compiler. Elsewhere the native backend and its witness are built and tested as a library, their code is not run, and the driver refuses `--backend native`.

Fuzz compile(bytes,length,&error) with a valid byte buffer and release each returned handle. For validator fuzzing populate initialized IR records via typed fields, mutating counts, spans, opcodes and indices independently. Do not cast arbitrary byte buffers to IR. Keep reproducers in tests and compare both execution paths before accepting a fix.

The clients in Rust and Zig of `library_programs` are built where CMake finds `rustc` and `zig`, and left out with a message where not. Neither is a requirement.

## Campaigns

The `campaign_*` suites compile the C of only a part of their programs, because a C compiler takes about 30 milliseconds for each. `-Dpart=campaigns` of the exhaustive profile compares all of them with the C backend too. One campaign can also be run by hand from a build directory, with `compiled` as large as `count` and one C file (`units`) for about every 1,000 programs, for example:

```sh
cmake -Dname=memory -Dtool=$PWD/memory_generated -Dcli=$PWD/erydan -Dcc=/usr/bin/cc \
  -Dstrict=ON -Ddirect=ON -Dfirst=100000 -Dcount=26000 -Dcompiled=26000 -Dunits=26 \
  -Dhosted=40 -Dleast=26000 -P ../tests/differential/campaign.cmake
```

`name` is `memory`, `resource`, `compose` or `typed`. The registered seeds and counts are in CMakeLists.txt, and another `first` gives programs that nobody has run.

When the witness refuses a program that it should take, `REASONS=1 witness_test` lists the reasons that it can give and how often its suite saw each.

## Planted defects

A test that cannot fail proves nothing. `cmake -Dwork=DIR -P tests/defects.cmake` copies the sources to DIR, which must not exist, breaks one rule at a time and requires a suite to fail. Four processes with `-Dparts=4` and `-Dpart=0` to `3`, each with its own directory, take more than an hour. `-Donly=` with a list of numbers separated by semicolons repeats only those. Run it on Linux x86_64 after a change to a rule for owners, loans, modules, instances or native code, in the validator, the witness or elsewhere, and add the defect that the change makes possible. It is not a gate, because it tests the tests. On macOS x86_64 it has the defects of the linked Mach-O file too, and lacks the suites that need Linux, so a defect that only those notice survives there. Use `-Donly=` with the last ones.

A suite that could not run, or whose output says that the host failed it, notices nothing, and a defect that no other suite notices is then undecided and fails the run. A run writes `DIR/history.tsv`, and `-Dhistory=` with such a file asks the suite that noticed each defect first. It changes the order and no verdict. tests/harness.cmake has both rules.

The suite named for a defect is the first that failed, which says nothing about the others. `-Dattribute=ON` also runs every registered suite against each defect and writes all that failed to `DIR/attribution.tsv`. That takes minutes for each defect, so give it a few with `-Donly=`. Do not remove a suite on the strength of first detections.

## Comparing two builds

Before changing the compiler or interpreter, build the current tree into its own directory and keep it with its sources. Compile one and the same tests/differential/observe.c against each of the two libraries, with the headers of each, since what it prints can change too. `observe_tool SOURCE_CASES IR_CASES SEED.ery...` writes one line per mutated input, so two builds agree when their outputs are byte identical, except for sources that only the newer one accepts: `observe_tool 400000 200000 examples/*.ery examples/memory/*.ery benchmarks/kernels/*.ery`. It reaches the compiler through `compiler/ir/internal.h`, so both builds must share that interface. Give both the seeds that the older build accepts, since it reports the others as rejected. The EryIR mutations choose from the opcodes and limits of their build, so where those differ only the source part compares line by line. Performance comparisons are described with the [benchmarks](benchmarks/README.md).
