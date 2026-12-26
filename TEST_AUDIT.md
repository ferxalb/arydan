# Test infrastructure audit, version 0.9.0

**Verdict: PARTIAL.** Every suite passes in Release and sanitizer builds on Ubuntu 24 x86_64 and no coverage was removed. macOS and hosted CI have not run this change, and only one planted defect was run.

Baseline: `8598aa22003eb48d5c4e8cf833d86eb93f8bd9ab`. The change sits on `4d18e8a`, two commits later on `main`.

## Findings

1. **`main` did not build on Linux x86_64 after 4d18e8a.** `bench_streams` used benchmarks/watch.c without linking it. Its test, tests/conformance/watch.c, was never registered.
2. **The planted-defect harness could not run.** It did not build tests/differential/closed.c, which `streams_programs` has needed since the last commit of 0.9.0. On the baseline it stops with "streams_programs fails without a defect".
3. **Suites could not run at the same time.** `protocol` and `driver` both used the build directory and both require that no scratch files are left in it. Found by reading them, not by provoking a failure.
4. **Two suites had no time limit of their own** (`forged`, `forged_memory`). They now have 120 seconds.

## Why eight suites took 61.6% of the time

The figures are the Linux Release job of the first hosted push of `89c92ad`: runtime 243.87 s, native scalar 225.95 s, all 762.77 s.

* **runtime_0..3** run the four runtimes under a test processor once for each of 23,760 changes. The time went into decoding the same instructions and allocating a 4 MiB arena again for each. `4d18e8a` caches the decoding and reuses the arena. All four parts print the same report before and after, byte for byte: changes, forms of the same instruction and each count of unnoticed reasons.
* **scalar_native_0..3** spend over 90% in the C compiler: of a 28 s part, generating, checking and running 25,000 programs natively took about 2 s, running their C and 250 complete builds about 1 s. Nothing was repeated that could be dropped without comparing fewer programs, so they are unchanged.
* The same job on `main` took 575.63 s, with scalar at 152 s. Hosted times vary this much between runs, so compare the local figures below.

## Timings

Ubuntu 24 x86_64, one host, `cmake` then `ctest`. "Places" is the value of `--parallel`.

| Run | Elapsed | CPU | Peak extra memory |
| --- | --- | --- | --- |
| Baseline Release, serial, 57 suites | 537 s | 849 s | 3.3 GiB |
| Candidate Release, serial, 59 suites | 428 s | 735 s | 3.3 GiB |
| Candidate Release, 2 places | 328 s | 759 s | 3.2 GiB |
| Candidate Release, 4 places | 218 s | 760 s | 6.3 GiB |
| Candidate sanitizer, 4 places | 274 s | 973 s | 1.9 GiB |
| Candidate fast, 2 places, 39 suites | 29 s | 32 s | 0.3 GiB |
| gates.cmake, full, 4 jobs, both builds | 509 s | 1774 s | 6.2 GiB |

Without `runtime` the serial times of baseline and candidate differ by no more than noise, apart from the two new suites (9 s). The baseline was not timed with sanitizers or in parallel on this host. Its hosted sanitizer test steps took 520 to 539 s on `main`. The longest suite under sanitizers at 4 places took 65 s against a limit of 170 s.

## Decisions

| Change | Suites | Evidence |
| --- | --- | --- |
| Removed | none | |
| Merged | none | |
| Shortened or given a longer limit | none in a registered profile | counts and limits in CMakeLists.txt are the same |
| Added | `watch`, `streams_probe` | each fails when what it guards is taken out |
| Reclassified | all, into profiles | tests/profiles.cmake |

No suite was removed because there is no fault-to-suite record to show that another covers it. A suite that keeps the coverage of code can still lose detection of faults, and the defect harness names only the first suite that fails. Defect 403 shows the difference: the harness reports `streams`, while `native_code` and `streams_generated` notice it too.

**`pr` holds every suite.** With parallel runs the whole set fits a 3 to 5 minute job on Linux, so leaving suites out would trade coverage for nothing shown to be needed.

### Added tests checked by breaking what they guard

| Broken on purpose | Result |
| --- | --- |
| benchmarks/watch.c, child does not reset SIGALRM | `watch`: "ignored, alone: no end" |
| benchmarks/watch.c, parent keeps no deadline | `watch`: "plain, late" fails |
| streams.cmake accepts an open stream anywhere | `streams_probe` fails |
| a suite registered and not listed | configure fails |
| a listed suite not registered | configure fails |

## Outstanding findings

**bench_streams deadline.** 0.9.0 set `alarm` in each child, which does nothing when SIGALRM is inherited ignored or blocked. `4d18e8a` moved the deadline to benchmarks/watch.c, which resets and unblocks the signal and keeps the time in the parent. It now links and `watch` tests it in 16 cases. `bench_streams` itself was built, not run. Its children are in a process group of their own, so an interrupt from a terminal no longer reaches them: they end by their alarm, within about a minute.

**Same weakness elsewhere, not changed:** benchmarks/bench.c, compare.c and native.c set `alarm` without resetting the signal. benchmarks/README.md states a 60 second deadline for `bench.c`.

**Closed streams under the macOS sanitizer.** Evidence is one hosted failure on macOS 15 arm64 with sanitizers, where Release passed the same line, and the explanation that the runtime of the sanitizer takes the free descriptor. It was not reproduced here. The line with a stream open the wrong way round still runs everywhere and keeps the failure path covered. The skip of the closed form is now accepted only in a sanitizer build on macOS. On Linux with sanitizers nothing was skipped.

**Review of what followed the first automated review of 0.9.0.** `compiler/ir/streams.c` and documentation changes are outside this audit. The closed-stream probe is covered above and broke the defect harness. The `alarm` answer to the deadline finding was insufficient. `4d18e8a` also changes `emulate.c`, `world.c`, `scalar.c` and `campaign.h` for speed: `runtime` was compared as above, the other two keep one temporary file and pass their campaigns.

## Profiles and commands

```sh
ctest --test-dir build --parallel 2 -L '^fast$' --no-tests=error     # fast
ctest --test-dir build --parallel 2 -L '^pr$' --no-tests=error       # pr
ctest --test-dir build --parallel 2 --no-tests=error                 # full
cmake -P tooling/gates.cmake                                         # full, Release and sanitizers
cmake -Dpart=campaigns -Dwork=DIR -P tooling/exhaustive.cmake        # exhaustive, Linux x86_64
cmake -Dpart=mutation -Dwork=DIR -P tooling/exhaustive.cmake
cmake -Dpart=defects -Dwork=DIR -P tooling/exhaustive.cmake
cmake -Dwork=DIR -Donly=403 -Dattribute=ON -P tests/defects.cmake    # which suites notice
```

## Hosted runner time (estimate)

The four jobs of the baseline on `main` took about 40 runner minutes. A commit of a pull request ran them twice, for the push and for the request, so about 80. The estimate for this change is 16 to 20 minutes for one run: about 75% less for a pull request commit and about 55% less for `main`. It rests on the local ratios above. The macOS jobs, which run 3 places, are the least certain.

The exhaustive workflow is new cost: six Linux jobs each week. By the earlier record the four defect shards run for more than an hour.

## Inventory

"Harness" says in which lists of tests/defects.cmake a suite stands: F front, C emitted C, N native code. Other suites have no recorded defect responsibility, which is not evidence that they detect nothing. Seconds are serial Release runs on one host, baseline then candidate. Fixed seeds and counts are in the sources and CMakeLists.txt. A failure repeats with the same command.

Suites write only below their `test-work` directory or to unnamed temporary files. Those of the driver start compilers, linkers and the programs made. All need the C17 compiler they were built with.

| Suite | Protects | Size | Platform | Profile | Harness | Seconds |
| --- | --- | --- | --- | --- | --- | --- |
| core | public calls, spans, limits, deterministic emission | 512 sums | all | fast | | 0.0 / 0.0 |
| protocol | CLI JSON, exit status, no overwrite | examples | all | fast | | 0.7 / 0.6 |
| control | Computational Core, limits, mutated EryIR | 20k + 20k | all | fast | | 0.1 / 0.1 |
| memory | arrays, regions, host failures, mutated EryIR | 40k + 40k | all | fast | | 0.3 / 0.2 |
| resource | owned buffers, release balance | 40k | all | fast | | 0.2 / 0.2 |
| compose | owning structs, split loans | fixed | all | fast | F | 0.0 / 0.0 |
| hostile | validator against forged EryIR | 60k + 60k | all | fast | F | 0.5 / 0.5 |
| separate | both disjointness proofs against a model | 100k | all | fast | F | 1.0 / 0.9 |
| native_code | every native operation at its edges | 5M calls | all | fast | N | 1.3 / 1.3 |
| reciprocal | division by a constant | exhaustive to 11 bits | all | fast | N | 1.4 / 1.3 |
| facts | checks that native code may leave out | about 40 programs | all | fast | N | 0.9 / 0.5 |
| witness | witness against every byte of code and object | 3M random strings | all | pr | N | 5.7 / 5.7 |
| forged | hand-written code, right and wrong | fixed | all | fast | N | 0.0 / 0.0 |
| forged_memory | one broken memory rule each | fixed | all | fast | N | 0.0 / 0.0 |
| forged_streams | host operations by hand | 31 | all | fast | N | 0.0 / 0.0 |
| streams | `std::io` in the interpreter | scripted | all | fast | F | 0.0 / 0.0 |
| forged_access | operations on arguments and files by hand, since 0.9.1 | 55 | all | fast | N | |
| access | `std::args`, `std::fs`, `std::text` in the interpreter, since 0.9.1 | scripted | all | fast | F | |
| access_generated | random programs with arguments and files, since 0.9.1 | 60k, 30k native | all | fast | N | |
| access_programs | the same through the driver, with real files and failures, since 0.9.1 | fixed | POSIX | fast | C, N | |
| reach | witness without the validator | fixed | all | fast | N | 0.0 / 0.0 |
| heap | native runtime against a model | 1.2M steps | all | fast | N | 1.0 / 1.0 |
| runtime_0 | every change of every runtime instruction | seed 7, part 1 of 4 | all | pr | N | 55.4 / 25.7 |
| runtime_1 | same | part 2 | all | pr | | 59.3 / 26.7 |
| runtime_2 | same | part 3 | all | pr | | 53.5 / 24.7 |
| runtime_3 | same | part 4 | all | pr | | 54.9 / 25.0 |
| abi | calling convention from both sides | 12k signatures | all | fast | N | 0.5 / 0.5 |
| guard | stack probes and frame limits | fixed | all | fast | N | 0.4 / 0.4 |
| oom | each allocation failing | all of them | Linux | fast | N | 0.0 / 0.0 |
| infer | inference, exclusive loans, header removal | 80k + 60k | all | fast | | 0.6 / 0.6 |
| context | numbers without a suffix | 20k | all | fast | F | 2.7 / 2.8 |
| whole | storage lent whole, byte literals | every byte | all | fast | F | 0.0 / 0.0 |
| types | Type and Data Core, 8-bit operands | exhaustive | all | fast | | 0.8 / 0.8 |
| mutate | mutated sources and EryIR of examples | 160k + 160k | all | pr | | 5.7 / 5.7 |
| modules | modules and generics | fixed | all | fast | F | 0.2 / 0.2 |
| flow | path conditions against a model | 200k, seed 1 | all | fast | F | 2.7 / 2.7 |
| mutants_files | accepted changes of linked files still run right | fixed | Linux x86_64 | fast | N | 3.1 / 3.1 |
| mutants_types | same, operations of each type | fixed | Linux x86_64 | fast | N | 1.4 / 1.4 |
| mutants_owners | same, storage and owners | fixed | Linux x86_64 | fast | N | 3.9 / 4.0 |
| driver | driver against failing tools and writes | fixed, runs alone | POSIX | fast | N | 7.3 / 7.3 |
| native | generated and example programs through C | 4000, 40 native | all | fast | | 5.9 / 6.2 |
| modules_native | module files on disk, digests | fixed | all | fast | C | 0.3 / 0.3 |
| memory_native | memory programs, release hook, failures | 4000, 24 native | all | pr | | 8.4 / 8.7 |
| resource_native | same for owned buffers | 10k, 24 native | all | pr | | 12.2 / 12.7 |
| compose_native | same for owning structs | 10k, 24 native | all | pr | C | 16.4 / 17.4 |
| typed_native | typed programs, handwritten C | 24 and sweeps | all | pr | | 13.1 / 13.7 |
| typed_programs | typed programs in the interpreter | 20k | all | pr | | 6.1 / 6.2 |
| direct | native command on repository programs | all of them | all | fast | N | 0.4 / 0.4 |
| streams_generated | random stream programs, two engines | 100k, sanitizers 10k | all | pr | N | 11.5 / 11.7 |
| streams_programs | applications with real streams | examples | POSIX | fast | C | 1.7 / 1.7 |
| streams_random | same, generated | 24 | POSIX | fast | | 1.6 / 1.7 |
| scalar_native_0 | four engines on scalar programs | 25k, sanitizers 5k | all | pr | | 28.7 / 29.1 |
| scalar_native_1 | same | next 25k | all | pr | | 27.0 / 27.4 |
| scalar_native_2 | same | next 25k | all | pr | | 27.8 / 28.0 |
| scalar_native_3 | same | next 25k | all | pr | | 29.3 / 29.0 |
| campaign_memory | memory programs, fixed seeds from 100000 | 26k | all | pr | | 13.5 / 13.6 |
| campaign_resource | same | 44k | all | pr | | 17.1 / 17.6 |
| campaign_compose | same | 34.5k | all | pr | | 30.1 / 30.1 |
| campaign_typed | same | 26k | all | pr | | 20.1 / 20.3 |
| x64_selection | encoding of the assembly emitter | fixed | all | fast | | 0.0 / 0.0 |
| x64_native | the assembled functions run | fixed | x86_64 POSIX | fast | | 0.0 / 0.0 |
| watch | benchmark deadline under inherited signals | 16 cases | POSIX | fast | | new / 8.9 |
| streams_probe | the closed-stream skip stays narrow | one case | POSIX | fast | | new / 0.1 |

Run by hand, not registered: `observe_tool` compares two builds, `bench` and the other benchmark programs measure, and the three exhaustive parts above. Platform "all" means where CMake registers it on Linux and macOS, and native code is run only on Linux x86_64.

Recorded regressions that a suite exists for: `forged_memory` covers planted defects that nothing else noticed, `guard` and `forged` the stack rule that 0.7.0 accepted wrongly, `reach` three gaps of the witness.

## Not validated

* macOS, both builds, and the hosted workflows. A push of this branch starts no run: open a pull request or dispatch the workflow.
* Clang sanitizer builds: the host has no runtime for them.
* 415 of the 416 planted defects that there were then. The harness changes are exercised by defect 403 with `attribute=ON`.
* Interference was not searched for beyond full parallel runs that passed. One run of each is no proof that none is left.
* The exhaustive workflow has never run on a hosted runner. Its `mutation` and `campaigns` commands passed locally, in about 3 and 12 minutes at 4 jobs. Workflow files were parsed as YAML, not checked by a workflow linter.
