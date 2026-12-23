# Recorded results

## Inference and ownership

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is version 0.2. Each figure is the median of 21 fresh processes per side, alternated and pinned to one processor. "Ratio" is new over old, the median of paired ratios. Running one build against itself moved this set of medians by up to 7%. See [how to reproduce](README.md).

### Compile, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 0.6 / 0.6 | 1.00 | 0.8 / 0.8 | 1.02 |
| nested/compile | 8.9 / 8.8 | 0.99 | 9.7 / 10.0 | 1.02 |
| terms/compile | 63.5 / 58.1 | 0.94 | 65.9 / 65.8 | 1.01 |
| literal/compile | 72.8 / 72.5 | 0.96 | 98.9 / 99.0 | 1.01 |
| names/compile | 165.4 / 161.4 | 0.99 | 171.1 / 171.3 | 1.01 |
| deep/compile | 136.1 / 135.4 | 0.99 | 85.7 / 86.1 | 1.01 |
| cfg/compile | 193.0 / 190.1 | 0.98 | 196.1 / 199.3 | 1.01 |
| rejected/reject | 113.4 / 109.2 | 1.03 | 110.5 / 110.0 | 0.99 |

### Validation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| nested/validate | 2.3 / 2.0 | 0.85 | 2.5 / 2.6 | 1.04 |
| terms/validate | 27.9 / 23.2 | 0.79 | 29.1 / 31.4 | 1.03 |
| literal/validate | 47.7 / 39.0 | 0.84 | 48.8 / 49.5 | 1.02 |
| names/validate | 12.8 / 11.2 | 0.80 | 18.2 / 19.4 | 1.06 |
| deep/validate | 46.3 / 42.9 | 0.93 | 29.5 / 30.1 | 1.03 |
| cfg/validate | 51.3 / 48.1 | 0.94 | 58.9 / 60.5 | 1.03 |
| hostile/validate | 54.3 / 53.4 | 0.95 | 71.5 / 70.7 | 0.98 |

### Interpretation, milliseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| arith/eval | 6.5 / 6.1 | 0.93 | 7.7 / 7.7 | 1.01 |
| gcd/eval | 2.3 / 2.2 | 0.97 | 2.9 / 2.9 | 1.01 |
| primes/eval | 5.7 / 5.3 | 0.97 | 7.4 / 7.3 | 1.00 |
| collatz/eval | 9.6 / 9.0 | 0.93 | 9.6 / 9.8 | 1.02 |
| calls/eval | 4.5 / 4.3 | 0.99 | 5.2 / 5.2 | 1.00 |
| scan/eval | 5.5 / 5.2 | 0.94 | 8.0 / 7.7 | 0.99 |
| stencil/eval | 4.1 / 3.8 | 0.94 | 2.9 / 3.0 | 1.06 |
| churn/eval | 2.4 / 2.4 | 1.04 | 1.4 / 1.4 | 1.03 |
| copies/eval | 0.6 / 0.6 | 1.01 | 0.3 / 0.3 | 1.03 |

Lexing, parsing and emission stayed between 0.83 and 1.04.

Four medians moved up by more than 5%:

* `small/eval`, 68 to 75 ns with GCC (1.08) and 62 to 70 ns with Clang (1.14), and `stencil/eval` with Clang (1.06). Both interpreters execute exactly as many instructions as before for these programs: 567 and 472 for `small`, 2,280,359 and 2,163,642 for a short `stencil`. The new opcode moved the unlikely paths of the interpreter within its machine code. With functions and loops aligned to 64 bytes in both Clang builds the ratios are 1.01 and 0.99.
* `names/validate` with Clang (1.06, about 1 of the 171 microseconds of its compile). The validator now also inspects calls and executes 2.7% more instructions on such a program. Aligned, the ratio is 1.05. The remaining difference was not attributed. GCC executes 12% fewer instructions than before.

### New workloads, microseconds

`open` is `names` without a type in any function header, so its difference from `names` is the cost of inference, which is within noise here. `loans` passes exclusive loans through many calls. `lend` interprets the kernel of that name.

| Workload | GCC | Clang |
| --- | --- | --- |
| open/parse | 144.9 | 129.6 |
| open/compile | 159.1 | 149.1 |
| loans/validate | 97.2 | 130.7 |
| loans/compile | 184.6 | 206.9 |
| lend/eval | 1698.8 | 1876.2 |

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Peak heap of one `compile`, small program | 175,584 B | 177,280 B |
| Peak heap of one `compile`, about 900 blocks | 339,920 B | 339,920 B |
| Peak heap of the parse step alone | 45,752 B | 47,448 B |
| Peak heap of one `evaluate` | unchanged | unchanged |
| `erydan` binary, GCC | 69,536 B | 81,592 B |
| `erydan` binary, Clang | 64,928 B | 72,904 B |

The parse step holds 1,696 bytes more after adding a fixed table of unknown types and narrowing the scope table. No allocation was added to any stage. The binary grew by the inference code, the new validator rules and inspection v2.

### Native execution, milliseconds

The emitted C is byte identical to the old build's for all 22 examples and kernels that existed, and so are the seven linked kernels with GCC, so their execution did not change. Medians of 11 runs in this session, at `-O2`, Erydan / C / C without index checks:

| Kernel | GCC | Clang |
| --- | --- | --- |
| mix | 159.9 / 161.0 / – | 133.6 / 136.8 / – |
| gcd | 98.7 / 98.7 / – | 89.4 / 88.3 / – |
| primes | 255.0 / 244.2 / – | 295.6 / 297.6 / – |
| collatz | 59.2 / 60.7 / – | 81.6 / 76.5 / – |
| scan | 354.5 / 351.7 / 352.8 | 370.2 / 373.1 / 373.9 |
| stencil | 294.6 / 307.5 / 306.1 | 350.3 / 351.7 / 358.7 |
| churn | 89.2 / 87.4 / 86.7 | 104.5 / 90.6 / 88.0 |
| lend | 64.3 / 65.6 / 65.4 | 80.6 / 80.0 / 69.6 |

`lend` writes 61 million elements through exclusive loans at the speed of its checked C counterpart. With Clang, `collatz` and `churn` were 7% and 15% slower than theirs. Their emitted C did not change with this version and the cause was not examined.

### Command line, milliseconds (old / new), GCC build, 21 runs

| Command | Time | ratio |
| --- | --- | --- |
| cli/version | 0.77 / 0.77 | 0.99 |
| cli/check | 1.00 / 1.05 | 1.00 |
| cli/run | 1.37 / 1.33 | 0.97 |
| cli/build-O0 | 65.3 / 65.6 | 0.99 |
| cli/build-O2 | 77.4 / 76.5 | 0.99 |

## Core acceleration

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is the tree before the acceleration work, built from the same sources for the benchmark tools. Each figure is the median of 31 fresh processes per side, alternated, pinned to one processor, on a warm cache. "Ratio" is new over old, the median of paired ratios. Running one build against itself moved medians by up to about 6%, so treat smaller differences as noise. Only software timers were used. See [how to reproduce](README.md).

### Compilation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 31.8 / 0.8 | 0.03 | 42.9 / 0.8 | 0.02 |
| nested/compile | 53.9 / 8.1 | 0.14 | 50.2 / 8.9 | 0.17 |
| terms/compile | 81.4 / 49.0 | 0.60 | 103.4 / 70.9 | 0.67 |
| literal/compile | 732.8 / 65.1 | 0.09 | 1901.5 / 106.5 | 0.06 |
| names/compile | 1289.8 / 182.3 | 0.14 | 747.6 / 102.8 | 0.14 |
| deep/compile | 582.3 / 133.4 | 0.23 | 483.5 / 115.7 | 0.25 |
| cfg/compile | 706.9 / 199.8 | 0.28 | 743.1 / 186.7 | 0.25 |
| rejected/reject | 186.6 / 121.4 | 0.66 | 161.7 / 104.2 | 0.66 |

### Validation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/validate | 23.1 / 0.1 | 0.00 | 31.3 / 0.1 | 0.01 |
| nested/validate | 42.0 / 2.6 | 0.06 | 34.8 / 2.5 | 0.07 |
| terms/validate | 39.4 / 17.5 | 0.45 | 58.9 / 31.8 | 0.53 |
| literal/validate | 48.9 / 26.5 | 0.54 | 83.7 / 47.8 | 0.55 |
| names/validate | 55.7 / 20.0 | 0.35 | 43.5 / 14.5 | 0.34 |
| deep/validate | 472.6 / 43.6 | 0.09 | 276.0 / 31.3 | 0.11 |
| cfg/validate | 575.5 / 59.7 | 0.10 | 406.5 / 47.0 | 0.12 |
| hostile/validate | 113502.0 / 64.6 | 0.00 | 109577.2 / 69.9 | 0.00 |

### Lexing and parsing with name resolution and lowering, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| nested/lex | 3.4 / 1.9 | 0.55 | 3.8 / 3.2 | 0.86 |
| cfg/lex | 57.5 / 37.8 | 0.65 | 30.5 / 26.8 | 0.93 |
| nested/parse | 9.1 / 6.3 | 0.68 | 10.0 / 8.3 | 0.83 |
| terms/parse | 49.9 / 41.9 | 0.84 | 48.0 / 42.1 | 0.88 |
| literal/parse | 673.4 / 41.2 | 0.06 | 1372.6 / 40.6 | 0.03 |
| names/parse | 759.9 / 104.9 | 0.14 | 793.7 / 123.8 | 0.14 |
| deep/parse | 100.3 / 81.7 | 0.80 | 52.9 / 52.7 | 0.93 |
| cfg/parse | 132.1 / 86.5 | 0.77 | 101.1 / 95.2 | 0.95 |

### Interpretation, milliseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| arith/eval | 8.7 / 7.4 | 0.84 | 7.1 / 6.0 | 0.85 |
| gcd/eval | 3.2 / 2.5 | 0.80 | 3.3 / 2.4 | 0.84 |
| primes/eval | 5.9 / 4.7 | 0.82 | 9.2 / 8.4 | 0.91 |
| collatz/eval | 11.5 / 8.3 | 0.74 | 14.2 / 11.7 | 0.83 |
| calls/eval | 6.9 / 5.4 | 0.78 | 8.3 / 6.2 | 0.76 |
| scan/eval | 7.4 / 6.0 | 0.79 | 7.4 / 5.4 | 0.74 |
| stencil/eval | 4.5 / 3.6 | 0.75 | 5.9 / 4.4 | 0.74 |
| churn/eval | 2.5 / 2.1 | 0.85 | 2.3 / 1.9 | 0.80 |
| copies/eval | 0.6 / 0.5 | 0.78 | 0.7 / 0.5 | 0.75 |

### C emission, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| nested/emit | 28.7 / 28.4 | 1.00 | 28.8 / 28.5 | 0.99 |
| terms/emit | 591.5 / 590.2 | 1.00 | 602.1 / 601.6 | 1.00 |
| names/emit | 108.7 / 108.4 | 1.02 | 133.2 / 132.5 | 0.99 |
| cfg/emit | 270.7 / 269.1 | 1.00 | 336.6 / 336.2 | 1.00 |

The small interpreter program fell from about 4 microseconds to under 0.1, which is the cost of the old fixed frame and not of dispatch.

* Over the nine kernels, the geometric mean of interpreter throughput rose by about 26% with GCC and 25% with Clang. Kernels dominated by division gained least.
* Emission and the emitted C did not change: the units for all seven kernels are byte identical.

### Command line, milliseconds (old / new), 41 runs

| Command | GCC build | ratio | Clang build | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 1.00 / 1.01 | 1.01 | 1.03 / 1.00 | 0.98 |
| cli/check | 1.13 / 1.08 | 0.96 | 1.17 / 1.12 | 0.94 |
| cli/run | 1.26 / 1.18 | 0.93 | 1.29 / 1.20 | 0.92 |
| cli/build-O0 | 58.17 / 54.74 | 0.93 | 94.47 / 85.61 | 0.92 |
| cli/build-O2 | 96.02 / 90.77 | 0.95 | 125.56 / 116.62 | 0.96 |

`check` and `run` use examples/memory/nested.ery. A native build is dominated by the C toolchain. The driver now wakes when the compiler exits instead of polling every 10 ms.

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Peak heap of one `compile`, small program | 1,482,176 B | 175,584 B |
| Peak heap of one `compile`, about 900 blocks | 1,482,176 B | 339,920 B |
| Peak heap of one `evaluate`, scalar kernels | 211,256 B | under 2,000 B |
| Peak resident memory of `erydan check`, GCC build | 1,812 KiB | 1,684 KiB |
| Peak heap of the parse step alone | 37,544 B | 45,752 B |
| `erydan` binary, GCC | 68,504 B | 72,904 B |
| `erydan` binary, Clang | 64,760 B | 64,928 B |

Allocation counts are unchanged: four per `compile`, one per `evaluate` plus one per non-empty region buffer. A rejected program now takes two instead of three. The parse step holds 8 KiB more for its name index.

The 95th percentiles of a few cases, mostly process timings, rose in one run or another while their medians fell. Repeats with 101 runs did not reproduce any rise beyond 6%, and running the old build against itself moved a 95th percentile by up to 34%.

## Earlier host

Host and target: macOS 26 x86_64. Apple Clang, Release build of Erydan, warm cache. One machine, one session. Treat differences of a few percent with caution and do not generalize to other hosts.

Every process timing includes a spawn floor of about 52 ms on this host, shown by `/usr/bin/true`. It is not subtracted. `erydan check` is indistinguishable from that floor. In process, parse, lowering and validation together take 0.03 to 0.10 ms, of which validating again alone takes 0.03 to 0.05 ms.

## Execution

Medians of 11 runs in milliseconds. "Unchecked" is the C counterpart with index checks removed.

| Kernel | O0: Erydan / C / unchecked | O2: Erydan / C / unchecked |
| --- | --- | --- |
| mix | 874.8 / 849.3 / – | 185.7 / 187.9 / – |
| gcd | 318.9 / 306.6 / – | 194.9 / 196.0 / – |
| primes | 1604.6 / 1490.4 / – | 432.7 / 433.1 / – |
| collatz | 781.9 / 768.1 / – | 137.7 / 138.3 / – |
| scan | 1656.1 / 1633.2 / 1624.7 | 383.0 / 382.7 / 382.5 |
| stencil | 1609.1 / 2066.9 / 1945.5 | 363.7 / 363.9 / 363.7 |
| churn | 437.0 / 445.6 / 438.0 | 354.5 / 350.6 / 351.5 |

* At `-O2`, which `erydan build` now ships, every kernel is within 1.2% of its C counterpart.
* At `-O2`, removing the index checks from C changed no median by more than 0.3%. In these kernels the arithmetic dominates, and whether the compiler moved or removed checks was not examined.
* At `-O0`, index checks cost the C counterpart 0.5% on `scan`, 6% on `stencil` and 2% on `churn`. `stencil` runs faster from Erydan than from C because the C helpers are function calls that `-O0` does not inline. It says nothing about either language.
* `churn` performs 3,000,000 region entries, zeroed allocations of 64 elements and releases, at about 118 ns per iteration including its arithmetic.

## Build and size

`erydan build --opt 0` took 357 to 361 ms and the default `-O2` 369 to 384 ms. Compiling a C counterpart alone took 298 to 320 ms. Linked kernels are 8,648 to 13,072 bytes; the largest are the memory kernels at `-O0`. Peak RSS was 32 to 36 MiB for compiler drivers, 1.7 to 2.2 MiB for kernels and at most 1.8 MiB for `erydan check`.

A program that writes all 1,048,576 budgeted elements peaks at 9.6 MiB natively. The interpreter cannot finish it within its work budget and peaked at 7.5 MiB before reporting E003. The memory examples peak at 1.8 MiB under the interpreter.

## Raw output

```text
[ 58%] Built target ery
[ 70%] Built target bench_runner
[ 88%] Built target erydan
[100%] Built target generated_tool
process floor, included in every process timing below
  /usr/bin/true          raw ms: 53.0 52.1 53.2 52.5 52.7 52.1 51.6 51.6 52.5 51.6 52.1
                         median 52.1 ms, min 51.6, max 53.2, peak RSS 1.6 MiB

mix: n=20000000 seed=12345, source 379 B erydan, 349 B C
  compile, in process    mean 0.040 ms over 200
  validate, in process   mean 0.029 ms over 200
  erydan check           raw ms: 52.7 52.8 51.4 53.1 53.0
                         median 52.8 ms, min 51.4, max 53.1, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 359.3 359.6 360.5 356.1 359.3
                         median 359.3 ms, min 356.1, max 360.5, peak RSS 32.3 MiB
  erydan build (O2)      raw ms: 369.4 361.0 368.6 370.7 362.7
                         median 368.6 ms, min 361.0, max 370.7, peak RSS 32.1 MiB
  erydan build artifact  8440 B
 -O0, result 3579140289128290
  compile erydan C       raw ms: 301.6 301.3 298.2 301.4 301.6
                         median 301.4 ms, min 298.2, max 301.6, peak RSS 32.2 MiB
  compile baseline C     raw ms: 301.1 298.4 298.3 298.7 300.5
                         median 298.7 ms, min 298.3, max 301.1, peak RSS 32.2 MiB
  run erydan             raw ms: 873.6 881.4 879.5 877.4 873.1 873.5 874.4 875.1 874.8 874.9 873.3
                         median 874.8 ms, min 873.1, max 881.4, peak RSS 1.7 MiB
  artifact               8648 B
  run baseline           raw ms: 850.2 858.7 856.8 850.0 849.2 849.3 848.1 849.1 849.2 849.6 848.4
                         median 849.3 ms, min 848.1, max 858.7, peak RSS 1.7 MiB
  artifact               8696 B
 -O2, result 3579140289128290
  compile erydan C       raw ms: 311.1 314.4 312.8 314.9 312.2
                         median 312.8 ms, min 311.1, max 314.9, peak RSS 34.0 MiB
  compile baseline C     raw ms: 310.9 311.5 312.2 314.0 311.6
                         median 311.6 ms, min 310.9, max 314.0, peak RSS 33.9 MiB
  run erydan             raw ms: 185.6 185.7 186.4 185.1 185.6 233.3 185.8 186.1 185.7 185.5 185.9
                         median 185.7 ms, min 185.1, max 233.3, peak RSS 1.7 MiB
  artifact               8720 B
  run baseline           raw ms: 187.1 189.2 188.2 188.1 188.1 187.4 188.4 187.6 187.9 187.8 187.9
                         median 187.9 ms, min 187.1, max 189.2, peak RSS 1.7 MiB
  artifact               8656 B

gcd: n=1500000 seed=7919, source 380 B erydan, 380 B C
  compile, in process    mean 0.039 ms over 200
  validate, in process   mean 0.027 ms over 200
  erydan check           raw ms: 53.3 53.5 54.7 53.4 52.1
                         median 53.4 ms, min 52.1, max 54.7, peak RSS 1.7 MiB
  erydan build --opt 0   raw ms: 356.7 355.3 363.7 357.8 353.6
                         median 356.7 ms, min 353.6, max 363.7, peak RSS 32.1 MiB
  erydan build (O2)      raw ms: 369.7 373.1 376.3 368.2 374.0
                         median 373.1 ms, min 368.2, max 376.3, peak RSS 32.6 MiB
  erydan build artifact  8440 B
 -O0, result 2500002
  compile erydan C       raw ms: 299.7 300.4 300.6 349.4 353.5
                         median 300.6 ms, min 299.7, max 353.5, peak RSS 32.1 MiB
  compile baseline C     raw ms: 298.5 298.8 299.1 300.0 300.6
                         median 299.1 ms, min 298.5, max 300.6, peak RSS 32.2 MiB
  run erydan             raw ms: 319.4 318.9 318.5 319.3 319.0 318.8 318.7 319.8 318.8 319.2 318.6
                         median 318.9 ms, min 318.5, max 319.8, peak RSS 1.7 MiB
  artifact               8680 B
  run baseline           raw ms: 307.4 306.7 306.6 306.9 306.2 306.8 306.5 306.3 306.5 306.9 306.3
                         median 306.6 ms, min 306.2, max 307.4, peak RSS 1.7 MiB
  artifact               8696 B
 -O2, result 2500002
  compile erydan C       raw ms: 311.5 312.2 311.0 313.5 311.8
                         median 311.8 ms, min 311.0, max 313.5, peak RSS 33.7 MiB
  compile baseline C     raw ms: 313.4 311.0 311.4 311.3 312.5
                         median 311.4 ms, min 311.0, max 313.4, peak RSS 33.9 MiB
  run erydan             raw ms: 195.3 195.2 194.8 194.9 195.0 195.1 194.9 194.9 203.2 194.7 194.8
                         median 194.9 ms, min 194.7, max 203.2, peak RSS 1.7 MiB
  artifact               8744 B
  run baseline           raw ms: 195.5 196.0 195.7 196.6 195.5 196.0 195.2 196.6 232.6 195.4 196.6
                         median 196.0 ms, min 195.2, max 232.6, peak RSS 1.7 MiB
  artifact               8680 B

primes: n=2000000 seed=1, source 473 B erydan, 503 B C
  compile, in process    mean 0.046 ms over 200
  validate, in process   mean 0.031 ms over 200
  erydan check           raw ms: 53.8 52.9 52.3 52.8 53.7
                         median 52.9 ms, min 52.3, max 53.8, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 361.1 356.9 360.9 457.7 366.7
                         median 361.1 ms, min 356.9, max 457.7, peak RSS 32.1 MiB
  erydan build (O2)      raw ms: 369.5 374.7 361.9 379.9 366.6
                         median 369.5 ms, min 361.9, max 379.9, peak RSS 32.3 MiB
  erydan build artifact  8440 B
 -O0, result 148932
  compile erydan C       raw ms: 302.0 301.7 298.1 299.7 299.1
                         median 299.7 ms, min 298.1, max 302.0, peak RSS 32.2 MiB
  compile baseline C     raw ms: 301.2 298.2 299.9 299.2 298.7
                         median 299.2 ms, min 298.2, max 301.2, peak RSS 32.2 MiB
  run erydan             raw ms: 1604.0 1603.6 1604.6 1670.6 1603.8 1604.7 1605.3 1648.3 1603.6 1604.2 1604.6
                         median 1604.6 ms, min 1603.6, max 1670.6, peak RSS 1.7 MiB
  artifact               8680 B
  run baseline           raw ms: 1490.4 1489.7 1493.3 1489.9 1490.4 1490.1 1489.4 1490.9 1490.5 1536.3 1538.9
                         median 1490.4 ms, min 1489.4, max 1538.9, peak RSS 1.7 MiB
  artifact               8696 B
 -O2, result 148932
  compile erydan C       raw ms: 317.0 314.7 316.6 317.9 315.6
                         median 316.6 ms, min 314.7, max 317.9, peak RSS 34.2 MiB
  compile baseline C     raw ms: 313.2 312.7 312.6 313.0 313.7
                         median 313.0 ms, min 312.6, max 313.7, peak RSS 33.8 MiB
  run erydan             raw ms: 433.1 433.3 433.6 431.9 432.7 432.4 432.6 432.7 432.6 432.2 432.7
                         median 432.7 ms, min 431.9, max 433.6, peak RSS 1.7 MiB
  artifact               8640 B
  run baseline           raw ms: 433.3 433.2 433.3 432.9 433.1 432.8 433.0 432.2 433.2 481.3 433.1
                         median 433.1 ms, min 432.2, max 481.3, peak RSS 1.7 MiB
  artifact               8592 B

collatz: n=300000 seed=1, source 419 B erydan, 410 B C
  compile, in process    mean 0.040 ms over 200
  validate, in process   mean 0.030 ms over 200
  erydan check           raw ms: 53.4 53.2 52.2 53.1 53.4
                         median 53.2 ms, min 52.2, max 53.4, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 363.0 361.6 354.6 357.7 355.2
                         median 357.7 ms, min 354.6, max 363.0, peak RSS 32.2 MiB
  erydan build (O2)      raw ms: 373.5 371.9 369.4 366.4 372.1
                         median 371.9 ms, min 366.4, max 373.5, peak RSS 32.7 MiB
  erydan build artifact  8608 B
 -O0, result 442
  compile erydan C       raw ms: 300.4 300.3 300.0 300.5 300.4
                         median 300.4 ms, min 300.0, max 300.5, peak RSS 32.1 MiB
  compile baseline C     raw ms: 301.2 298.5 299.2 298.9 298.4
                         median 298.9 ms, min 298.4, max 301.2, peak RSS 32.1 MiB
  run erydan             raw ms: 782.1 782.0 782.4 781.3 782.2 782.3 781.9 781.9 781.8 781.8 781.4
                         median 781.9 ms, min 781.3, max 782.4, peak RSS 1.7 MiB
  artifact               8648 B
  run baseline           raw ms: 769.3 767.5 768.6 768.3 768.4 767.8 769.5 768.1 767.7 768.1 768.0
                         median 768.1 ms, min 767.5, max 769.5, peak RSS 1.7 MiB
  artifact               8696 B
 -O2, result 442
  compile erydan C       raw ms: 312.0 310.9 312.8 312.9 312.5
                         median 312.5 ms, min 310.9, max 312.9, peak RSS 33.8 MiB
  compile baseline C     raw ms: 310.4 311.5 310.9 310.2 309.6
                         median 310.4 ms, min 309.6, max 311.5, peak RSS 33.3 MiB
  run erydan             raw ms: 137.7 137.7 138.6 137.4 137.5 137.5 137.8 137.8 137.5 137.8 136.7
                         median 137.7 ms, min 136.7, max 138.6, peak RSS 1.7 MiB
  artifact               8720 B
  run baseline           raw ms: 139.5 138.2 139.8 138.2 138.1 138.1 138.3 186.9 138.2 139.6 139.1
                         median 138.3 ms, min 138.1, max 186.9, peak RSS 1.7 MiB
  artifact               8656 B

scan: n=2000 seed=7, source 625 B erydan, 594 B C
  compile, in process    mean 0.045 ms over 200
  validate, in process   mean 0.029 ms over 200
  erydan check           raw ms: 53.2 52.5 53.3 52.7 53.0
                         median 53.0 ms, min 52.5, max 53.3, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 364.3 358.1 359.3 358.4 364.9
                         median 359.3 ms, min 358.1, max 364.9, peak RSS 32.1 MiB
  erydan build (O2)      raw ms: 384.4 380.6 383.7 387.6 381.1
                         median 383.7 ms, min 380.6, max 387.6, peak RSS 36.4 MiB
  erydan build artifact  8856 B
 -O0, result 27947538
  compile erydan C       raw ms: 303.6 300.8 300.9 302.5 353.9
                         median 302.5 ms, min 300.8, max 353.9, peak RSS 32.3 MiB
  compile baseline C     raw ms: 299.5 298.9 299.9 349.2 299.6
                         median 299.6 ms, min 298.9, max 349.2, peak RSS 32.2 MiB
  compile unchecked C    raw ms: 300.1 299.2 301.2 299.3 299.7
                         median 299.7 ms, min 299.2, max 301.2, peak RSS 32.0 MiB
  run erydan             raw ms: 1656.0 1657.8 1703.5 1655.7 1655.0 1695.9 1656.9 1654.8 1655.0 1656.9 1656.1
                         median 1656.1 ms, min 1654.8, max 1703.5, peak RSS 2.1 MiB
  artifact               13072 B
  run baseline           raw ms: 1633.4 1631.5 1634.8 1633.2 1631.8 1633.7 1634.6 1632.3 1631.6 1632.7 1636.0
                         median 1633.2 ms, min 1631.5, max 1636.0, peak RSS 2.1 MiB
  artifact               8944 B
  run unchecked          raw ms: 1625.1 1626.1 1624.7 1624.3 1624.4 1624.2 1624.7 1626.1 1624.7 1625.2 1626.9
                         median 1624.7 ms, min 1624.2, max 1626.9, peak RSS 2.1 MiB
  artifact               8944 B
 -O2, result 27947538
  compile erydan C       raw ms: 321.8 319.4 319.7 319.9 320.3
                         median 319.9 ms, min 319.4, max 321.8, peak RSS 35.2 MiB
  compile baseline C     raw ms: 317.5 315.4 314.2 313.5 313.5
                         median 314.2 ms, min 313.5, max 317.5, peak RSS 34.3 MiB
  compile unchecked C    raw ms: 315.2 315.6 314.5 362.9 314.1
                         median 315.2 ms, min 314.1, max 362.9, peak RSS 34.1 MiB
  run erydan             raw ms: 382.0 383.3 383.4 382.4 383.4 437.4 382.3 382.6 383.0 382.9 383.5
                         median 383.0 ms, min 382.0, max 437.4, peak RSS 2.1 MiB
  artifact               8992 B
  run baseline           raw ms: 382.7 384.5 382.2 382.5 382.6 431.9 381.9 383.1 382.6 383.3 383.6
                         median 382.7 ms, min 381.9, max 431.9, peak RSS 2.2 MiB
  artifact               8800 B
  run unchecked          raw ms: 382.2 381.7 382.5 381.6 383.0 382.7 382.8 383.2 382.5 382.9 382.3
                         median 382.5 ms, min 381.6, max 383.2, peak RSS 2.1 MiB
  artifact               8800 B

stencil: n=50000 seed=7, source 458 B erydan, 553 B C
  compile, in process    mean 0.040 ms over 200
  validate, in process   mean 0.029 ms over 200
  erydan check           raw ms: 52.0 53.1 52.0 52.5 52.6
                         median 52.5 ms, min 52.0, max 53.1, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 366.2 364.8 357.8 360.6 358.3
                         median 360.6 ms, min 357.8, max 366.2, peak RSS 32.1 MiB
  erydan build (O2)      raw ms: 380.7 375.6 376.9 369.1 380.3
                         median 376.9 ms, min 369.1, max 380.7, peak RSS 34.3 MiB
  erydan build artifact  8848 B
 -O0, result 403932
  compile erydan C       raw ms: 302.7 301.3 302.2 299.3 352.6
                         median 302.2 ms, min 299.3, max 352.6, peak RSS 32.2 MiB
  compile baseline C     raw ms: 299.5 300.5 299.5 300.6 299.8
                         median 299.8 ms, min 299.5, max 300.6, peak RSS 32.2 MiB
  compile unchecked C    raw ms: 300.7 297.5 299.7 298.8 299.1
                         median 299.1 ms, min 297.5, max 300.7, peak RSS 32.1 MiB
  run erydan             raw ms: 1608.3 1608.7 1637.0 1703.2 1659.6 1609.1 1608.3 1607.6 1609.1 1607.9 1623.1
                         median 1609.1 ms, min 1607.6, max 1703.2, peak RSS 1.7 MiB
  artifact               12984 B
  run baseline           raw ms: 2063.2 2158.5 2079.5 2079.1 2066.9 2062.1 2152.7 2062.3 2120.8 2065.1 2063.2
                         median 2066.9 ms, min 2062.1, max 2158.5, peak RSS 1.7 MiB
  artifact               9024 B
  run unchecked          raw ms: 1944.2 1944.1 1958.8 1965.2 1964.8 1950.1 1944.4 1944.7 1944.8 1946.3 1945.5
                         median 1945.5 ms, min 1944.1, max 1965.2, peak RSS 1.7 MiB
  artifact               9024 B
 -O2, result 403932
  compile erydan C       raw ms: 315.9 316.6 315.8 315.2 315.3
                         median 315.8 ms, min 315.2, max 316.6, peak RSS 34.4 MiB
  compile baseline C     raw ms: 316.7 316.5 317.5 315.8 317.1
                         median 316.7 ms, min 315.8, max 317.5, peak RSS 34.7 MiB
  compile unchecked C    raw ms: 317.9 318.3 316.3 316.6 318.4
                         median 317.9 ms, min 316.3, max 318.4, peak RSS 34.7 MiB
  run erydan             raw ms: 364.1 363.7 364.0 363.4 363.7 363.5 363.7 362.8 364.4 415.3 364.2
                         median 363.7 ms, min 362.8, max 415.3, peak RSS 1.7 MiB
  artifact               8984 B
  run baseline           raw ms: 364.1 419.6 364.0 363.7 363.6 363.9 363.1 364.0 363.5 414.5 363.1
                         median 363.9 ms, min 363.1, max 419.6, peak RSS 1.7 MiB
  artifact               8976 B
  run unchecked          raw ms: 363.7 363.4 364.0 363.1 363.8 363.3 363.4 363.7 363.2 363.7 364.2
                         median 363.7 ms, min 363.1, max 364.2, peak RSS 1.7 MiB
  artifact               8976 B

churn: n=3000000 seed=7, source 352 B erydan, 391 B C
  compile, in process    mean 0.038 ms over 200
  validate, in process   mean 0.028 ms over 200
  erydan check           raw ms: 52.1 54.0 52.9 52.5 53.3
                         median 52.9 ms, min 52.1, max 54.0, peak RSS 1.8 MiB
  erydan build --opt 0   raw ms: 360.9 360.8 367.1 363.6 354.7
                         median 360.9 ms, min 354.7, max 367.1, peak RSS 32.2 MiB
  erydan build (O2)      raw ms: 379.9 374.8 369.9 371.1 372.5
                         median 372.5 ms, min 369.9, max 379.9, peak RSS 34.3 MiB
  erydan build artifact  8784 B
 -O0, result 998468507
  compile erydan C       raw ms: 302.8 300.7 300.6 301.9 300.6
                         median 300.7 ms, min 300.6, max 302.8, peak RSS 32.1 MiB
  compile baseline C     raw ms: 300.8 299.6 296.8 298.8 302.8
                         median 299.6 ms, min 296.8, max 302.8, peak RSS 32.3 MiB
  compile unchecked C    raw ms: 298.3 299.3 298.3 298.6 298.2
                         median 298.3 ms, min 298.2, max 299.3, peak RSS 32.2 MiB
  run erydan             raw ms: 437.3 435.0 437.0 430.3 436.2 446.6 436.6 441.1 442.9 431.8 444.0
                         median 437.0 ms, min 430.3, max 446.6, peak RSS 1.8 MiB
  artifact               8952 B
  run baseline           raw ms: 445.6 437.9 436.0 446.0 453.1 443.8 455.6 451.6 439.7 443.5 446.7
                         median 445.6 ms, min 436.0, max 455.6, peak RSS 1.8 MiB
  artifact               8936 B
  run unchecked          raw ms: 442.8 436.8 445.5 489.1 438.0 433.7 439.0 436.0 431.0 440.1 431.5
                         median 438.0 ms, min 431.0, max 489.1, peak RSS 1.8 MiB
  artifact               8936 B
 -O2, result 998468507
  compile erydan C       raw ms: 321.5 317.9 319.6 322.0 319.5
                         median 319.6 ms, min 317.9, max 322.0, peak RSS 35.4 MiB
  compile baseline C     raw ms: 315.2 316.6 315.4 314.9 314.9
                         median 315.2 ms, min 314.9, max 316.6, peak RSS 34.2 MiB
  compile unchecked C    raw ms: 315.6 315.2 315.5 314.5 317.8
                         median 315.5 ms, min 314.5, max 317.8, peak RSS 34.2 MiB
  run erydan             raw ms: 353.1 354.5 349.1 355.9 349.2 363.2 351.9 358.6 353.1 363.0 361.1
                         median 354.5 ms, min 349.1, max 363.2, peak RSS 1.8 MiB
  artifact               9016 B
  run baseline           raw ms: 349.3 358.0 350.6 348.5 351.2 358.6 349.0 348.9 353.4 354.0 349.7
                         median 350.6 ms, min 348.5, max 358.6, peak RSS 1.8 MiB
  artifact               8840 B
  run unchecked          raw ms: 346.5 351.5 346.5 352.3 360.6 351.9 358.6 351.2 347.4 347.5 351.6
                         median 351.5 ms, min 346.5, max 360.6, peak RSS 1.8 MiB
  artifact               8840 B

check, 1 terms
  compile, in process    mean 0.032 ms over 200
  validate, in process   mean 0.026 ms over 200
  erydan check           raw ms: 52.9 51.8 52.1 51.7 52.2 52.0 52.0 51.9 52.4 51.5 52.5
                         median 52.0 ms, min 51.5, max 52.9, peak RSS 1.7 MiB

check, 32 terms
  compile, in process    mean 0.034 ms over 200
  validate, in process   mean 0.028 ms over 200
  erydan check           raw ms: 51.9 52.7 51.7 52.7 52.5 53.0 52.2 52.4 52.2 52.0 52.1
                         median 52.2 ms, min 51.7, max 53.0, peak RSS 1.7 MiB

check, 1024 terms
  compile, in process    mean 0.100 ms over 200
  validate, in process   mean 0.050 ms over 200
  erydan check           raw ms: 52.8 52.3 52.6 52.4 51.9 51.9 52.6 52.2 52.8 52.2 52.7
                         median 52.4 ms, min 51.9, max 52.8, peak RSS 1.8 MiB
[100%] Built target bench
```
