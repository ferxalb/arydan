# Benchmarks

On a POSIX host with a Release build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bench
```

`bench.c` runs twelve kernels from `kernels/`. Four are scalar: a modular arithmetic loop, repeated Euclidean GCD calls, trial-division primality and Collatz lengths. Eight use memory: `scan` sums a 65,536-element buffer through a slice, `bytes` turns the case of the letters in a 65,536-byte text in place and adds up the bytes, `stencil` updates a 1,024-element fixed array in place, `churn` enters a region and allocates 64 elements on every iteration, `lend` has a function write one of its caller's 1,024-element arrays from the other, through an exclusive loan and a shared slice, `relay` moves an owned buffer through a function on every iteration and replaces it with a new one on every fourth, `parcel` does the same with a struct of two numbers and two buffers and replaces the struct, or one buffer in it, on every fourth, and `split` lends two neighbouring ranges of one 1,024-element array to one call, both exclusively. Each has an Erydan source and a handwritten C counterpart with the same checks in the same order (`checked.h`). Both translation units are compiled through `harness.c` by the same compiler with the same flags, at `-O0` and `-O2`, without LTO. The memory kernels also build the C counterpart with index checks removed, to measure what the checks cost in C. Inputs pass from `argv` through `volatile` objects so kernels cannot be folded at compile time. Results must match before timings are reported. Run samples rotate order after one warm-up pass, and every child has a 60 second deadline.

`erydan build` is measured at `--opt 0` and at its default, `-O2`.

Wall times include process startup. Compile and validation times measured in process do not. Peak RSS is what `wait4` reports for the direct child, which for a compiler driver may omit its helpers. Latencies of a few milliseconds are dominated by process creation. Timings are not reproducible from the public record, because hardware and power details are deliberately unpublished. See [recorded results](results.md).

Not measured by `bench.c`: interpreter throughput and rejected input, which the next section covers. Not measured at all: edit and cache workloads.

## Comparing two builds

`core_bench` (Linux, built with the tests) measures one stage of one workload per process: lexing, parsing with name resolution and lowering, validation, the whole of `compile`, C emission or interpretation, with allocation counts, peak heap bytes of one operation and peak resident memory. The workloads are generated or derived from the kernels and cover small programs, programs near the source limits, many functions and names, deep nesting, large control-flow graphs, rejected source, a hostile EryIR block layout, region churn, array and slice copies, functions without header types (`open`), exclusive loans (`loans`, `lend`), owned buffers (`owners`, `relay`), structs that own buffers (`parts`, `parcel`) and loans of neighbouring ranges (`ranges`, `split`). `suffixed`, `contextual` and `mismatched` are one source of numbers without a suffix with three endings: one that needs a single reading, one that has all of it read again and one that both readings refuse. Lowering happens inside the parser and is not timed apart.

`bench_compare` runs two builds of those, or of the CLI, on one host. Build the older tree separately, with `core_bench` and `compare.c` added if it predates them, then:

```sh
taskset -c 2 bench_compare core OLD/core_bench OLD_SOURCE NEW/core_bench NEW_SOURCE 31 40 core.csv
taskset -c 2 bench_compare cli OLD/erydan NEW/erydan . WORK_DIR 41 cli.csv
```

Each side runs its own `core_bench`, since a hand-built EryIR workload follows the IR of its build. The workloads and their source text are the same on both sides. A workload an older build cannot compile ends the comparison. New workloads stand last in the list, so all the shared ones are complete by then. Measure a new one alone, with its name as a last argument and the newer build on both sides. `small/eval` runs one tiny program in under 100 ns and mostly shows where the compiler placed the code. Element width is a property rather than a timing: tests/conformance/oom.c asserts on Linux that the interpreter requests one byte per `u8` or `bool` element.

Each sample is a fresh process, the two sides alternate which runs first and one pair is discarded as warm-up. It prints medians, p95, interquartile range, CPU time, the median of paired ratios with a 95% bootstrap interval, peak resident memory, allocations and peak heap, and writes every sample to the CSV. It stops if the two builds observe different behavior. Run it once with the same build on both sides to see the noise floor of the host.

## Scaling workloads

`bench_scale LINES DIRECTORY [SAMPLES [native]]` generates reproducible multi-module programs of about 1,000, 10,000 and 100,000 lines (970, 9,597 and 95,881 lines across 4, 15 and 127 modules), including cross-module calls and generic specializations. It writes the modules to a fresh `DIRECTORY`, compiles and emits C `SAMPLES` times in process, prints median compile/emit times, function and specialization counts, emitted C bytes, peak RSS and the evaluated result. Run one size per process.

With `native` it makes machine code in place of C and also prints the median time of each stage: liveness and profile, allocation, selection, encoding, the witness and the object. The clock is read several times for each function, so the stages add up to a little more than the whole. DIRECTORY keeps the modules, so the same program can go through a complete build of the driver, which adds reading the files, the linker and the check of the linked file:

```sh
bench_scale 100000 DIR 11 native
time erydan build DIR/main.ery --backend native --target x86_64-linux --out PROGRAM
```

## Speed of native code

`bench_native EMITTER SOURCE_DIR WORK_DIR ROUNDS CC [CC]` (Linux and macOS on x86_64) runs all kernels with smaller counts as functions in one process: the native code, the emitted C and the handwritten C, the last two from each compiler at `-O0` and `-O2` as shared objects. All sides have the same checks in the same order, take the same arguments through a pointer and must return the same value. They take turns to go first, after one round to warm up. The routines of the runtime are the ones a program carries, but their two system calls go through functions of the test. First it prints what a pair of allocation and release costs, for five sizes in a region and owned, with the loop alone for comparison. EMITTER is `generated_tool`.

```sh
taskset -c 2 bench_native BUILD/generated_tool benchmarks WORK_DIR 11 /usr/bin/cc
```

## Programs with streams

`bench_streams ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]` (Linux x86_64) builds the programs of examples/system natively, with the C backend and as the same programs in C from `streams_c.c`. Each CC compiles only the last of these, at `-O2`. The C backend uses the compiler that ERYDAN was configured with. A process that runs for more than a minute is ended and the benchmark fails. It prints the median time of the build and of a run, the size of the file and the peak resident memory. `copy` and `count` read 256 MiB of random bytes from a file, and `copy` also runs between two pipes, where a process at each end shares the time. The C has the same buffer and the same transfers but no checks of indexes and sums. Give an empty WORK_DIR with room for the input.

```sh
bench_streams BUILD/erydan . WORK_DIR 15 /usr/bin/gcc /usr/bin/clang
```

## Programs with arguments and files

`bench_files ERYDAN SOURCE_DIR WORK_DIR ROUNDS CC [CC]` (Linux x86_64) does the same for `args`, `number`, `filecat` and `filecopy` of examples/system and for `load.ery`, which reads a file of 1 MiB 1,024 times. The same programs in C are in `files_c.c`, with the same buffers and calls of the system. The file has 1 MiB, the most that `filecat` and `filecopy` take. Give an empty WORK_DIR.

```sh
bench_files BUILD/erydan . WORK_DIR 25 /usr/bin/gcc /usr/bin/clang
```

## A server

`bench_http ROUNDS SECONDS CONNECTIONS RATE SERVER...` (Linux) puts load on servers that take a port, a number of connections and nothing else, as examples/system/server.ery does. Each round starts every server once, in turn, on a processor of its own, and asks for `/health` over connections that stay, from up to three others. With RATE 0 each connection asks again at once, so the server is what limits the rate. Otherwise that many requests in a second are due at fixed times and the delay counts from when each was due, so a server that stops for a moment is not flattered. The first half second is not measured, and every byte of every answer is compared: a wrong one ends the benchmark.

`http_c` is the same server in C: the same places, buffers, limits, grammar, answers and calls of the system. tests/differential/client.c passes against it, as `network_client COMMAND`.

```sh
build/erydan build examples/system/server.ery --native --app --allow-net --out server
build/bench_http 5 2 63 0 ./server build/http_c
build/bench_http 5 2 63 40000 ./server build/http_c
```

It needs four processors with nothing else to do. Client and server share one machine and its loopback, so most of the time is the system's, and the rates say little of a network.

## Accepting a performance change

State the expected benefit and the smallest meaningful change before the run.
Use a separate build tree per revision and configuration. Rebuild both from
their own sources. Never select a cached executable by a version label alone.
Record the source revision and whether it was modified, target, backend, build
mode, flags, input, work count and metric units. Follow the publication limits
in AGENTS.md. A local experiment with unrecorded inputs cannot qualify a release.

### Correctness before timing

* Compare results to an independent expectation, including error cases,
  boundary sizes and the first trap with its span. Run the interpreter and
  each executable backend where applicable. Keep the validator and witness
  enabled. Classify a cross-built artifact as emitted until run on its target.
* Check arithmetic for sample storage and counters. Bound setup, workers,
  children and teardown. If a required worker fails, reject the run even
  during warmup. Never replace a missing value with zero.
* For a fixed request count, connect and warm up every worker, then release
  them together. Measure through the final response. Require exactly the
  requested number of valid samples. For a timed window report completions,
  offered load and how outstanding requests are treated. Reject empty samples.
* Compare the same protocol, payload, checks, concurrency, connection reuse
  and transport. Label mixed implementations by both the application code
  and the event loop. Never combine their measurements with whole programs.

### Deciding from the measurements

Run the baseline against itself first. Alternate baseline and candidate in
paired trials, reversing which goes first. Keep trial summaries, including
outliers. For each metric report the median paired change and spread, sample
count and variation of the control. If the direction changes across trials or
the effect is within control variation, record it as unresolved. Repeat on a
quiet host before claiming a gain or loss. A single smoke run checks wiring.

For each host and target compare with the previous revision and with the
equivalent C built locally. Report throughput, CPU per operation, latency
percentiles and peak memory separately. Compare tail latency at a common
offered rate as well as at saturation. Check for a saturated client. Record
the cost of compilation, verification and the size of the final program.
A repeatable regression outside the declared budget blocks acceptance until
resolved or explicitly reviewed and documented by a maintainer.

### Evidence by subsystem

| Change | Inspect | Exercise |
| --- | --- | --- |
| Register allocation | Stack traffic, frame size and moves across calls | Register pressure, nested loops and calls |
| Bounds and arithmetic | Checks retained and independently justified omissions | Empty ranges, extrema, competing traps and aliasing |
| Inlining and layout | Calls, branches and text growth | Hot paths and uncommon errors |
| Bulk operations | Instructions per byte and code size | Zero, vector width plus or minus one, alignment and guarded ends |
| Socket wait | Work per wait and per ready socket | One and 63 connections, sparse slots, backpressure, expiry and reuse |
| Verification | Time and peak memory per suite | Same inputs, mutations, rejection reasons and deadlines |

## Byte operations and servers on macOS

`bench_bytes C++_LIBRARY [ROUNDS]` calls `find`, `count`, `eq`, `prefix` and `put` of the native backend and the same in C++ from `bytes_cpp.cpp`, in alternating order, and checks each answer. The time of a call comes first. Rates are decimal, GB/s, and left out where an answer comes before the end. Lengths up to 65,536 bytes stay in the caches; `32 MiB by 1 MiB` shows what memory gives.

```sh
clang++ -std=c++20 -O3 -shared -fPIC benchmarks/bytes_cpp.cpp -o build/bytes_cpp.dylib
build/bench_bytes build/bytes_cpp.dylib 5
```

`bench_api.c` drives `examples/backend/api.ery` and its equal in C++, `api_cpp.cpp`. `verify SERVER` checks one alone. `same SERVER SERVER` sends both the same requests, valid and not, and requires the same bytes from both, which is what makes a comparison of their speed fair. `bench SERVER HOST OPEN ACTIVE SECONDS` and `users SERVER RECORDS SECONDS` measure. A server is linked with the `libery_netx.a` beside the compiler that made it, so that has to be a Release build: check `CMAKE_BUILD_TYPE` in its `CMakeCache.txt`.

```sh
apple="-framework CoreFoundation -framework Security"
clang -std=c17 -O2 benchmarks/bench_api.c $apple -o build/bench_api
clang++ -std=c++17 -O3 benchmarks/api_cpp.cpp $apple -o build/api_cpp
build/erydan build examples/backend/api.ery --host --app --allow-net --allow-files --out build/api
build/bench_api verify build/api && build/bench_api verify build/api_cpp
build/bench_api same build/api build/api_cpp
build/bench_api bench build/api 127.0.0.1 63 63 1.5
```
