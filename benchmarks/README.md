# Benchmarks

On a POSIX host with a Release build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target bench
```

`bench.c` runs seven kernels from `kernels/`. Four are scalar: a modular arithmetic loop, repeated Euclidean GCD calls, trial-division primality and Collatz lengths. Three use memory: `scan` sums a 65,536-element buffer through a slice, `stencil` updates a 1,024-element fixed array in place and `churn` enters a region and allocates 64 elements on every iteration. Each has an Erydan source and a handwritten C counterpart with the same checks in the same order (`checked.h`). Both translation units are compiled through `harness.c` by the same compiler with the same flags, at `-O0` and `-O2`, without LTO. The memory kernels also build the C counterpart with index checks removed, to measure what the checks cost in C. Inputs pass from `argv` through `volatile` objects so kernels cannot be folded at compile time. Results must match before timings are reported. Run samples rotate order after one warm-up pass, and every child has a 60 second deadline.

`erydan build` is measured at `--opt 0` and at its default, `-O2`.

Wall times include process startup. Compile and validation times measured in process do not. Peak RSS is what `wait4` reports for the direct child, which for a compiler driver may omit its helpers. Latencies of a few milliseconds are dominated by process creation. Timings are not reproducible from the public record, because hardware and power details are deliberately unpublished. See [recorded results](results.md).

Not measured: interpreter throughput, malformed input near EOF, edit and cache workloads.
