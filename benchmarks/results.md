# Recorded results

## Native Memory and Server Performance (0.15.2)

Host and target: `macOS 26 x86_64`, native execution, Release builds (`-O3` for the runtime of `std::netx` that a server is linked with), one workload at a time. The baseline is unchanged 0.15.1, built in the same way from its commit. C++ is `clang++ -O3`, `-std=c++20` for `bytes_cpp.cpp` and `-std=c++17` for `api_cpp.cpp`. Short local runs; they qualify no release. Rates are decimal, 1 GB/s = 10^9 bytes in a second.

**Buffers.** A loop that takes, writes and releases one `u64` buffer, ns for one turn, best of 5:

| Elements | 0.15.1 | 0.15.2 | | Elements | 0.15.1 | 0.15.2 |
| ---: | ---: | ---: | --- | ---: | ---: | ---: |
| 0 | 78.2 | 61.8 | | 4,096 | 5,312.7 | 281.1 |
| 8 | 69.9 | 56.2 | | 8,190 | 5,303.6 | 1,125.4 |
| 128 | 74.4 | 60.9 | | 16,382 | 5,327.0 | 2,218.6 |
| 129 | 4,141.8 | 29.8 | | 32,766 | 5,736.5 | 4,328.0 |
| 510 | 3,975.0 | 51.2 | | 32,767 | 5,694.0 | 5,826.0 |
| 511 | 5,250.4 | 54.8 | | 65,536 | 5,414.0 | 5,918.0 |
| 1,023 | 5,162.1 | 86.2 | | | | |

32,766 elements are the last that fit in 256 KiB with their header. What is larger takes the same way as before, and its differences are those of the runs, as are those up to 128. Whole program: `mmap` calls 645,002 → 10,008, `munmap` calls 645,001 → 10,007, mappings at once at most 3 → 9, page reclaims 1,094,735 → 24,852, peak RSS 9,288 → 9,640 KiB. The one mapping left at the end is not of the program's buffers in either.

**Servers.** `bench_api`, three rounds in different orders, 0.5 to 0.7 s each, medians. `api.ery` is native with `--host`. All three run the same requests; 0.15.2 and C++ give the same bytes for the 288 requests of `bench_api same`.

| Workload (active/open) | Server | req/s | p50, us | p99, us | CPU, us/req | Peak, KiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `GET /health` 63/63 | 0.15.1 | 128,486 | 480 | 918 | 11.25 | 9,696 |
| | 0.15.2 | 149,287 | 385 | 818 | 9.69 | 9,704 |
| | C++ | 145,843 | 342 | 747 | 9.88 | 9,604 |
| `GET /health` 1/1 | 0.15.1 | 38,836 | 21 | 38 | 22.42 | 9,304 |
| | 0.15.2 | 40,352 | 20 | 37 | 20.42 | 9,368 |
| | C++ | 43,586 | 17 | 39 | 18.69 | 9,288 |
| `GET /health` 1/63 | 0.15.1 | 40,250 | 20 | 32 | 21.64 | 9,356 |
| | 0.15.2 | 40,866 | 19 | 34 | 20.07 | 9,364 |
| | C++ | 43,238 | 17 | 34 | 18.43 | 9,604 |
| `GET /users` JSON(10) | 0.15.1 | 35,858 | 26 | 44 | 25.23 | 9,336 |
| | 0.15.2 | 38,532 | 25 | 45 | 22.93 | 9,344 |
| | C++ | 37,254 | 25 | 45 | 23.18 | 9,548 |

Rounds of one server differ by up to 12 % at 63/63 (124,324–139,119, 147,329–158,983 and 145,451–160,874 req/s) and by up to 24 % with one connection; one JSON round of 0.15.1 had 21,720. So 0.15.2 is faster than 0.15.1 at 63/63, where no round overlaps, and its CPU per request is lower in each workload by the median. Against C++ throughput at 63/63 and JSON(10) is not distinguishable. C++ is ahead with one active connection, and at 63/63 in p50 and p99.

**Bulk byte operations.** `bench_bytes`, 3 alternating rounds in each of 4 runs of each build, in both orders, best of all. The time of one call is what counts; the last column has GB/s of 0.15.2 and C++ where the whole length is read. Lengths up to 65,536 use the same bytes again and stay in the caches. `32 MiB by 1 MiB` walks through memory.

| Case | Op | 0.15.1, ns | 0.15.2, ns | new/old | C++, ns | new/C++ | GB/s |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `len=0` | `count` | 2.69 | 3.10 | 1.15x | 1.71 | 1.81x | – |
| `len=0` | `eq` | 3.42 | 3.42 | 1.00x | 1.47 | 2.33x | – |
| `len=0` | `find` | 3.17 | 3.10 | 0.98x | 1.71 | 1.81x | – |
| `len=0` | `prefix` | 3.54 | 3.18 | 0.90x | 1.71 | 1.86x | – |
| `len=0` | `put` | 3.18 | 3.92 | 1.23x | 2.44 | 1.61x | – |
| `len=15 unalign+3` | `count` | 10.19 | 11.97 | 1.17x | 5.87 | 2.04x | 1.25 / 2.56 |
| `len=15 unalign+3` | `eq` | 3.67 | 3.18 | 0.87x | 7.84 | 0.41x | 4.72 / 1.91 |
| `len=15 unalign+3` | `find` | 7.60 | 7.84 | 1.03x | 4.64 | 1.69x | 1.91 / 3.23 |
| `len=15 unalign+3` | `prefix` | 3.67 | 3.18 | 0.87x | 7.59 | 0.42x | 4.72 / 1.98 |
| `len=15 unalign+3` | `put` | 3.06 | 3.67 | 1.20x | 4.16 | 0.88x | 4.09 / 3.61 |
| `len=16 align+0` | `count` | 4.96 | 4.66 | 0.94x | 5.38 | 0.87x | 3.43 / 2.97 |
| `len=16 align+0` | `eq` | 3.67 | 3.42 | 0.93x | 8.12 | 0.42x | 4.68 / 1.97 |
| `len=16 align+0` | `find` | 3.51 | 4.40 | 1.25x | 4.64 | 0.95x | 3.64 / 3.45 |
| `len=16 align+0` | `prefix` | 3.18 | 3.25 | 1.02x | 7.81 | 0.42x | 4.92 / 2.05 |
| `len=16 align+0` | `put` | 3.18 | 3.10 | 0.97x | 4.06 | 0.76x | 5.16 / 3.94 |
| `len=17 unalign+1` | `count` | 4.89 | 5.50 | 1.12x | 6.12 | 0.90x | 3.09 / 2.78 |
| `len=17 unalign+1` | `eq` | 4.17 | 5.05 | 1.21x | 8.52 | 0.59x | 3.37 / 2.00 |
| `len=17 unalign+1` | `find` | 4.00 | 4.43 | 1.11x | 4.74 | 0.93x | 3.84 / 3.59 |
| `len=17 unalign+1` | `prefix` | 3.83 | 4.33 | 1.13x | 8.11 | 0.53x | 3.93 / 2.10 |
| `len=17 unalign+1` | `put` | 3.25 | 3.53 | 1.09x | 4.37 | 0.81x | 4.82 / 3.89 |
| `len=31 unalign+7` | `count` | 12.35 | 13.85 | 1.12x | 10.04 | 1.38x | 2.24 / 3.09 |
| `len=31 unalign+7` | `eq` | 4.16 | 5.16 | 1.24x | 12.65 | 0.41x | 6.01 / 2.45 |
| `len=31 unalign+7` | `find` | 4.12 | 5.03 | 1.22x | 4.93 | 1.02x | 6.16 / 6.29 |
| `len=31 unalign+7` | `prefix` | 4.21 | 4.24 | 1.01x | 21.16 | 0.20x | 7.31 / 1.47 |
| `len=31 unalign+7` | `put` | 3.35 | 3.44 | 1.03x | 4.46 | 0.77x | 9.01 / 6.95 |
| `len=32 align+0` | `count` | 6.39 | 5.62 | 0.88x | 8.05 | 0.70x | 5.69 / 3.98 |
| `len=32 align+0` | `eq` | 4.38 | 4.89 | 1.12x | 5.13 | 0.95x | 6.54 / 6.24 |
| `len=32 align+0` | `find` | 4.49 | 4.72 | 1.05x | 4.64 | 1.02x | 6.78 / 6.90 |
| `len=32 align+0` | `prefix` | 4.16 | 4.01 | 0.96x | 4.79 | 0.84x | 7.98 / 6.68 |
| `len=32 align+0` | `put` | 3.18 | 3.26 | 1.03x | 4.37 | 0.75x | 9.82 / 7.32 |
| `len=33 unalign+15` | `count` | 6.21 | 6.39 | 1.03x | 8.55 | 0.75x | 5.16 / 3.86 |
| `len=33 unalign+15` | `eq` | 4.16 | 5.14 | 1.24x | 5.45 | 0.94x | 6.42 / 6.06 |
| `len=33 unalign+15` | `find` | 4.40 | 5.74 | 1.30x | 4.64 | 1.24x | 5.75 / 7.11 |
| `len=33 unalign+15` | `prefix` | 4.16 | 4.52 | 1.09x | 5.41 | 0.84x | 7.30 / 6.10 |
| `len=33 unalign+15` | `put` | 3.42 | 3.67 | 1.07x | 4.40 | 0.83x | 8.99 / 7.50 |
| `len=64 align+0` | `count` | 7.09 | 6.61 | 0.93x | 14.38 | 0.46x | 9.68 / 4.45 |
| `len=64 align+0` | `eq` | 5.86 | 6.18 | 1.05x | 6.12 | 1.01x | 10.36 / 10.46 |
| `len=64 align+0` | `find` | 5.62 | 6.54 | 1.16x | 4.66 | 1.40x | 9.79 / 13.73 |
| `len=64 align+0` | `prefix` | 5.21 | 5.62 | 1.08x | 5.68 | 0.99x | 11.39 / 11.27 |
| `len=64 align+0` | `put` | 3.90 | 4.50 | 1.15x | 4.46 | 1.01x | 14.22 / 14.35 |
| `len=65 unalign+1` | `count` | 7.29 | 7.52 | 1.03x | 15.10 | 0.50x | 8.64 / 4.30 |
| `len=65 unalign+1` | `eq` | 5.63 | 6.93 | 1.23x | 14.38 | 0.48x | 9.38 / 4.52 |
| `len=65 unalign+1` | `find` | 5.38 | 6.69 | 1.24x | 5.13 | 1.30x | 9.72 / 12.67 |
| `len=65 unalign+1` | `prefix` | 5.38 | 6.67 | 1.24x | 14.30 | 0.47x | 9.75 / 4.55 |
| `len=65 unalign+1` | `put` | 3.92 | 5.78 | 1.47x | 4.40 | 1.31x | 11.25 / 14.77 |
| `len=4096 early` | `count` | 137.60 | 138.93 | 1.01x | 822.98 | 0.17x | 29.48 / 4.98 |
| `len=4096 early` | `eq` | 3.67 | 2.92 | 0.80x | 4.60 | 0.63x | – |
| `len=4096 early` | `find` | 3.42 | 3.77 | 1.10x | 4.40 | 0.86x | – |
| `len=4096 early` | `prefix` | 3.42 | 3.00 | 0.88x | 4.45 | 0.67x | – |
| `len=4096 early` | `put` | 79.40 | 45.00 | 0.57x | 39.25 | 1.15x | 91.02 / 104.36 |
| `len=4096 miss/eq` | `count` | 135.22 | 138.15 | 1.02x | 824.50 | 0.17x | 29.65 / 4.97 |
| `len=4096 miss/eq` | `eq` | 197.40 | 71.90 | 0.36x | 137.15 | 0.52x | 56.97 / 29.87 |
| `len=4096 miss/eq` | `find` | 142.78 | 64.92 | 0.45x | 35.45 | 1.83x | 63.09 / 115.54 |
| `len=4096 miss/eq` | `prefix` | 140.47 | 68.67 | 0.49x | 138.70 | 0.50x | 59.65 / 29.53 |
| `len=4096 miss/eq` | `put` | 80.80 | 45.65 | 0.56x | 36.80 | 1.24x | 89.73 / 111.30 |
| `len=4096 unalign+13` | `count` | 135.25 | 136.32 | 1.01x | 822.15 | 0.17x | 30.05 / 4.98 |
| `len=4096 unalign+13` | `eq` | 196.78 | 73.58 | 0.37x | 135.53 | 0.54x | 55.67 / 30.22 |
| `len=4096 unalign+13` | `find` | 138.00 | 66.58 | 0.48x | 36.88 | 1.81x | 61.52 / 111.06 |
| `len=4096 unalign+13` | `prefix` | 135.35 | 73.47 | 0.54x | 140.85 | 0.52x | 55.75 / 29.08 |
| `len=4096 unalign+13` | `put` | 106.30 | 71.42 | 0.67x | 38.15 | 1.87x | 57.35 / 107.37 |
| `len=65536 early` | `count` | 1022.00 | 1177.80 | 1.15x | 13164.00 | 0.09x | 55.64 / 4.98 |
| `len=65536 early` | `eq` | 3.60 | 3.00 | 0.83x | 4.60 | 0.65x | – |
| `len=65536 early` | `find` | 3.40 | 3.60 | 1.06x | 4.40 | 0.82x | – |
| `len=65536 early` | `prefix` | 3.40 | 3.00 | 0.88x | 4.40 | 0.68x | – |
| `len=65536 early` | `put` | 1772.20 | 1257.20 | 0.71x | 1175.00 | 1.07x | 52.13 / 55.78 |
| `len=65536 miss/eq` | `count` | 992.80 | 1198.00 | 1.21x | 13258.00 | 0.09x | 54.70 / 4.94 |
| `len=65536 miss/eq` | `eq` | 1996.40 | 2132.00 | 1.07x | 2109.20 | 1.01x | 30.74 / 31.07 |
| `len=65536 miss/eq` | `find` | 1071.00 | 781.60 | 0.73x | 650.80 | 1.20x | 83.85 / 100.70 |
| `len=65536 miss/eq` | `prefix` | 1980.20 | 2141.60 | 1.08x | 2121.00 | 1.01x | 30.60 / 30.90 |
| `len=65536 miss/eq` | `put` | 1758.40 | 1253.40 | 0.71x | 1229.00 | 1.02x | 52.29 / 53.32 |
| `len=65536 unalign+7` | `count` | 1007.80 | 1184.60 | 1.18x | 13250.00 | 0.09x | 55.32 / 4.95 |
| `len=65536 unalign+7` | `eq` | 2073.20 | 2178.40 | 1.05x | 2151.80 | 1.01x | 30.08 / 30.46 |
| `len=65536 unalign+7` | `find` | 1079.00 | 799.00 | 0.74x | 649.60 | 1.23x | 82.02 / 100.89 |
| `len=65536 unalign+7` | `prefix` | 1963.20 | 2176.40 | 1.11x | 2101.40 | 1.04x | 30.11 / 31.19 |
| `len=65536 unalign+7` | `put` | 2090.80 | 1426.60 | 0.68x | 1427.40 | 1.00x | 45.94 / 45.91 |
| `32 MiB by 1 MiB` | `count` | 48718.75 | 50187.50 | 1.03x | 233468.75 | 0.21x | 20.89 / 4.49 |
| `32 MiB by 1 MiB` | `eq` | 91593.75 | 96843.75 | 1.06x | 100093.75 | 0.97x | 10.83 / 10.48 |
| `32 MiB by 1 MiB` | `find` | 52343.75 | 50843.75 | 0.97x | 48218.75 | 1.05x | 20.62 / 21.75 |
| `32 MiB by 1 MiB` | `prefix` | 92562.50 | 98875.00 | 1.07x | 101125.00 | 0.98x | 10.61 / 10.37 |
| `32 MiB by 1 MiB` | `put` | 214250.00 | 200937.50 | 0.94x | 195125.00 | 1.03x | 5.22 / 5.37 |

Slower than 0.15.1: `eq` and `prefix` at 65,536 bytes by 5 to 11 % and through memory by about 6 %, as SSE2 took the place of AVX2; `find`, `eq` and `prefix` from 17 to 65 bytes by up to 30 %, about 1 ns; `put` of 65 bytes by 2 ns. `count` has the same bytes of code as before and still differs by about 20 % at 65,536, so differences of that size can come from where the code lies. Alone in a loop of their own, `put` old and new differ by less than 0.5 ns up to 65 bytes. Peak RSS of `bench_bytes` is 101,892 KiB, of which its buffers are 98,304.

## Native Performance Engine (0.15.1)

Host and target: `macOS 26 x86_64`, incremental Release build, single workload at a time, no overlapping builds/tests. Reference compilers: system `cc` (`-std=c17 -O0`/`-O2`) and `clang++` (`-std=c++20 -O0`/`-O3` for handwritten C++ kernels and `bytes_cpp.cpp`; `-std=c++17 -O3` for `benchmarks/api_cpp.cpp`). Local profile; qualifies no release.

**Verified SSE2/AVX2 bulk byte operations (`benchmarks/bench_bytes.c` vs `benchmarks/bytes_cpp.cpp`, 7 alternating rounds after warmup, peak RSS 3,536 KiB):**

SSE2 first-16-byte fast path for `find`, `eq` and `prefix`, branchless scalar tail for `count`, runtime-checked AVX2 dispatch (`CPUID` `OSXSAVE`+`AVX`, `XGETBV` XMM+YMM, `CPUID` `AVX2`) for remaining lengths of 8192 bytes or more.

| Op | Compile, ms | Witness, ms | Spills | Text, B |
| --- | ---: | ---: | ---: | ---: |
| `find` | 4.683 | 0.325 | 3 | 5,279 |
| `count` | 1.064 | 0.152 | 3 | 5,279 |
| `equals` | 0.755 | 0.151 | 3 | 5,295 |
| `prefix` | 0.733 | 0.147 | 3 | 5,295 |
| `put` | 0.736 | 0.148 | 3 | 5,311 |

| Case | Op | Erydan, ns | C++ `-O3`, ns | Erydan GB/s | C++ GB/s | Erydan/C++ |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| `len=0` | `find` / `count` / `eq` / `prefix` / `put` | 3.10 / 2.60 / 3.02 / 2.83 / 3.48 | 1.75 / 1.75 / 1.75 / 1.75 / 2.00 | 0.00 | 0.00 | 1.48x–1.76x |
| `len=15 unalign+3` | `find` | 7.79 | 4.56 | 1.93 | 3.29 | 1.71x |
| `len=15 unalign+3` | `count` | 10.29 | 5.76 | 1.46 | 2.60 | 1.78x |
| `len=15 unalign+3` | `eq` | 3.27 | 8.07 | 4.58 | 1.86 | 0.41x |
| `len=15 unalign+3` | `prefix` | 3.51 | 7.93 | 4.27 | 1.89 | 0.44x |
| `len=15 unalign+3` | `put` | 3.02 | 4.28 | 4.96 | 3.51 | 0.71x |
| `len=16 align+0` | `find` / `count` / `eq` / `prefix` / `put` | 3.76 / 4.76 / 3.26 / 3.26 / 3.26 | 4.51 / 5.51 / 8.20 / 8.19 / 4.39 | 3.36–4.91 | 1.95–3.64 | 0.40x–0.86x |
| `len=17 unalign+1` | `find` / `count` / `eq` / `prefix` / `put` | 4.01 / 5.01 / 3.76 / 3.75 / 3.26 | 4.52 / 6.26 / 8.32 / 8.43 / 4.27 | 3.39–5.21 | 2.02–3.98 | 0.45x–0.89x |
| `len=31 unalign+7` | `find` / `count` / `eq` / `prefix` / `put` | 3.91 / 11.94 / 3.67 / 3.67 / 3.18 | 4.45 / 9.54 / 12.26 / 26.16 / 4.41 | 2.60–9.75 | 1.19–7.04 | 0.14x–1.25x |
| `len=32 align+0` | `find` / `count` / `eq` / `prefix` / `put` | 3.92 / 5.38 / 4.16 / 3.91 / 3.18 | 4.45 / 8.26 / 4.88 / 4.92 / 4.16 | 5.95–10.06 | 3.88–7.70 | 0.65x–0.88x |
| `len=33 unalign+15` | `find` / `count` / `eq` / `prefix` / `put` | 4.16 / 6.09 / 4.16 / 3.91 / 3.44 | 4.41 / 8.57 / 5.38 / 5.41 / 4.52 | 5.42–9.61 | 3.85–7.49 | 0.71x–0.94x |
| `len=64 align+0` | `find` / `count` / `eq` / `prefix` / `put` | 5.62 / 6.84 / 5.62 / 4.89 / 3.92 | 4.41 / 14.38 / 5.87 / 5.87 / 4.41 | 9.35–16.31 | 4.45–14.53 | 0.48x–1.27x |
| `len=65 unalign+1` | `find` / `count` / `eq` / `prefix` / `put` | 5.14 / 6.60 / 5.62 / 4.89 / 4.16 | 4.94 / 14.93 / 13.96 / 14.32 / 4.55 | 9.85–15.64 | 4.36–14.27 | 0.34x–1.04x |
| `len=4096 early` | `find` / `eq` / `prefix` | 3.17 / 2.95 / 3.20 | 4.17 / 4.17 / 4.40 | 1,280–1,388 | 931–981 | 0.71x–0.76x |
| `len=4096 miss/eq` | `find` / `count` / `eq` / `prefix` / `put` | 133.78 / 136.22 / 198.75 / 136.28 / 79.12 | 36.17 / 826.95 / 136.38 / 138.45 / 37.70 | 20.61–51.77 | 4.95–113.23 | 0.16x–3.70x |
| `len=4096 unalign+13` | `find` / `count` / `eq` / `prefix` / `put` | 134.22 / 135.88 / 195.85 / 135.18 / 108.08 | 36.25 / 820.85 / 136.43 / 136.97 / 39.42 | 20.91–37.90 | 4.99–112.99 | 0.17x–3.70x |
| `len=65536 early` | `find` / `eq` / `prefix` | 3.20 / 3.00 / 3.20 | 4.20 / 4.20 / 4.60 | 20,480–21,845 | 14,247–15,604 | 0.70x–0.76x |
| `len=65536 early` | `count` / `put` | 1,037.60 / 1,784.20 | 13,181.60 / 1,306.40 | 63.16 / 36.73 | 4.97 / 50.17 | 0.08x / 1.37x |
| `len=65536 miss/eq` | `find` | 1,139.40 | 746.20 | 57.52 | 87.83 | 1.53x |
| `len=65536 miss/eq` | `count` | 1,030.00 | 13,171.20 | 63.63 | 4.98 | 0.08x |
| `len=65536 miss/eq` | `eq` | 1,964.80 | 2,115.40 | 33.36 | 30.98 | 0.93x |
| `len=65536 miss/eq` | `prefix` | 1,957.80 | 2,156.80 | 33.47 | 30.39 | 0.91x |
| `len=65536 miss/eq` | `put` | 1,824.60 | 1,308.00 | 35.92 | 50.10 | 1.39x |
| `len=65536 unalign+7` | `find` / `count` / `eq` / `prefix` / `put` | 1,128.00 / 1,056.40 / 1,963.20 / 1,980.80 / 2,143.00 | 730.00 / 13,247.40 / 2,138.20 / 2,129.00 / 1,509.40 | 30.58–62.04 | 4.95–89.78 | 0.08x–1.55x |

**Native kernels (`benchmarks/bench_native`, 5 alternating rounds after warmup, peak RSS 7,776 KiB):**

| Kernel | Native, ms | `cc -O2` C17, ms | `clang++ -O3` C++20, ms | Native/C++ | Text, B | Compile, ms | Witness, ms | Spills |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `mix` | 71.42 | 66.14 | 66.43 | 1.08x | 527 | 0.14 | 0.03 | 0/11 |
| `gcd` | 72.84 | 66.74 | 66.49 | 1.10x | 463 | 0.25 | 0.06 | 0/13 |
| `primes` | 106.11 | 143.12 | 140.50 | 0.76x | 543 | 0.28 | 0.04 | 0/13 |
| `collatz` | 35.01 | 39.02 | 38.52 | 0.91x | 399 | 0.28 | 0.02 | 0/9 |
| `scan` | 24.89 | 23.92 | 24.13 | 1.03x | 1,236 | 0.48 | 0.04 | 0/19 |
| `bytes` | 18.45 | 17.93 | 17.78 | 1.04x | 1,332 | 0.33 | 0.07 | 0/25 |
| `stencil` | 16.21 | 17.95 | 17.56 | 0.92x | 607 | 0.20 | 0.04 | 0/16 |
| `lend` | 6.21 | 5.16 | 5.21 | 1.19x | 863 | 0.27 | 0.06 | 0/32 |
| `split` | 4.45 | 4.38 | 4.36 | 1.02x | 847 | 0.66 | 0.04 | 0/34 |
| `churn` | 9.41 | 39.37 | 39.48 | 0.24x | 1,204 | 0.39 | 0.03 | 0/13 |
| `relay` | 10.33 | 37.47 | 37.64 | 0.27x | 1,508 | 0.54 | 0.04 | 3/29 |
| `parcel` | 8.28 | 19.38 | 19.23 | 0.43x | 1,988 | 0.73 | 0.05 | 14/65 |

Allocation microbenchmark (ns each): loop alone 0.3; region and buffer 0/8/128/129/65536 elements 29.8 / 18.1 / 24.6 / 4,500.3 / 4,660.6; owned buffer 20.1 / 14.6 / 20.2 / 4,539.3 / 4,676.0.

Correction in 0.15.2: the rates above were headed GiB/s and are GB/s. The build directory that such servers took `libery_netx.a` from was found to be configured as Debug, so the numbers of `api.ery` below are probably those of a runtime without optimization, next to C++ with `-O3`. And `api_cpp.cpp` then left out checks that `api.ery` makes. The section above has both corrected.

**`examples/backend/api.ery` (`--host` native + `libery_netx.a`) vs `benchmarks/api_cpp.cpp` (`clang++ -std=c++17 -O3`), `benchmarks/bench_api.c` (1.5 s measured after 0.20–0.25 s warmup):**

Note: `api.ery` passes the full `verify` suite (IPv6, IPv4 dual-stack, keep-alive, 1-byte incremental, JSON, `400`/`404`/`405`/`409`/`415`/`422`, 200 concurrent sockets, graceful `SIGTERM`). `api_cpp.cpp` failed `verify` on duplicate-email `409 Conflict` (returned `201 Created`). Binary sizes: `api.ery` object 132,200 B / executable 165 KiB; `api_cpp` executable 35 KiB.

| Workload | Server | req/s | p50, us | p99, us | CPU, us/req | Peak, KiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| IPv4 `GET /health` 1/1 | `api.ery` (`--host` native) | 42,303 | 19.0 | 35.0 | 14.64 | 9,284 |
| IPv4 `GET /health` 1/1 | `api_cpp` (`-O3`) | 47,379 | 16.0 | 37.0 | 11.50 | 9,268 |
| IPv4 `GET /health` 63/63 | `api.ery` (`--host` native) | 139,779 | 442.0 | 862.0 | 8.62 | 9,676 |
| IPv4 `GET /health` 63/63 | `api_cpp` (`-O3`) | 173,736 | 289.0 | 632.0 | 6.93 | 9,580 |
| IPv4 `GET /health` JSON(10) | `api.ery` (`--host` native) | 36,149 | 27.0 | 51.0 | 18.52 | 9,316 |
| IPv4 `GET /health` JSON(10) | `api_cpp` (`-O3`) | 42,739 | 22.0 | 44.0 | 14.49 | 9,540 |

## Backend Development Core (0.14.0)

Host and target: macOS 26 x86_64, native execution, Release build with Clang (`-std=c17 -O2` for emitted C, `-std=c++17 -O2` for `benchmarks/api_cpp.cpp`). Isolated runs with `ulimit -n 2048` where `conns > 250`, no competing build/test workload. Local profile; qualifies no release.

**Legacy `examples/system/server.ery` (regression check vs 0.13.0):**

| Connections (active/total) | Server | req/s | p50, us | p99, us | CPU, us/req | Peak, KiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 63/63 | `server.ery` (`--host` native) | 170,452 | 343.0 | 699.0 | 6.75 | 2,012 |
| 63/63 | `server.ery` (`--backend c`) | 178,042 | 295.0 | 629.0 | 6.46 | 2,028 |
| 8/63 | `server.ery` (`--host` native) | 157,897 | 53.0 | 75.0 | 7.26 | 1,764 |
| 8/63 | `server.ery` (`--backend c`) | 167,339 | 40.0 | 71.0 | 6.81 | 1,772 |

**`examples/backend/api.ery` vs equivalent C++17 (`benchmarks/api_cpp.cpp`), `benchmarks/bench_api.c` (2.0 s measured after 0.25 s warmup):**

| Workload | Server | req/s | p50, us | p99, us | CPU, us/req | Peak, KiB |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| IPv4 `GET /health` 1/1 | `api.ery` | 50,740 | 15.0 | 28.0 | 10.51 | 9,272 |
| IPv4 `GET /health` 1/1 | `api_cpp` | 47,258 | 17.0 | 37.0 | 10.89 | 9,320 |
| IPv4 `GET /health` 63/63 | `api.ery` | 179,028 | 258.0 | 385.0 | 6.44 | 9,688 |
| IPv4 `GET /health` 63/63 | `api_cpp` | 174,230 | 282.0 | 574.0 | 6.61 | 9,584 |
| IPv4 `GET /health` 1/256 | `api.ery` | 51,582 | 15.0 | 24.0 | 10.55 | 9,436 |
| IPv4 `GET /health` 1/256 | `api_cpp` | 47,022 | 17.0 | 33.0 | 11.05 | 10,896 |
| IPv4 `GET /health` 64/256 | `api.ery` | 180,156 | 255.0 | 391.0 | 6.41 | 9,656 |
| IPv4 `GET /health` 64/256 | `api_cpp` | 173,968 | 276.0 | 602.0 | 6.63 | 10,896 |
| IPv4 `GET /health` 256/256 | `api.ery` | 179,626 | 1,086.0 | 1,710.0 | 6.43 | 10,328 |
| IPv4 `GET /health` 256/256 | `api_cpp` | 178,156 | 1,237.0 | 1,729.0 | 6.48 | 10,896 |
| IPv4 `GET /health` 1/500 | `api.ery` | 51,152 | 15.0 | 24.0 | 10.62 | 9,472 |
| IPv4 `GET /health` 1/500 | `api_cpp` | 47,830 | 17.0 | 28.0 | 11.02 | 9,836 |
| IPv6 `::1` `GET /health` 63/63 | `api.ery` | 149,080 | 320.0 | 577.0 | 7.73 | 9,648 |
| IPv6 `::1` `GET /health` 63/63 | `api_cpp` | 147,126 | 328.0 | 722.0 | 7.83 | 9,584 |
| HTTPS TLS 1.2 `GET /health` 1/1 | `api.ery` | 35,240 | 27.0 | 63.0 | 14.82 | 11,960 |
| HTTPS TLS 1.2 `GET /health` 1/1 | `api_cpp` | 32,971 | 28.0 | 68.0 | 15.73 | 12,380 |
| `GET /users` JSON(10) (before reuse) | `api.ery` | 38,311 | 23.0 | 60.0 | 14.60 | 9,620 |
| `GET /users` JSON(10) (reusable buffer) | `api.ery` | 45,336 | 21.0 | 42.0 | 12.68 | 9,292 |
| `GET /users` JSON(10) | `api_cpp` | 43,564 | 22.0 | 42.0 | 13.55 | 9,548 |

Both `api.ery` and `api_cpp` link `Security.framework` and `CoreFoundation.framework`, accounting for ~7 MiB of shared framework RSS compared with `server_c` (~2 MiB). Reusing one pre-allocated 8 KiB JSON response buffer in `api.ery` eliminated one `calloc`/`free` per `GET /users` request (+18.3% throughput, -30% p99, -13% CPU/req).

## Darwin Native Core

Host and target: Ubuntu 24 x86_64, native execution. Release build with GCC, C at `-O2` with GCC, one processor pinned for the kernels, a shared machine without reservation. Its speed changed by up to a fifth between runs, so only rows of one run are compared. This is a local profile and qualifies no release. Nothing of this version was measured on macOS.

**Kernels** as functions in one process, by `bench_native` with 7 rounds, medians in ms. Handwritten C has the same checks.

| Kernel | Native | Emitted C | Handwritten C | Native against the last |
| --- | --- | --- | --- | --- |
| mix | 75.20 | 65.08 | 65.29 | 1.15 |
| gcd | 43.63 | 46.63 | 47.13 | 0.93 |
| primes | 60.66 | 90.70 | 90.49 | 0.67 |
| collatz | 32.12 | 25.77 | 25.69 | 1.25 |
| scan | 26.18 | 25.88 | 25.76 | 1.02 |
| bytes | 20.77 | 10.62 | 15.69 | 1.32 |
| stencil | 17.27 | 13.85 | 13.71 | 1.26 |
| lend | 4.46 | 4.42 | 4.38 | 1.02 |
| split | 2.94 | 3.29 | 3.01 | 0.98 |
| churn | 7.92 | 12.21 | 11.22 | 0.71 |
| relay | 8.89 | 12.26 | 10.31 | 0.86 |
| parcel | 7.20 | 7.03 | 4.84 | 1.49 |

`bytes`, `parcel`, `stencil` and `collatz` are behind. In `bytes` the C compiler takes several bytes at once, which native code does not do.

Against version 0.12.0 on the same host, medians in ms of an earlier run without calls of short functions, which none of these kernels has: mix 32.12 to 30.13, gcd 37.15 to 33.50, primes 26.43 to 17.54, collatz 20.87 to 20.65, stencil 17.50 to 17.30, lend 4.92 to 4.25, split 3.51 to 2.93, parcel 6.94 to 6.83, scan, bytes and relay within 1.5%, and churn 8.40 to 9.68 with equal minimums, 7.76 and 7.65, which is taken for noise.

**Short functions.** `tooling/erydan/digest.ery` with 200 MB of zeros, one run each, processor time of the user in s: 6.38 with every call, 2.79 without the calls of short functions, 1.94 with their constants folded and shifts for products. The same program by the C backend took 1.76 in elapsed time in another run.

**A server**, `bench_http` with 3 rounds of 2 s and 63 connections that ask at once:

| Server | Requests in a second | p50, us | p99, us | CPU for one, us | Peak, KiB |
| --- | --- | --- | --- | --- | --- |
| server.ery, before short functions | 94,785 | 659.5 | 856.1 | 10.546 | 332 |
| server.ery | 109,469 | 565.2 | 958.5 | 9.129 | 340 |
| in C | 95,425 | 667.6 | 1,130.5 | 10.474 | 2,012 |

Three rounds are few. The p99 of the new one is above that of the old one and below that of C, and the slowest of a thousand is the shortest of the three.

**Streams**, `bench_streams` with 3 rounds and 256 MiB, medians in ms, native, C backend and C: copy.ery 44.2, 45.0 and 44.0, count.ery 125.7, 123.2 and 116.5. Their native builds took 3.2 and 3.3 ms without a linker's description of a system library to read, against 51.7 and 67.2 by the C backend.

**The compiler.** 95,881 lines in 127 modules, medians of 5, two runs of each build in turn: machine code in 208.3 and 208.6 ms before short functions, and 289.8 and 186.1 with them, which says no more than that the machine changed its speed. The peak of memory rose from 79 to 109 MiB for the two expanded programs. The worst program found, with 293,440 calls of a function of 12 instructions near the limits of a program, takes 0.73 s and 173 MiB against 0.32 s and 85 MiB, and its file is 3.7 MB against 3.3.

## Native Platform Core

Host and target: macOS 26 x86_64, native execution. Release build of Erydan with Clang, one machine, one session, no other load. The C backend and the handwritten C use `-O2`. The machine was not reserved and no processor was pinned. This is a local profile and qualifies no release.

**Builds** by the driver, median of 11, from the start of the command to the published file. The time of the native ones is nearly all that of the system linker, which includes reading its description of libSystem. The peak is that of the largest process.

| Program | Native, ms | C, ms | Native, KiB | C, KiB | Native file, bytes | C file, bytes |
| --- | --- | --- | --- | --- | --- | --- |
| primes.ery | 412 | 629 | 32,460 | 33,196 | 8,480 | 8,552 |
| copy.ery | 400 | 624 | 32,456 | 34,940 | 8,656 | 9,056 |
| server.ery | 421 | 1,212 | 32,540 | 61,184 | 37,928 | 40,864 |
| 9,597 lines in 15 modules | 435 | 2,735 | 33,128 | 147,452 | 340,256 | 8,440 |

The C compiler removes most of the last program. In process, without files and the linker, it takes 4.1 ms to compile and 15.0 ms to make and check its native code, 6.4 of them in the witness.

**Runs**, median of 31. Starting and ending any process takes about 50 ms on this host, C included, so only differences between rows mean something. The input has 47,644,320 bytes. The peak was 1,696 to 1,800 KiB for all.

| Program | Native, ms | C backend, ms |
| --- | --- | --- |
| hello.ery | 50 and 53 | 53 and 52 |
| copy.ery | 58 and 58 | 58 and 58 |
| count.ery | 101 and 104 | 81 and 85 |
| Collatz lengths below 200,000 | 97 | 104 |

The interpreter takes 66 ms for Collatz lengths below 3,000, where native code takes 53, start included.

**Kernels** as functions in one process, by `bench_native` with 7 rounds, medians in ms. The buffers of the last three come from the runtime's own routines, but its mappings from functions of the benchmark, so the adapters for macOS are not in these numbers.

| Kernel | Native | Emitted C | Handwritten C |
| --- | --- | --- | --- |
| mix | 73.9 | 64.4 | 63.9 |
| gcd | 83.3 | 65.7 | 64.5 |
| primes | 216.5 | 137.2 | 138.2 |
| collatz | 35.3 | 38.9 | 39.8 |
| scan | 25.1 | 24.9 | 24.8 |
| bytes | 20.5 | 20.5 | 22.5 |
| stencil | 16.7 | 18.2 | 18.3 |
| lend | 7.5 | 5.2 | 5.3 |
| split | 5.4 | 4.3 | 4.4 |
| churn | 9.5 | 40.6 | 40.0 |
| relay | 10.8 | 39.2 | 38.2 |
| parcel | 8.9 | 21.6 | 20.0 |

**The server**, server.ery answering `/health` on loopback, as fast as the client asks. The client has a thread for each connection, shares the machine and is not in the repository. Three rounds of 1.5 s in turns, the range of the three. CPU is that of the server.

| Connections | Build | requests/s | p50, us | p99, us | CPU for each, us | Peak, KiB |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | native | 34,333 to 45,232 | 21 to 25 | 39 to 69 | 12.2 to 15.6 | 1,716 |
| | C backend | 40,631 to 44,552 | 22 to 23 | 43 to 54 | 11.7 to 13.0 | 1,744 |
| 8 | native | 146,111 to 155,455 | 41 to 54 | 79 to 114 | 6.6 to 7.0 | 1,744 |
| | C backend | 148,732 to 162,640 | 56 to 59 | 73 to 114 | 6.4 to 6.9 | 1,764 |
| 63 | native | 171,190 to 173,649 | 360 to 364 | 404 to 466 | 6.0 | 1,992 |
| | C backend | 177,998 to 180,493 | 348 to 349 | 409 to 438 | 5.7 to 5.8 | 1,984 |

With one connection and with eight the ranges overlap. With 63 the native server answers 4% fewer. Many idle connections beside a few active ones, a fixed rate, slow readers and long runs were not measured. Native code asks `poll` there and emitted C a queue, and by the next section that costs more with many idle ones.

## Waiting on macOS in generated C

Host and target: macOS 26 x86_64. The C backend at `-O2`, Clang, one machine, one session. The server is examples/system/server.ery with 63 places, built by the driver of `34616f9` and by the same with the change. The client has a thread for each active connection, asks for `/health` as fast as it is answered, and shares machine and loopback with the server. The builds took turns in alternating order, and the old one ran twice in each round as a control. Medians, with the smallest and largest of the rounds. Delays are in microseconds, and CPU is that of the server for one request, its start included, read from a clock with steps of 10 ms.

| Active, idle connections, rounds | Build | requests/s | p50 | p99 | CPU, us |
| --- | --- | --- | --- | --- | --- |
| 63, 0, 9 | old | 183,607 (175,816 to 185,305) | 340 | 420 (379 to 581) | 5.84 |
| | old again | 183,716 (167,215 to 184,736) | 340 | 401 (380 to 675) | 5.84 |
| | new | 183,003 (164,970 to 183,988) | 342 | 399 (364 to 608) | 5.84 |
| 8, 55, 5 | old | 105,657 (101,531 to 107,709) | 62 | 124 (122 to 134) | 11.76 |
| | old again | 104,319 (97,143 to 105,412) | 63 | 125 (124 to 153) | 11.76 |
| | new | 170,831 (167,812 to 172,586) | 37 | 64 (61 to 70) | 7.84 |
| 1, 62, 5 | old | 35,888 (34,962 to 36,536) | 26 | 60 (55 to 66) | 37.04 |
| | old again | 35,365 (34,881 to 36,593) | 26 | 59 (44 to 64) | 37.04 |
| | new | 45,305 (43,529 to 45,551) | 21 | 46 (42 to 52) | 22.22 |
| 1, 0, 5 | old | 43,664 (42,719 to 43,722) | 22 | 46 (45 to 48) | 19.80 |
| | old again | 43,206 (42,970 to 43,391) | 22 | 45 (43 to 47) | 19.80 |
| | new | 43,101 (42,551 to 43,569) | 23 | 45 (31 to 49) | 19.80 |

A `poll` of 63 sockets of which one is ready takes 16.5 microseconds there, and the same question to a queue 0.6.

An earlier form that always asked the queue gave 191,263 requests with all 63 active, 3% more, with a p99 of 629 (615 to 645) beside 362 and 381 for `poll`. It was rejected for that. With 32 active and 31 idle it was 311 beside 224.

The client was one written for this comparison and is not in the repository. No fixed rate was offered, and rounds took about a second. This is a local profile and qualifies no release.

## Native Performance Core

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release builds with GCC, one machine, one session, the versions taking turns. The host is slower than that of the section below, so compare within this one only. See [how to reproduce](README.md#a-server). The C is `http_c.c` at `-O2`.

Instructions outside the system for one request of `/health` over one connection, 2,000 requests with the start of the server in them, counted by an instruction-level simulator:

| Made by | instructions |
| --- | --- |
| native, 0.10.0 | 7,436 |
| native, 0.11.0 | 4,948 |
| C backend, GCC | 2,717 |
| C by hand, GCC | 2,173 |
| C by hand, Clang | 2,158 |

Of the 2,480 that are gone, 1,500 are bytes of answers and calls that gave a constant, which any program gains that uses `http::respond` or names constants by functions. The other 980 are examples/system/server.ery itself, which no longer searches all its places in each turn. The largest part left, 640, is the routine for a wait, which looks at all 64 sockets.

`bench_http`, medians over loopback. The server has one processor. Delays are in microseconds, and CPU is that of the server for one request, the system's part included.

| Load, rounds of 2 seconds | Made by | requests/s | p50 | p99 | p99.9 | CPU, us | peak, KiB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 63 connections, at once, 15 | native, 0.10.0 | 80,883 | 766 | 1,188 | 1,507 | 12.36 | 340 |
| | native, 0.11.0 | 82,851 | 741 | 1,311 | 1,589 | 12.06 | 336 |
| | C by hand, GCC | 85,856 | 725 | 1,327 | 1,491 | 11.64 | 2,012 |
| 16 connections, at once, 15 | native, 0.10.0 | 86,164 | 170 | 369 | 391 | 11.60 | 128 |
| | native, 0.11.0 | 96,074 | 160 | 342 | 371 | 10.42 | 124 |
| | C by hand, GCC | 108,870 | 135 | 297 | 332 | 9.20 | 1,804 |
| 63 connections, at once, 5 | native, 0.10.0 | 76,236 | 819 | 905 | 1,638 | 13.11 | 340 |
| | native, 0.11.0 | 79,981 | 762 | 1,425 | 1,638 | 12.50 | 336 |
| | C backend, GCC | 79,585 | 750 | 1,466 | 1,565 | 12.56 | 1,712 |
| | C by hand, GCC | 84,296 | 733 | 1,303 | 1,516 | 11.86 | 2,008 |
| | C by hand, Clang | 86,468 | 717 | 1,425 | 1,499 | 11.56 | 2,024 |
| 16 connections, at once, 5 | native, 0.10.0 | 96,559 | 153 | 322 | 363 | 10.37 | 128 |
| | native, 0.11.0 | 94,778 | 140 | 311 | 350 | 10.56 | 124 |
| | C backend, GCC | 93,360 | 144 | 309 | 332 | 10.73 | 1,524 |
| | C by hand, GCC | 85,795 | 167 | 352 | 377 | 11.65 | 1,804 |
| | C by hand, Clang | 88,942 | 164 | 348 | 420 | 11.24 | 1,800 |
| 63 connections, 40,000 a second, 5 | native, 0.10.0 | 40,000 | 21.6 | 54.0 | 877 | 14.33 | 340 |
| | native, 0.11.0 | 40,000 | 21.0 | 52.2 | 860 | 14.01 | 336 |
| | C backend, GCC | 40,000 | 20.9 | 53.0 | 893 | 13.41 | 1,712 |
| | C by hand, GCC | 40,000 | 20.7 | 53.5 | 938 | 13.37 | 2,012 |
| | C by hand, Clang | 40,000 | 20.9 | 52.0 | 926 | 13.21 | 2,012 |

The system does most of the work, so a third fewer instructions are 2 and 5% more requests with 63 connections in two runs. In a third, two files with the same machine code differed by 5%, so this gain is not shown to be more than noise. With 16 the runs contradict each other: in the longer one the new version is 12% ahead of the old and 12% behind C, in the shorter one 2% behind the old and 10% ahead of C. Nothing can be said of that load but that all are close. With 63 connections native code is 3 to 5% behind C by hand from GCC in each run, and 8% behind that from Clang. The p99 of 0.11.0 with 63 connections at once is above that of 0.10.0 in both runs. In the third run it was 1,212 and 934 for the same machine code, so it varies by much, and whether it is worse is open. The p99.9 are within what varies between runs. No server grew in memory.

Time of a build, medians, the ways taking turns:

| Program | 0.10.0 | 0.11.0 | 0.11.0, `--no-linker` |
| --- | --- | --- | --- |
| examples/primes.ery, ms | 3.59 | 3.79 | 1.62 |
| examples/system/server.ery, ms | 8.17 | 8.09 | 5.28 |
| 95,881 lines in 127 modules, ms | 227 | 231 | 214 |
| peak for the last, KiB | 60,660 | 61,212 | 61,208 |

| File of the server | bytes |
| --- | --- |
| native, 0.10.0 | 37,728 |
| native, 0.11.0 | 36,528 |
| native, 0.11.0, `--no-linker`, without symbols | 32,768 |
| C backend, GCC | 38,376 |
| C by hand, GCC | 21,376 |
| C by hand, Clang | 21,520 |

`bench_scale` with `native`: the stages up to the object take 12 ms for 9,597 lines and 133 ms for 95,881, of which the witness has 52 and all that finds facts, orders and lives 39. That is why code is still made by one thread: see HANDOFF.md.

## Native Interop and Network Core

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release build with GCC, one machine, one session. See [how to reproduce](README.md#a-server). The C is `http_c.c` at `-O2`.

`bench_http`, medians of 5 rounds of 2 seconds, over loopback. The server has one processor. Delays are in microseconds, and CPU is that of the server for one request, the system's part included.

| Load | Made by | requests/s | p50 | p99 | p99.9 | CPU, us | peak, KiB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 63 connections, at once | native | 93,674 | 660 | 1,311 | 1,344 | 10.67 | 336 |
| | C backend, GCC | 98,324 | 631 | 1,253 | 1,278 | 10.17 | 1,712 |
| | C by hand, GCC | 100,217 | 619 | 1,229 | 1,262 | 9.98 | 2,012 |
| | C by hand, Clang | 99,380 | 623 | 1,237 | 1,262 | 10.06 | 2,016 |
| 16 connections, at once | native | 105,708 | 135 | 287 | 307 | 9.46 | 128 |
| | C backend, GCC | 109,681 | 135 | 289 | 303 | 9.12 | 1,520 |
| | C by hand, GCC | 104,812 | 142 | 297 | 317 | 9.54 | 1,800 |
| | C by hand, Clang | 114,858 | 129 | 272 | 283 | 8.70 | 1,800 |
| 63 connections, 40,000 a second | native | 40,000 | 20.5 | 42.0 | 528 | 14.15 | 340 |
| | C backend, GCC | 40,000 | 20.0 | 44.0 | 754 | 13.10 | 1,712 |
| | C by hand, GCC | 40,000 | 19.8 | 42.5 | 324 | 12.74 | 2,012 |
| | C by hand, Clang | 40,000 | 19.8 | 41.2 | 528 | 12.83 | 2,016 |

Rates of one server differ by some 7% between sessions, and p99.9 at 40,000 a second by more than the servers do. With 63 connections native code is behind C by hand by 6 to 7% in each, which is its own part of the work. Counted with one connection, a request takes 7,400 instructions outside the system in native code, 3,500 through the C backend and 2,100 in C by hand. Copying an answer costs 11 for each byte, its checks included, and is the largest part with 17%. The next is a search for the highest place in use, which is over at once when all are. No other passes 9%. The system does the rest of the work. No server grew in memory during a round.

| Made by | file, bytes | stripped |
| --- | --- | --- |
| native | 37,728 | 34,160 |
| C backend, GCC | 38,344 | 34,952 |
| C by hand, GCC | 21,336 | 18,568 |
| C by hand, Clang | 21,472 | 18,768 |

The native file is static and needs nothing. The others need the C library, which is not in the size.

One round of 300 seconds with 63 connections at once: the native server gave 30.0 million answers, all of them right, 100,092 a second and 90,090 in its slowest second, with a p99.9 of 1.3 ms and a longest delay of 6.7 ms. Its resident memory was 336 KiB at the start and at the end.

## Files and Process Core

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release build with GCC, one machine, one session. Compare within a program only. See [how to reproduce](README.md#programs-with-arguments-and-files).

`bench_files`, medians of 25 rounds. `filecat` and `filecopy` take a file of 1 MiB, and `load` reads it 1,024 times.

| Program | Made by | build, ms | file, bytes | run, ms | peak, KiB |
| --- | --- | --- | --- | --- | --- |
| `args` | native | 3.24 | 8,448 | 0.14 | 548 |
| `args` | C backend, GCC | 65.67 | 16,864 | 0.75 | 1,520 |
| `args` | C by hand, GCC | 41.58 | 16,344 | 0.75 | 1,520 |
| `args` | C by hand, Clang | 66.56 | 16,328 | 0.75 | 1,520 |
| `number` | native | 3.34 | 8,304 | 0.13 | 548 |
| `number` | C backend, GCC | 56.37 | 16,376 | 0.73 | 1,380 |
| `number` | C by hand, GCC | 39.19 | 16,192 | 0.74 | 1,252 |
| `number` | C by hand, Clang | 62.65 | 16,280 | 0.74 | 1,252 |
| `filecat` | native | 3.14 | 8,104 | 0.35 | 1,036 |
| `filecat` | C backend, GCC | 68.71 | 17,048 | 0.97 | 2,288 |
| `filecat` | C by hand, GCC | 40.82 | 16,544 | 0.97 | 2,160 |
| `filecat` | C by hand, Clang | 60.20 | 16,584 | 0.97 | 2,160 |
| `filecopy` | native | 3.09 | 7,720 | 0.48 | 1,036 |
| `filecopy` | C backend, GCC | 73.59 | 17,144 | 1.11 | 2,288 |
| `filecopy` | C by hand, GCC | 44.26 | 16,568 | 1.09 | 2,160 |
| `filecopy` | C by hand, Clang | 62.59 | 16,584 | 1.11 | 2,160 |
| `load` | native | 3.16 | 7,256 | 53.92 | 1,036 |
| `load` | C backend, GCC | 63.21 | 16,808 | 54.39 | 2,160 |
| `load` | C by hand, GCC | 40.78 | 16,368 | 54.84 | 2,160 |
| `load` | C by hand, Clang | 60.41 | 16,376 | 54.85 | 2,160 |

`load` reads about 20 GB a second from a file in memory whoever made it, since the system does the work. The short runs differ by what a process needs to start: native programs are static and the others are not, which is also most of the difference in size and memory. The peak has a floor of about 400 KiB from the measuring process.

## System Foundation

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release build with GCC, one machine, one session. Compare within a program only. See [how to reproduce](README.md#programs-with-streams).

`bench_streams`, medians of 15 rounds. `copy` and `count` read 256 MiB. "Pipes" is `copy` between two processes, whose time is in it.

| Program | Made by | build, ms | file, bytes | run, ms | pipes, ms | peak, KiB |
| --- | --- | --- | --- | --- | --- | --- |
| `hello` | native | 3.61 | 5,856 | 0.17 | | 424 |
| `hello` | C backend, GCC | 42.77 | 16,112 | 0.87 | | 1,256 |
| `hello` | C by hand, GCC | 32.51 | 16,152 | 0.86 | | 1,520 |
| `hello` | C by hand, Clang | 55.79 | 16,136 | 0.89 | | 1,252 |
| `copy` | native | 3.88 | 6,824 | 33.61 | 117.34 | 428 |
| `copy` | C backend, GCC | 54.29 | 16,560 | 34.38 | 117.12 | 1,520 |
| `copy` | C by hand, GCC | 36.03 | 16,192 | 34.27 | 118.91 | 1,520 |
| `copy` | C by hand, Clang | 57.23 | 16,280 | 34.79 | 114.98 | 1,520 |
| `count` | native | 4.16 | 7,496 | 120.81 | | 428 |
| `count` | C backend, GCC | 73.08 | 16,696 | 120.57 | | 1,520 |
| `count` | C by hand, GCC | 45.82 | 16,248 | 108.69 | | 1,520 |
| `count` | C by hand, Clang | 71.44 | 16,280 | 125.05 | | 1,524 |

`copy` spends its time in the system, so all four are the same: about 8 GB a second from a file in memory and 2.3 GB through two pipes. `count` handles about 2.2 GB a second. Native code needs 11% more time for it than C by hand from GCC and 3% less than from Clang. Native programs are static and the others are not, which is most of the difference in `hello`, in size and in memory. The peak has a floor of about 400 KiB from the measuring process, so the native figures are upper bounds.

The compiler itself did not get slower. The program of 9,597 lines of `bench_scale`, best of 3 runs of 5: compile 4.55 ms before and 4.55 now, native code with its check 11.04 and 11.14, and the object has the same size.

## Native Performance & Assurance Core

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release builds with GCC, one machine, one session, one processor. "Old" is commit 61154b8, version 0.8.0. Compare within a row only. See [how to reproduce](README.md).

### Native code against the old build

`bench_native` of both builds in turn, 7 pairs of 5 rounds with the same inputs, in milliseconds. "Ratio" is the median of new over old in the 7 pairs, with the smallest and the largest.

| Kernel | old | new | ratio | text, bytes (old / new) | divisions in the text (old / new) |
| --- | --- | --- | --- | --- | --- |
| `lend` | 14.39 | 6.68 | 0.462 (0.461 to 0.469) | 911 / 847 | 3 / 0 |
| `split` | 10.78 | 5.01 | 0.464 (0.461 to 0.474) | 991 / 831 | 3 / 0 |
| `primes` | 245.38 | 126.22 | 0.514 (0.513 to 0.526) | 575 / 511 | 2 / 1 |
| `stencil` | 39.43 | 25.78 | 0.655 (0.650 to 0.659) | 751 / 607 | 2 / 0 |
| `mix` | 132.86 | 108.32 | 0.815 (0.812 to 0.824) | 463 / 511 | 2 / 0 |
| `bytes` | 32.11 | 27.85 | 0.868 (0.857 to 0.879) | 1508 / 1364 | 1 / 0 |
| `parcel` | 9.60 | 9.33 | 0.970 (0.963 to 0.984) | 2068 / 2052 | 0 / 0 |
| `relay` | 12.16 | 12.01 | 0.988 (0.976 to 1.005) | 1556 / 1524 | 0 / 0 |
| `churn` | 10.75 | 10.61 | 0.992 (0.980 to 1.007) | 1284 / 1204 | 0 / 0 |
| `gcd` | 64.25 | 63.78 | 0.992 (0.984 to 0.998) | 463 / 447 | 1 / 1 |
| `collatz` | 42.81 | 42.82 | 1.001 (0.999 to 1.006) | 415 / 399 | 0 / 0 |
| `scan` | 34.79 | 34.85 | 1.002 (0.996 to 1.009) | 1316 / 1220 | 0 / 0 |

The aim was a quarter less time in `lend`, `split`, `stencil` and `primes`, and no loss in `churn`, `relay` and `scan`. The four need 54%, 54%, 35% and 49% less. The other three did not move by more than their pairs vary. `scan` executes a quarter fewer instructions and takes the same time, because its loop waits for a chain of additions. `mix` got longer by 48 bytes: a multiplication for each of its two divisions is more code than the division.

The two divisions that remain are by values that are not constant.

### Native code against C

The same runs, medians. As below, the time of native code divided by that of C with the same checks, emitted / handwritten. Clang is the median of 3 runs of 5 rounds.

| Kernel | GCC `-O0` | GCC `-O2` | GCC `-O2`, old | Clang `-O0` | Clang `-O2` |
| --- | --- | --- | --- | --- | --- |
| `mix` | 0.50 / 0.40 | 1.23 / 1.24 | 1.51 / 1.51 | 0.44 / 0.40 | 1.22 / 1.20 |
| `gcd` | 0.67 / 0.66 | 1.02 / 1.02 | 1.03 / 1.02 | 0.65 / 0.65 | 1.29 / 1.29 |
| `primes` | 0.49 / 0.50 | 1.03 / 1.03 | 2.00 / 2.01 | 0.49 / 0.50 | 0.86 / 0.86 |
| `collatz` | 0.23 / 0.23 | 1.22 / 1.22 | 1.22 / 1.22 | 0.22 / 0.20 | 1.14 / 1.03 |
| `scan` | 0.52 / 0.43 | 1.01 / 1.00 | 1.01 / 1.00 | 0.51 / 0.42 | 1.00 / 1.00 |
| `bytes` | 0.25 / 0.15 | 1.77 / 1.26 | 2.03 / 1.46 | 0.23 / 0.14 | 1.04 / 1.03 |
| `stencil` | 0.67 / 0.27 | 1.32 / 1.34 | 2.01 / 2.06 | 0.49 / 0.28 | 1.00 / 1.00 |
| `lend` | 0.25 / 0.08 | 1.30 / 1.29 | 2.81 / 2.80 | 0.23 / 0.08 | 1.41 / 1.41 |
| `split` | 0.25 / 0.08 | 1.17 / 1.23 | 2.51 / 2.63 | 0.23 / 0.08 | 1.24 / 1.21 |
| `churn` | 0.51 / 0.48 | 0.66 / 0.69 | 0.68 / 0.72 | 0.49 / 0.44 | 0.56 / 0.57 |
| `relay` | 0.34 / 0.27 | 0.72 / 0.85 | 0.66 / 0.73 | 0.34 / 0.27 | 0.77 / 0.85 |
| `parcel` | 0.34 / 0.31 | 0.95 / 1.30 | 1.15 / 1.53 | 0.18 / 0.26 | 0.94 / 1.14 |

Against optimized C, handwritten with the same checks, native code takes from 0.57 to 1.41 times as long, where the old build took up to 2.80 against GCC. The columns of C move between the two builds as well, as `relay` shows, because the harness is linked anew.

### What the text holds

Instructions of the functions of a program, without those of the runtime, and among them moves between registers and accesses to the frame. The last column is what a complete run of the kernel's own `main` executes, counted by a simulator. The processor's own counters are not available on this host.

| Kernel | instructions | moves | frame | executed (old / new) |
| --- | --- | --- | --- | --- |
| `mix` | 83 / 84 | 11 / 11 | 0 / 0 | 393 / 453 |
| `gcd` | 83 / 82 | 15 / 15 | 0 / 0 | 605 / 549 |
| `primes` | 132 / 107 | 14 / 13 | 0 / 0 | 343 / 325 |
| `collatz` | 66 / 60 | 9 / 9 | 0 / 0 | 927 / 918 |
| `scan` | 128 / 102 | 17 / 15 | 0 / 0 | 3,408,249 / 2,621,808 |
| `bytes` | 181 / 147 | 20 / 18 | 0 / 0 | 4,177,365 / 3,509,589 |
| `stencil` | 140 / 114 | 12 / 10 | 9 / 9 | 99,401 / 89,169 |
| `lend` | 198 / 183 | 27 / 26 | 10 / 10 | 129,158 / 120,984 |
| `split` | 221 / 183 | 33 / 31 | 7 / 7 | 34,124 / 30,012 |
| `churn` | 108 / 89 | 10 / 11 | 0 / 0 | 598 / 590 |
| `relay` | 199 / 183 | 34 / 32 | 9 / 9 | 1,274 / 1,238 |
| `parcel` | 298 / 300 | 33 / 30 | 83 / 83 | 1,911 / 1,866 |

The accesses to the frame are arrays, and in `parcel` values that live across calls. A frame word instead of a register is rare: the program of 95,881 lines has none.

Programs shrank by 16 to 160 bytes, but for `mix`, which grew by 48. Peak resident memory of a run is the same, 256 to 260 KiB, and 520 for `scan`.

Allocation costs what it did: 22 and 18 ns for 8 elements in a region and owned, 2.8 microseconds for 129, whose buffer has its own mapping.

### Construction

`bench_scale 100000`, the scalar program of 95,881 lines, medians of 5 in three alternated runs, in milliseconds. The complete build is the median of 41 alternated pairs.

| | old | new |
| --- | --- | --- |
| front, up to validated EryIR | 65.5 | 63.5 |
| `emit_native` | 114.5 | 152.2 |
| of it: liveness, profile, and what may be left out | 19.1 | 50.2 |
| allocation | 8.1 | 8.3 |
| selection | 17.8 | 17.3 |
| encoding | 19.1 | 12.1 |
| witness | 42.6 | 56.3 |
| object | 1.1 | 1.0 |
| **complete `erydan build --backend native`** | 207.4 (201.6 to 212.0) | 239.3 (234.1 to 246.2) |
| object, bytes | 4,690,416 | 4,130,416 |
| executable, bytes | 4,076,280 | 3,516,280 |
| peak memory of the process with `emit_native`, KiB | 80,628 | 80,700 |
| values without a register | 0 | 0 |

A complete build takes 15% longer, and this is the price of the change. Finding what may be left out takes 31 ms and showing it again in the witness 14 ms. The encoder was made faster and gives back 7. The aim of less than 250 ms is met here with little to spare. An earlier session on the same machine, before the last corrections and slower for both builds, gave 227.8 and 259.3, which misses it. So the aim is not met reliably.

### Aims and costs

| Aim | Result |
| --- | --- |
| at least 25% less time in `lend`, `split`, `stencil` and `primes` | met: 54%, 54%, 35% and 49% |
| no loss in `churn`, `relay` and `scan` | met within the noise: ratios 0.992, 0.988 and 1.002 |
| a complete build of 95,881 lines below 250 ms | **not met reliably**: 239.3 ms in the recorded session, 259.3 ms in an earlier and slower one |
| no unexplained loss above 5% | two losses above 5%, both explained below |
| hardware counters | **not recorded**: the host has none to offer, so instructions were counted by a simulator |

* **A complete build takes 15% longer**, 239.3 ms instead of 207.4. `emit_native` alone takes 33% longer: finding what may be left out adds 31 ms, and showing it again in the witness 14 ms, a third more than the witness took. The encoder gives back 7 ms.
* **The compiler is 17% larger**, 445,312 bytes instead of 381,840, not stripped. The code for the facts, their proof in the witness and the wider multipliers is new.

### Existing paths against the old build

`bench_compare`, medians. All 81 stages of `core_bench` have ratios from 0.797 to 1.026 over 11 samples. The low end is the parser on small sources with many names. The test for valid UTF-8 now takes eight ASCII bytes at once. The command line over 21 samples: `version` 1.007, `check` 1.008, `run` 1.001, `build` at `-O0` 0.998 and at `-O2` 0.998. `erydan`, not stripped, grew from 381,840 to 445,312 bytes.

## Native Memory & Ownership Core

Host and target: Ubuntu 24 x86_64, the target's own architecture without emulation. Release builds, one machine, one session. "Old" is commit ebbad38, version 0.7.1. Compare within a row only. See [how to reproduce](README.md).

### Native code against C

`bench_native`, medians of 5 rounds with one processor, in milliseconds. The other columns are the time of native code divided by that of C with the same checks: "emitted" is what the C backend writes, "handwritten" the kernel in C. Below 1 native code is faster.

| Kernel | text, bytes | native, ms | GCC `-O0`, emitted / handwritten | GCC `-O2`, emitted / handwritten | Clang `-O0`, emitted / handwritten | Clang `-O2`, emitted / handwritten |
| --- | --- | --- | --- | --- | --- | --- |
| `mix` | 463 | 115.66 | 0.61 / 0.54 | 1.51 / 1.51 | 0.54 / 0.52 | 1.46 / 1.44 |
| `gcd` | 463 | 55.97 | 0.67 / 0.65 | 1.02 / 1.02 | 0.65 / 0.66 | 1.30 / 1.30 |
| `primes` | 575 | 213.53 | 0.95 / 0.97 | 2.03 / 2.05 | 0.95 / 0.98 | 1.66 / 1.66 |
| `collatz` | 415 | 37.82 | 0.23 / 0.22 | 1.26 / 1.25 | 0.21 / 0.20 | 1.18 / 1.06 |
| `scan` | 1316 | 30.65 | 0.52 / 0.52 | 1.01 / 1.01 | 0.52 / 0.52 | 1.01 / 1.01 |
| `bytes` | 1508 | 27.68 | 0.25 / 0.19 | 2.21 / 1.50 | 0.21 / 0.18 | 1.24 / 1.15 |
| `stencil` | 751 | 34.71 | 0.79 / 0.48 | 2.15 / 2.13 | 0.75 / 0.58 | 1.56 / 1.58 |
| `lend` | 911 | 12.70 | 0.48 / 0.21 | 2.74 / 2.83 | 0.45 / 0.21 | 2.83 / 3.05 |
| `split` | 991 | 9.45 | 0.51 / 0.20 | 2.46 / 2.68 | 0.50 / 0.21 | 2.61 / 2.73 |
| `churn` | 1284 | 9.51 | 0.51 / 0.49 | 0.66 / 0.71 | 0.49 / 0.48 | 0.68 / 0.73 |
| `relay` | 1556 | 10.91 | 0.33 / 0.30 | 0.75 / 0.89 | 0.34 / 0.30 | 0.81 / 0.89 |
| `parcel` | 2068 | 8.50 | 0.36 / 0.37 | 1.11 / 1.56 | 0.18 / 0.36 | 1.18 / 1.48 |

Against optimized C, handwritten with the same checks, native code takes from 0.71 to 3.05 times as long. It is as fast where a loop loads and adds, and faster where buffers come and go, because its runtime is smaller than the one of C. In `stencil`, `lend` and `split` most of the distance is one operation, `% 1000003`. The 64-bit reciprocal of that number needs 65 bits, which the C compiler handles with a longer sequence and native code with the division instruction. The witness knows no rule for that sequence, so the generator may not use it. In `bytes` the C compiler joins comparisons and chooses without a branch. The code of the four scalar kernels is that of version 0.7.1, byte for byte.

### Allocation

The time of one allocation and its release in nanoseconds, with the loop around it, which takes 0.3.

| Elements of 8 bytes | 0 | 8 | 128 | 129 | 65,536 |
| --- | --- | --- | --- | --- | --- |
| a region with one buffer | 29.4 | 19.2 | 24.4 | 2,566 | 2,745 |
| an owned buffer | 25.9 | 16.0 | 20.6 | 2,544 | 2,733 |

128 elements are the most that lie in a block. A larger buffer has its own mapping, whose pages are not touched here. Before there were blocks every buffer cost what the last columns show.

### Construction

`bench_scale 100000`, the scalar program of 95,881 lines, GCC, best of 8 interleaved runs in milliseconds.

| | old | new |
| --- | --- | --- |
| front, up to validated EryIR | 68.41 | 68.19 |
| `emit_native` | 117.61 | 118.69 |
| of it: liveness and profile | 14.45 | 19.41 |
| allocation | 6.35 | 7.92 |
| selection | 19.65 | 18.03 |
| encoding | 18.96 | 20.27 |
| witness | 53.42 | 43.64 |
| object | 1.15 | 1.16 |
| the linker alone, on that object | | 6.58 |
| **complete `erydan build --backend native`**, best of 6 | 178 | 183 |
| object, bytes | 4,690,416 | 4,690,416 |
| executable, bytes | 4,076,280 | 4,076,280 |
| peak memory of the process with `emit_native`, KiB | 80,496 | 80,548 |

Liveness and allocation take a quarter to a third longer, because a register may now stand for several values, and the encoder 7%, for its new forms. The whole of `emit_native` takes 0.9% longer, since the witness got faster.

### Programs

A complete run as a process, best of 9, and its peak resident memory. C is the default backend with GCC at `-O2`.

| Kernel | native: file, time, memory | C: file, time, memory |
| --- | --- | --- |
| `scan` | 6,240 B, 0.84 ms, 524 KiB | 16,304 B, 1.55 ms, 1,756 KiB |
| `bytes` | 6,432 B, 0.70 ms, 256 KiB | 16,272 B, 1.03 ms, 1,696 KiB |
| `split` | 5,744 B, 0.23 ms, 256 KiB | 16,168 B, 0.87 ms, 1,684 KiB |
| `churn` | 6,176 B, 0.31 ms, 256 KiB | 16,304 B, 0.87 ms, 1,556 KiB |
| `relay` | 6,512 B, 0.18 ms, 256 KiB | 16,296 B, 0.87 ms, 1,556 KiB |
| `parcel` | 7,024 B, 0.21 ms, 256 KiB | 16,424 B, 0.84 ms, 1,684 KiB |

These are short programs, so most of the difference is the start of the C library, which native programs do not have.

### Existing paths against the old build

`bench_compare`, GCC, medians. All 81 stages of `core_bench` have ratios from 0.983 to 1.006 over 21 samples. The command line: `version` 0.972, `check` 0.989 and `run` 0.998 over 21 samples, `build` at `-O0` 1.001 and at `-O2` 1.000 over 15. `erydan`, not stripped, grew from 284,584 to 381,840 bytes, of which 95 KB are code and tables of the generator, the runtime and the witness.

## Pure Syntax & Safety Core

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is commit b3f3f8a, version 0.7.0. Compare within a row only. See [how to reproduce](README.md).

### Existing paths against the old build

`bench_compare`, medians of 21 fresh processes per side, alternated, each compiler pinned to one processor, "ratio" new over old with its 95% interval.

| Command | GCC, ms (old / new) | ratio | Clang, ms (old / new) | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 0.96 / 1.00 | 1.034 (1.009 to 1.074) | 0.97 / 0.99 | 0.992 (0.938 to 1.016) |
| cli/check | 1.24 / 1.17 | 0.943 (0.913 to 0.996) | 0.84 / 0.81 | 0.988 (0.948 to 1.002) |
| cli/run | 1.04 / 0.97 | 1.004 (0.975 to 1.041) | 0.93 / 0.90 | 0.990 (0.933 to 1.024) |
| cli/build-O0 | 55.4 / 53.3 | 1.019 (0.995 to 1.052) | 61.6 / 61.4 | 0.991 (0.963 to 1.012) |
| cli/build-O2 | 95.4 / 96.3 | 1.005 (0.977 to 1.023) | 105.0 / 110.5 | 1.006 (1.000 to 1.024) |

Of the 29 stages of `core_bench` that run the frontend, lexing, parsing, compiling and rejecting, no median ratio is above 1.05: 0.875 to 1.047 with GCC and 0.938 to 1.023 with Clang.

The object code of the interpreter, the validator and the C emitter is the same, byte for byte, as in the old build, with both compilers. Their stages still gave ratios from 0.908 to 1.087 in a run on this host. That is what the placement of code and the machine do here, and time cannot show a smaller difference. So the frontend was measured in executed instructions too, which do not vary:

| Workload | lex, GCC | lex, Clang | parse, GCC | parse, Clang |
| --- | --- | --- | --- | --- |
| small | 1.025 | 1.023 | 1.015 | 1.006 |
| nested | 1.019 | 1.015 | 1.010 | 1.008 |
| terms | 1.000 | 1.000 | 1.008 | 1.003 |
| names | 1.015 | 1.014 | 1.007 | 1.008 |
| cfg | 1.029 | 1.027 | 1.007 | 1.008 |
| parts | 1.022 | 1.020 | 1.015 | 1.013 |
| loans | 1.023 | 1.020 | 1.021 | 1.021 |

The lexer compares the first letter of a name with `b`, the parser notes that a number had no suffix, and a call looks whether an argument is only a name. A first version tested for a byte literal after each name and cost 7% to 12% of the lexer's instructions with GCC. It was changed.

Allocations are equal in every existing workload. Their peak heap grew by 32 bytes and peak resident memory by at most 0.13 MiB. `erydan`, not stripped, grew from 275,832 to 284,576 bytes with GCC and from 263,936 to 272,688 with Clang, 3%.

### Second readings

`core_bench`, GCC, one source of about 30 KB with about 1,700 numbers and three endings, medians of 7 runs in microseconds, and instructions of the parser.

| Source | compile | instructions of `parse` | allocations | peak heap |
| --- | --- | --- | --- | --- |
| one reading, a suffix at the end (`suffixed`) | 528 | 4.24 million | 32 | 837,384 |
| the same as a `u8` without a suffix, all read twice (`contextual`) | 941 | 8.47 million | 33 | 837,384 |
| refused by both readings (`mismatched`) | 780 | | 29 | 697,840 |

A second reading costs what the first did, up to where that ended, and one allocation. This is the worst case for a module. Sources that check under the old rules never pay for it.

### Scaling workloads

`bench_scale`, GCC, medians of 9 samples in milliseconds (old / new). The complete build is the median of 5 with process start, linker and the check of the linked file. The programs, their emitted C and their objects have the same sizes.

| | 970 lines | 9,597 lines | 95,881 lines |
| --- | --- | --- | --- |
| front | 0.70 / 0.72 | 8.81 / 5.91 | 65.9 / 69.8 |
| `emit_native` | 1.85 / 1.84 | 17.0 / 11.5 | 116.3 / 120.7 |
| `emit_c` | 1.72 / 1.97 | 16.1 / 13.3 | 151.8 / 148.5 |
| **complete `erydan build --backend native`** | 9.7 / 10.4 | 32.2 / 25.8 | 208 / 216 |
| peak memory of the process with `emit_native`, KiB | 2,868 / 2,888 | 10,604 / 10,600 | 80,544 / 80,508 |

The largest program builds in 0.22 s. The front at that size was measured again in six alternated runs, which gave 64.4 to 93.3 ms for the old build and 65.2 to 95.7 for the new, so the host varies by more than the builds differ. At 9,597 lines the front executes 0.9% more instructions than before.

## Native execution core

Host and target: Ubuntu 24 x86_64, the target's own architecture and no emulation. GCC and Clang, Release builds, one machine, one session. "Old" is commit 937d612, version 0.6. Compare within a row only. See [how to reproduce](README.md).

### Existing paths against the old build

The sources of the frontend, the validator, the interpreter and the C emitter are unchanged. Medians of 21 fresh processes per side, alternated, each compiler pinned to one processor, "ratio" new over old with its 95% interval.

| Command | GCC, ms (old / new) | ratio | Clang, ms (old / new) | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 0.93 / 0.93 | 1.027 (0.995 to 1.052) | 0.92 / 0.92 | 1.012 (0.989 to 1.036) |
| cli/check | 0.98 / 1.01 | 1.035 (1.025 to 1.059) | 1.00 / 0.98 | 0.981 (0.968 to 0.991) |
| cli/run | 1.05 / 1.05 | 1.000 (0.979 to 1.020) | 1.06 / 1.05 | 1.011 (0.963 to 1.020) |
| cli/build-O0 | 40.95 / 40.67 | 0.998 (0.990 to 1.003) | 66.98 / 67.58 | 1.007 (0.993 to 1.023) |
| cli/build-O2 | 73.12 / 73.06 | 1.004 (0.999 to 1.011) | 95.59 / 94.31 | 0.999 (0.976 to 1.015) |

No median differs by 5%. `check` built with GCC is about 3% slower, 0.03 ms for each start: 1.035 (1.025 to 1.059) with 21 samples and 1.031 (1.017 to 1.037) with 41 on the audited sources. A run with 51 samples between them gave 1.005 (0.984 to 1.016). The cause was not found. The stages of `core_bench` do not show it, and Clang builds do not either. On the audited sources the other commands lay between 0.982 and 1.024. Of the 76 in-process stages of `core_bench`, lexing to interpretation, the ratios lie between 0.989 and 1.005 with GCC and between 0.989 and 1.007 with Clang.

The size of `erydan`, not stripped, grew from 198,328 to 275,832 bytes with GCC (39%) and from 182,384 to 263,936 with Clang (45%). That is the native backend with its witness.

### Native builds of scaling programs

`bench_scale LINES DIR 21 native`, medians in milliseconds. The linker is the median of 5 runs and the complete build of 7. Execution and peak memory are from one run. "Front" is `compile_modules`, which every backend needs. The clock of the stages costs a little itself. The object is the same with both compilers, byte for byte.

| | 970 lines | 9,597 lines | 95,881 lines |
| --- | --- | --- | --- |
| front, GCC / Clang | 0.46 / 0.39 | 7.19 / 6.67 | 76.6 / 73.0 |
| `emit_native`, GCC / Clang | 1.22 / 0.86 | 12.85 / 10.08 | 124.0 / 110.3 |
| of it, GCC: profile and liveness | 0.12 | 1.42 | 16.1 |
| allocation | 0.06 | 0.65 | 6.2 |
| selection | 0.19 | 2.11 | 20.4 |
| encoding | 0.19 | 2.01 | 19.8 |
| witness | 0.58 | 6.41 | 55.6 |
| object | 0.01 | 0.10 | 1.5 |
| for comparison: `emit_c`, GCC, old / new, measured in a later run | 0.98 / 0.97 | 14.99 / 11.63 | 151.3 / 151.2 |
| linker alone, GNU / LLVM | 2.8 / 17.4 | 3.6 / 20.7 | 10.5 / 21.4 |
| **complete `erydan build`**, GCC build | 9.7 | 28.8 | 237 |
| execution of the program, with process start | 0.4 | 0.7 | 1.7 |
| object, bytes | 48,480 | 469,952 | 4,690,416 |
| executable, bytes | 46,056 | 411,944 | 4,076,280 |
| peak memory of `erydan`, KiB | 4,484 | 8,104 | 60,320 |
| peak memory of the GNU linker, KiB | 4,552 | 4,968 | 9,924 |

The largest program builds in a quarter of a second, the independent check included, and took 0.23 s in one run after the file cache of the system was emptied. The goal was 5 s. Through the C backend the same program did not build within the deadline of 30 s, see [below](#native-builds-of-scaling-programs-before-the-fast-path-edits-same-emitted-c). Time grows in proportion to the program. The witness takes 45% to 50% of the time of `emit_native`, and that is part of every figure here.

### Speed of native code

`bench_native`, medians of 9 runs in one process, in milliseconds. In parentheses the time of native code divided by that of the column.

| Kernel | native | emitted C, GCC `-O2` | emitted C, Clang `-O2` | handwritten C, GCC `-O2` | handwritten C, Clang `-O2` | emitted C, GCC `-O0` | emitted C, Clang `-O0` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| mix | 105.1 | 70.4 (1.49) | 71.6 (1.47) | 68.9 (1.53) | 71.8 (1.46) | 177.4 (0.59) | 201.2 (0.52) |
| gcd | 47.7 | 46.5 (1.03) | 37.1 (1.28) | 46.6 (1.02) | 36.9 (1.29) | 70.5 (0.68) | 73.5 (0.65) |
| primes | 187.2 | 94.1 (1.99) | 113.9 (1.64) | 94.0 (1.99) | 114.2 (1.64) | 220.7 (0.85) | 217.1 (0.86) |
| collatz | 40.0 | 29.1 (1.37) | 35.6 (1.12) | 31.5 (1.27) | 36.9 (1.08) | 151.9 (0.26) | 163.3 (0.24) |

**Native code is slower than optimized C** on all four, by 2% to 99%, and faster than unoptimized C on all four. In `primes` the C compilers take `n / d` and `n % d` from one division, where native code divides twice. No operation of EryIR is merged, moved or removed. The complete executables take 5,136 to 5,328 bytes, against 16,048 for those of the C backend.

## Native generic and module core

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is commit 79a3535, version 0.5. Each figure is the median of 21 fresh processes per side, alternated, and "ratio" is new over old, the median of paired ratios. Compare within a row only. See [how to reproduce](README.md).

### Command line, milliseconds (old / new), 21 runs

| Command | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 2.271 / 2.225 | 0.965 | 2.372 / 2.364 | 1.023 |
| cli/check | 2.443 / 2.403 | 0.987 | 2.501 / 2.420 | 0.979 |
| cli/run | 2.661 / 2.583 | 0.963 | 2.663 / 2.717 | 1.009 |
| cli/build-O0 | 91.546 / 92.035 | 1.010 | 153.086 / 163.380 | 0.995 |
| cli/build-O2 | 154.211 / 153.312 | 0.991 | 202.347 / 198.772 | 0.988 |

All five end-to-end CLI commands stay within 5% of 79a3535 with both compilers.

### In-process stages, GCC, microseconds (old / new)

| Workload | lex (ratio) | parse (ratio) | validate (ratio) | compile (ratio) | emit (ratio) |
| --- | --- | --- | --- | --- | --- |
| small | 0.21 / 0.21 (0.98) | 5.69 / 1.43 (0.25) | 0.26 / 0.29 (1.13) | 1.23 / 2.29 (1.88) | 3.71 / 3.68 (0.99) |
| nested | 2.98 / 2.98 (1.02) | 14.61 / 12.29 (0.84) | 3.50 / 3.78 (1.07) | 13.48 / 17.82 (1.31) | 49.56 / 50.99 (1.04) |
| terms | 17.28 / 17.33 (1.00) | 59.57 / 129.58 (2.09) | 39.77 / 36.70 (0.91) | 97.50 / 230.40 (2.38) | 949.14 / 960.19 (1.01) |
| literal | – | 74.22 / 247.39 (3.36) | 61.38 / 60.97 (0.99) | 131.35 / 238.53 (1.80) | 1011.39 / 1023.54 (1.03) |
| names | 70.15 / 68.11 (0.96) | 217.72 / 339.72 (1.56) | 22.83 / 22.79 (1.01) | 236.79 / 368.22 (1.53) | 245.81 / 243.36 (0.99) |
| deep | 23.43 / 25.56 (1.08) | 103.40 / 184.03 (1.79) | 58.18 / 58.98 (1.01) | 158.31 / 201.00 (1.25) | 493.59 / 498.67 (1.01) |
| cfg | 35.72 / 37.14 (1.04) | 155.77 / 249.20 (1.61) | 76.22 / 79.26 (1.04) | 371.57 / 507.08 (1.37) | 557.24 / 554.62 (0.99) |
| open | – | 223.62 / 348.74 (1.55) | 22.67 / 22.97 (1.00) | 242.31 / 364.48 (1.50) | 246.43 / 249.01 (1.02) |
| loans | – | 157.53 / 233.36 (1.48) | 106.27 / 116.42 (1.11) | 260.88 / 394.77 (1.49) | 702.24 / 708.37 (1.01) |
| rejected | – | – | – | 154.47 / 251.78 (1.62) | – |
| hostile | – | – | 88.61 / 93.99 (1.04) | – | – |

`imports()` was changed to scan leading `import` lines without allocating a `Parser` (80,416 bytes), `link_modules()` takes a single-file fast path without allocating `Links`, `valid_identities()` skips hashing when at most one function or type exists, and `emit_c()` allocates `root[]` only when a program has owners. That cut `small/parse` to 0.25x, `small/compile` from 5.72 to 2.29 us, `small/validate` from 3 to 2 allocations and all `*/emit` stages from 1 to 0 allocations. Peak heap of `small/compile` fell from 200,360 to 95,952 bytes.

The remaining in-process `parse`/`compile` ratios (1.25x to 2.38x on large single files) reflect dynamic table growth (`ir_grow`, doubling from 16), the `ir_compact` copy and the program-wide `Names` intern table required to scale to 128 modules and 1,048,576 instructions without a fixed multi-megabyte allocation per compile. An initial `p->length / 2` instruction-capacity hint was tried and reverted because it over-allocated on `cfg`, `deep`, `loans` and `names`.

### Scaling workloads (`bench_scale`), GCC Release, 21 samples

| Lines | Modules | Source B | Functions | Instances | Compile ms | Emit ms | C B | Peak RSS KiB | Value |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 970 | 4 | 19,876 | 61 | 7 | 1.03 | 2.34 | 249,895 | 4,028 | 11671 |
| 9,597 | 15 | 196,556 | 544 | 29 | 13.82 | 24.06 | 2,676,615 | 9,404 | 75076 |
| 95,881 | 127 | 1,963,777 | 5,380 | 253 | 134.67 | 246.70 | 28,756,991 | 79,324 | 46986 |

### Native builds of scaling programs (before the fast-path edits; same emitted C)

| Lines | GCC `-O0` ms / B | GCC `-O2` ms / B | Clang `-O0` ms / B | Clang `-O2` ms / B | Result |
| --- | --- | --- | --- | --- | --- |
| 970 | 634 / 226,640 | 593 / 24,184 | 478 / 234,896 | 501 / 16,008 | 11671 |
| 9,597 | 5,662 / 2,120,672 | 7,040 / 184,360 | 2,630 / 2,190,368 | 4,940 / 16,008 | 75076 |
| 95,881 | timeout (30 s) | timeout (30 s) | 25,573 / 21,922,064 | timeout (30 s) | 46986 (Clang `-O0`) |

All built binaries matched the interpreter. Compiling a single 28.8 MB emitted C translation unit hits the POSIX driver's 30 second compiler deadline under GCC and under Clang `-O2`.

### Binary size (stripped)

| Measure | Old (79a3535) | New (0.6.0) |
| --- | --- | --- |
| `erydan`, stripped, GCC | 153,816 B | 178,392 B |
| `erydan`, stripped, Clang | 145,992 B | 170,624 B |
| Code section, GCC | 145,032 B | 170,715 B |
| Code section, Clang | 131,046 B | 157,135 B |

## Resource composition core

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is commit 7bd6448, version 0.4. Each figure is the median of 21 fresh processes per side, alternated and pinned to one processor, and "ratio" is new over old, the median of paired ratios. One build measured against itself gave 0.997 (0.992 to 1.003). Compare within a row only. See [how to reproduce](README.md).

### End to end, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 0.5 / 0.5 | 1.00 | 0.5 / 0.5 | 1.00 |
| small/eval | 0.06 / 0.06 | 1.06 | 0.04 / 0.04 | 1.02 |
| nested/compile | 6.1 / 5.9 | 0.98 | 5.8 / 5.5 | 0.95 |
| nested/eval | 54.0 / 54.0 | 1.00 | 48.7 / 48.3 | 0.99 |
| terms/compile | 43.8 / 43.5 | 1.00 | 46.4 / 42.9 | 0.92 |
| literal/compile | 82.2 / 79.5 | 0.98 | 57.7 / 51.6 | 0.90 |
| literal/eval | 11.4 / 11.3 | 0.99 | 6.6 / 6.8 | 1.02 |
| names/compile | 116.9 / 129.3 | 1.00 | 100.4 / 98.5 | 0.98 |
| deep/compile | 90.9 / 82.9 | 0.96 | 69.3 / 65.1 | 0.94 |
| cfg/compile | 132.5 / 125.0 | 0.95 | 115.5 / 112.6 | 0.96 |
| open/compile | 99.7 / 98.7 | 1.00 | 99.4 / 97.1 | 0.98 |
| loans/compile | 154.0 / 122.8 | 0.81 | 166.2 / 117.4 | 0.71 |
| loans/eval | 5.8 / 6.0 | 1.04 | 5.8 / 5.9 | 1.02 |
| owners/compile | 82.1 / 81.5 | 0.99 | 49.8 / 49.0 | 0.98 |
| owners/eval | 6.7 / 7.0 | 1.04 | 4.4 / 4.4 | 0.99 |
| rejected/reject | 61.8 / 60.6 | 0.98 | 51.9 / 51.6 | 0.99 |
| arith/eval | 5220.6 / 5531.1 | 1.08 | 6077.0 / 5992.3 | 0.99 |
| gcd/eval | 1926.0 / 1919.6 | 1.01 | 2349.0 / 2302.4 | 0.98 |
| primes/eval | 4253.5 / 4380.6 | 1.03 | 7486.1 / 7314.2 | 0.98 |
| collatz/eval | 7856.8 / 7911.7 | 1.01 | 9794.4 / 9590.7 | 0.98 |
| calls/eval | 3774.3 / 3647.9 | 0.97 | 4058.0 / 3888.9 | 0.96 |
| scan/eval | 4586.8 / 4817.4 | 1.05 | 4778.2 / 4643.1 | 0.97 |
| stencil/eval | 3209.0 / 3123.8 | 0.97 | 2969.8 / 2903.9 | 0.98 |
| churn/eval | 1478.3 / 1519.7 | 1.03 | 1377.1 / 1405.4 | 1.02 |
| copies/eval | 362.5 / 379.9 | 1.06 | 352.8 / 348.0 | 0.99 |
| lend/eval | 1571.4 / 1521.9 | 0.97 | 1284.5 / 1251.8 | 0.98 |
| relay/eval | 1393.9 / 1451.6 | 1.00 | 1523.2 / 1496.7 | 0.98 |

No compilation is slower than before by more than 0.2%. Files with loans and long literals compile up to 29% faster, because the validator now checks every use while it follows the paths, in one pass instead of two.

Four interpreter ratios with GCC are 1.05 or more. Three of them, `arith`, `scan` and `copies`, execute the same number of instructions as before to within 0.2%. With functions and loops aligned to 64 bytes in both builds their ratios are 0.99, 0.99 and 0.99, so the difference is where the compiler placed the code. Clang shows none. The fourth is `small/eval`, 1.06 also when aligned: preparing a run takes 50 more instructions, about 3 nanoseconds, for the places of owning structs and the record of the order of releases. It does not grow with the program that runs.

### Command line, milliseconds (old / new), 21 runs

| Command | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 0.75 / 0.77 | 1.00 | 0.74 / 0.73 | 1.00 |
| cli/check | 0.81 / 0.81 | 0.99 | 0.81 / 0.81 | 1.00 |
| cli/run | 0.88 / 0.87 | 0.99 | 0.85 / 0.85 | 1.01 |
| cli/build-O0 | 32.11 / 31.76 | 1.00 | 45.44 / 44.87 | 0.99 |
| cli/build-O2 | 60.70 / 61.09 | 1.00 | 68.87 / 69.34 | 1.00 |

### Stages, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/lex | 0.09 / 0.09 | 1.03 | 0.10 / 0.10 | 1.00 |
| small/parse | 2.6 / 2.6 | 1.00 | 2.6 / 2.6 | 1.00 |
| small/validate | 0.1 / 0.1 | 0.94 | 0.09 / 0.08 | 0.95 |
| small/emit | 0.9 / 0.9 | 1.00 | 0.9 / 0.9 | 1.01 |
| nested/lex | 1.3 / 1.3 | 1.01 | 1.6 / 1.6 | 1.00 |
| nested/parse | 6.3 / 6.4 | 1.00 | 6.1 / 6.2 | 1.01 |
| nested/validate | 1.8 / 1.6 | 0.90 | 1.5 / 1.2 | 0.81 |
| nested/emit | 19.8 / 20.6 | 1.00 | 19.4 / 19.2 | 0.99 |
| terms/lex | 7.4 / 7.1 | 1.01 | 5.5 / 6.0 | 1.07 |
| terms/parse | 31.1 / 31.2 | 1.02 | 31.3 / 31.3 | 1.00 |
| terms/validate | 18.8 / 16.7 | 0.93 | 16.9 / 13.6 | 0.80 |
| terms/emit | 497.2 / 521.8 | 0.99 | 374.9 / 372.8 | 0.99 |
| literal/parse | 44.9 / 45.5 | 1.02 | 33.8 / 34.0 | 1.01 |
| literal/validate | 37.2 / 35.5 | 0.97 | 25.4 / 19.2 | 0.75 |
| literal/emit | 614.1 / 626.1 | 1.00 | 423.4 / 422.3 | 1.00 |
| names/lex | 44.7 / 43.8 | 1.00 | 36.8 / 32.3 | 0.88 |
| names/parse | 135.8 / 134.3 | 0.99 | 91.1 / 90.7 | 1.00 |
| names/validate | 15.3 / 13.3 | 0.88 | 11.2 / 10.0 | 0.90 |
| names/emit | 115.0 / 112.6 | 1.00 | 100.5 / 100.8 | 1.00 |
| deep/lex | 14.7 / 14.7 | 1.01 | 10.5 / 10.4 | 0.99 |
| deep/parse | 50.1 / 51.5 | 1.00 | 40.8 / 41.2 | 1.01 |
| deep/validate | 32.1 / 30.2 | 0.94 | 30.2 / 25.4 | 0.84 |
| deep/emit | 212.2 / 215.9 | 0.98 | 204.1 / 203.5 | 1.00 |
| cfg/lex | 14.6 / 14.6 | 1.00 | 17.0 / 16.4 | 0.97 |
| cfg/parse | 72.6 / 65.4 | 1.01 | 53.8 / 53.4 | 1.00 |
| cfg/validate | 44.1 / 37.6 | 0.89 | 41.3 / 35.9 | 0.86 |
| cfg/emit | 222.3 / 220.6 | 0.99 | 219.0 / 216.7 | 0.99 |
| open/parse | 89.8 / 90.6 | 0.99 | 89.5 / 88.1 | 0.99 |
| open/validate | 11.4 / 9.9 | 0.89 | 11.1 / 9.9 | 0.90 |
| open/emit | 101.5 / 103.2 | 1.02 | 100.5 / 100.7 | 1.00 |
| loans/parse | 61.9 / 64.2 | 1.04 | 58.2 / 57.7 | 0.99 |
| loans/validate | 93.8 / 60.6 | 0.65 | 104.9 / 60.1 | 0.57 |
| loans/emit | 441.2 / 446.5 | 1.01 | 277.1 / 279.2 | 1.01 |
| owners/parse | 50.1 / 50.9 | 1.03 | 35.7 / 36.8 | 1.03 |
| owners/validate | 17.3 / 17.3 | 0.92 | 15.3 / 13.3 | 0.87 |
| owners/emit | 296.3 / 298.5 | 1.00 | 176.9 / 177.9 | 1.00 |
| hostile/validate | 45.1 / 39.4 | 0.86 | 44.9 / 39.1 | 0.87 |

`terms/lex` with Clang is 1.07, 0.3 microseconds. The lexer is unchanged and GCC shows 1.01.

An earlier state of this change was slower and was corrected. Dividing the validator into files had put a call between the loop over instructions and the rules for one of them, which made validation with GCC up to 1.5 times as long. The rules now check a block at a time. The interpreter had a case for owning structs in its dispatch loop, which cost GCC 4% to 12%. It now takes the path of all rarer instructions. The proof that ranges are separate was repeated for each pair of arguments and is now made once for each call, 10 times as fast for calls with seven ranges.

### New workloads, microseconds

`parts` makes structs with two buffers, moves them through a call and replaces a member, on one side of each of 60 branches. `ranges` has 24 calls that are each lent seven neighbouring ranges of one array. `parcel` and `split` interpret the kernels of those names.

| Workload | GCC | Clang |
| --- | --- | --- |
| parts/parse | 35.6 | 35.6 |
| parts/validate | 13.2 | 13.1 |
| parts/compile | 47.7 | 47.9 |
| parts/emit | 177.5 | 176.2 |
| parts/eval | 6.0 | 5.8 |
| ranges/parse | 65.7 | 49.6 |
| ranges/validate | 76.9 | 47.0 |
| ranges/compile | 142.0 | 94.2 |
| ranges/emit | 149.3 | 144.9 |
| ranges/eval | 2.5 | 2.4 |
| parcel/eval | 2656.3 | 2939.8 |
| split/eval | 372.7 | 344.4 |

A call with seven ranges costs the validator about 3 microseconds, for the 42 comparisons of one bound with another.

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Allocations of any stage of an existing workload | unchanged | unchanged |
| Peak heap of one `compile`, small program | 197,656 B | 200,360 B |
| Peak heap of one `compile`, about 900 blocks | 349,336 B | 349,336 B |
| Peak heap of the parse step alone | 58,408 B | 61,112 B |
| Peak heap of one `evaluate`, `scan` | 595,992 B | 596,024 B |
| Peak heap of one `evaluate`, `lend` | 18,872 B | 18,888 B |
| `erydan` binary, stripped, GCC | 125,144 B | 153,816 B |
| `erydan` binary, stripped, Clang | 113,224 B | 145,992 B |
| Code section, GCC | 116,710 B | 145,032 B |
| Code section, Clang | 104,160 B | 131,046 B |

### Native execution, milliseconds

The emitted C is byte identical to that of 7bd6448 for all 40 earlier examples and kernels, so their native execution did not change and was not measured again, except for `relay` as a reference. Medians of 11 runs at `-O2`, Erydan / C / C without index checks:

| Kernel | GCC | Clang |
| --- | --- | --- |
| relay | 75.4 / 63.1 / 63.0 | 73.4 / 63.5 / 63.3 |
| parcel | 88.8 / 67.7 / 67.8 | 80.5 / 69.8 / 69.8 |
| split | 48.3 / 45.8 / 47.8 | 45.5 / 45.6 / 41.3 |

`parcel` moves a struct with two buffers into a function and back on every iteration, makes a new one on every eighth and replaces one buffer on another eighth. It takes 1.31 (GCC) and 1.15 (Clang) times as long as C that passes the same struct and records no owner, about 2.6 and 1.3 nanoseconds for each iteration. The cost is that of `relay`, once for each buffer: the entry through which a trap finds it moves along, and the budget counts it. No element is copied and nothing is allocated that the source does not ask for. `split` lends two ranges and costs what the checks of their bounds cost.

### Remaining deviations

* `small/eval` with GCC, 1.06, for the reason above.
* `parcel` and `relay` against C, for the reason above.
* The binary grew by about a quarter: owning structs in every stage, a second implementation of the separation rule in the validator and versions of the element accesses for buffers in structs.

## Resource core

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is commit 0dfe707, version 0.3. Each figure is the median of 31 fresh processes per side, alternated and pinned to one processor, and "ratio" is new over old, the median of paired ratios. One build measured against itself gave 0.998 to 1.004. The speed of the machine changes between workloads, so compare within a row only. See [how to reproduce](README.md).

### End to end, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 0.8 / 0.9 | 1.04 | 0.6 / 0.6 | 1.02 |
| small/eval | 0.07 / 0.07 | 1.01 | 0.04 / 0.04 | 0.95 |
| nested/compile | 5.6 / 5.7 | 1.02 | 5.9 / 5.8 | 1.00 |
| nested/eval | 50.1 / 51.6 | 1.03 | 48.6 / 49.2 | 1.01 |
| terms/compile | 42.2 / 43.0 | 1.03 | 50.1 / 48.2 | 0.97 |
| literal/compile | 60.1 / 58.8 | 0.98 | 59.5 / 58.0 | 0.97 |
| literal/eval | 7.1 / 7.3 | 1.00 | 6.7 / 6.7 | 1.00 |
| names/compile | 155.6 / 161.1 | 1.04 | 100.7 / 101.8 | 1.01 |
| deep/compile | 113.7 / 115.6 | 1.01 | 104.8 / 106.7 | 0.99 |
| cfg/compile | 124.6 / 129.7 | 1.03 | 180.0 / 181.0 | 1.00 |
| open/compile | 158.4 / 163.8 | 1.03 | 151.6 / 151.5 | 1.00 |
| loans/compile | 151.9 / 151.3 | 1.00 | 220.0 / 222.5 | 1.01 |
| loans/eval | 5.7 / 5.7 | 0.99 | 9.1 / 9.1 | 1.00 |
| rejected/reject | 59.8 / 59.3 | 1.00 | 84.6 / 87.7 | 1.04 |
| arith/eval | 5068.6 / 5011.4 | 0.99 | 7208.8 / 7215.6 | 1.00 |
| gcd/eval | 1823.0 / 1847.6 | 1.01 | 2827.5 / 2796.9 | 0.99 |
| primes/eval | 4489.5 / 4324.6 | 0.98 | 8385.9 / 8325.1 | 0.99 |
| collatz/eval | 7595.3 / 7916.1 | 1.03 | 11164.9 / 11061.0 | 1.00 |
| calls/eval | 3786.2 / 3792.2 | 1.01 | 4018.7 / 4068.1 | 1.01 |
| scan/eval | 4715.1 / 4798.3 | 1.02 | 4834.5 / 4803.1 | 0.99 |
| stencil/eval | 4543.6 / 4572.1 | 1.01 | 2932.5 / 2973.1 | 1.01 |
| churn/eval | 2327.8 / 2381.6 | 1.02 | 1401.2 / 1375.0 | 0.98 |
| copies/eval | 535.7 / 540.2 | 1.01 | 352.0 / 352.1 | 1.00 |
| lend/eval | 2000.5 / 2034.4 | 1.02 | 1317.2 / 1285.4 | 0.98 |

No ratio exceeds 1.04.

### Command line, milliseconds (old / new), 21 runs

| Command | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 0.81 / 0.81 | 1.00 | 0.78 / 0.79 | 1.02 |
| cli/check | 0.84 / 0.85 | 1.01 | 0.90 / 0.91 | 1.00 |
| cli/run | 0.94 / 0.92 | 0.98 | 0.92 / 0.95 | 1.02 |
| cli/build-O0 | 45.74 / 48.81 | 1.01 | 69.58 / 69.52 | 0.99 |
| cli/build-O2 | 80.04 / 76.01 | 0.98 | 82.34 / 84.02 | 1.02 |

### Stages, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/lex | 0.1 / 0.1 | 0.98 | 0.2 / 0.2 | 0.98 |
| small/parse | 2.8 / 2.8 | 1.00 | 3.0 / 3.0 | 1.01 |
| small/validate | 0.1 / 0.2 | 1.09 | 0.1 / 0.1 | 0.99 |
| small/emit | 1.3 / 1.3 | 1.00 | 1.2 / 1.2 | 1.00 |
| nested/lex | 1.3 / 1.3 | 0.99 | 2.0 / 1.8 | 0.93 |
| nested/parse | 5.9 / 6.0 | 1.02 | 6.6 / 6.7 | 0.99 |
| nested/validate | 1.5 / 1.5 | 0.98 | 1.6 / 1.5 | 0.96 |
| nested/emit | 19.2 / 19.5 | 1.01 | 19.3 / 19.5 | 1.00 |
| terms/lex | 7.5 / 7.7 | 0.99 | 5.3 / 5.6 | 1.04 |
| terms/parse | 27.8 / 27.9 | 1.00 | 31.4 / 31.4 | 1.00 |
| terms/validate | 14.8 / 16.8 | 1.14 | 18.1 / 16.9 | 0.93 |
| terms/emit | 382.2 / 382.5 | 1.00 | 548.3 / 549.7 | 0.99 |
| literal/parse | 36.8 / 35.7 | 0.97 | 34.5 / 33.9 | 1.00 |
| literal/validate | 24.6 / 24.9 | 1.01 | 27.8 / 25.5 | 0.92 |
| literal/emit | 444.7 / 462.0 | 1.01 | 426.0 / 428.9 | 1.01 |
| names/lex | 30.6 / 30.8 | 1.01 | 39.5 / 37.1 | 0.94 |
| names/parse | 140.7 / 145.9 | 1.04 | 90.7 / 91.9 | 1.01 |
| names/validate | 16.1 / 16.7 | 1.03 | 11.6 / 12.4 | 1.00 |
| names/emit | 154.9 / 155.9 | 1.01 | 98.8 / 101.4 | 1.02 |
| deep/lex | 15.9 / 15.9 | 1.00 | 10.6 / 10.5 | 0.99 |
| deep/parse | 70.5 / 70.6 | 1.00 | 40.4 / 41.4 | 1.02 |
| deep/validate | 44.6 / 46.6 | 1.04 | 31.4 / 30.5 | 0.97 |
| deep/emit | 204.6 / 204.7 | 1.00 | 203.3 / 205.7 | 1.01 |
| cfg/lex | 14.6 / 14.6 | 1.01 | 17.3 / 17.1 | 0.99 |
| cfg/parse | 64.7 / 64.4 | 0.99 | 53.5 / 54.0 | 1.01 |
| cfg/validate | 42.7 / 42.7 | 1.02 | 43.8 / 43.8 | 1.00 |
| cfg/emit | 221.6 / 222.7 | 1.00 | 330.5 / 331.3 | 1.00 |
| open/parse | 144.0 / 147.9 | 1.02 | 136.5 / 136.6 | 1.00 |
| open/validate | 16.4 / 16.8 | 1.03 | 16.3 / 16.3 | 0.99 |
| open/emit | 114.0 / 119.4 | 1.01 | 150.4 / 152.5 | 1.02 |
| loans/parse | 59.6 / 60.3 | 1.01 | 93.7 / 94.5 | 1.01 |
| loans/validate | 94.0 / 93.2 | 0.99 | 123.5 / 124.5 | 1.01 |
| loans/emit | 275.2 / 278.2 | 1.01 | 414.4 / 423.1 | 1.02 |
| hostile/validate | 43.6 / 44.7 | 1.02 | 71.2 / 69.0 | 0.98 |

### What moved by more than 5%

Two validator stages with GCC. Neither moves the compile time of its file by more than 4%.

| Workload | ratio | aligned | instructions |
| --- | --- | --- | --- |
| terms/validate | 1.14 | 1.07 | 1.03 |
| small/validate | 1.09 | 1.04 | 1.00 |

"Aligned" repeats the comparison with functions and loops aligned to 64 bytes in both builds. The added instructions are the tests for a fourth storage type and for registers that can own a buffer. Placement of the code explains about half of the rest. What remains of `terms/validate`, below 1 microsecond, was not attributed. The whole difference is 2 microseconds for the largest expression a file can hold. Clang is faster than before on the same input.

An earlier state of this change was slower and was corrected: the validator tested every instruction for REFILL, and the parser compared sets of owners at the end of each block even when a file has none. `cfg/parse` and `rejected/reject` then executed 4% to 5% more instructions with Clang. They now execute 2% more, and no more than before with GCC.

### New workloads, microseconds

`owners` passes a buffer through a call on one side of each of 100 branches. `relay` interprets the kernel of that name.

| Workload | GCC | Clang |
| --- | --- | --- |
| owners/parse | 35.7 | 37.3 |
| owners/validate | 24.0 | 16.0 |
| owners/compile | 80.4 | 50.2 |
| owners/emit | 176.2 | 180.1 |
| owners/eval | 4.1 | 4.7 |
| relay/eval | 1338.4 | 1576.5 |

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Allocations of any stage of an existing workload | unchanged | unchanged |
| Peak heap of one `compile`, small program | 193,240 B | 197,656 B |
| Peak heap of one `compile`, about 900 blocks | 349,336 B | 349,336 B |
| Peak heap of the parse step alone | 53,992 B | 58,408 B |
| Peak heap of one `evaluate`, `scan` | 595,992 B | 595,992 B |
| Peak heap of one `evaluate`, `lend` | 18,856 B | 18,872 B |
| `erydan` binary, stripped, GCC | 116,952 B | 125,144 B |
| `erydan` binary, stripped, Clang | 105,032 B | 113,224 B |
| Code section, GCC | 103,647 B | 116,710 B |
| Code section, Clang | 92,487 B | 104,160 B |

The parser holds a fixed table of owners, bounded by the atom limit.

### Native execution, milliseconds

The emitted C is byte identical to that of 0dfe707 for all 35 earlier examples and kernels, so their native execution did not change. Medians of 11 runs at `-O2`, Erydan / C / C without index checks:

| Kernel | GCC | Clang |
| --- | --- | --- |
| mix | 131.1 / 132.6 / – | 140.0 / 146.6 / – |
| gcd | 99.5 / 99.1 / – | 84.1 / 85.4 / – |
| primes | 240.0 / 240.0 / – | 293.6 / 292.2 / – |
| collatz | 57.5 / 57.6 / – | 60.7 / 59.7 / – |
| scan | 352.1 / 347.8 / 349.7 | 355.9 / 355.7 / 355.8 |
| stencil | 229.0 / 228.9 / 229.2 | 312.8 / 314.8 / 313.1 |
| churn | 81.9 / 71.9 / 81.0 | 62.2 / 58.4 / 58.4 |
| lend | 63.0 / 66.0 / 66.5 | 54.6 / 55.2 / 54.8 |
| relay | 76.2 / 63.9 / 75.2 | 74.2 / 65.3 / 64.1 |

`relay` moves a buffer into a function and back on every iteration. It was repeated with 41 alternating runs of 40 million iterations. Its counterpart in C passes a struct of pointer and length and keeps no record of who owns what. The paired ratio is 1.20 with GCC and 1.16 with Clang, with 14% and 8% more instructions, about 1 nanosecond for each iteration. The difference is the table through which a trap finds the buffers it must release, and the count of live elements and allocations that the budget needs.

### Remaining deviations

* `terms/validate` with GCC is 1.14 times the old time. Three points are added instructions, about half of the rest is placement, and the remainder, below 1 microsecond, has no explanation yet. The file as a whole compiles within 3%.
* `small/validate` with GCC is 1.09 with equal instruction counts, about 10 nanoseconds.
* `relay` costs 1.20 (GCC) and 1.16 (Clang) times its counterpart in C, for the reasons above.
* `churn` with GCC took 1.14 times its counterpart, and as long as the counterpart without index checks. Version 0.3 recorded 1.08 in a repeated measurement. The emitted C is the same as then, so this is not a change of this version. It was not repeated here.

## Inference and ownership

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is the Type & Data Core, version 0.2, before inference and loans. Each figure is the median of 31 fresh processes per side, alternated and pinned to one processor. "Ratio" is new over old, the median of paired ratios. The machine was noisy: single medians moved by up to 40% between sessions and running one build against itself gave ratios from 0.94 to 1.05. See [how to reproduce](README.md).

### Compilation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 0.5 / 0.5 | 1.03 | 0.5 / 0.5 | 0.98 |
| nested/compile | 7.6 / 8.0 | 1.05 | 6.2 / 6.5 | 1.05 |
| terms/compile | 49.9 / 41.6 | 0.97 | 48.3 / 48.3 | 1.00 |
| literal/compile | 57.4 / 60.0 | 1.04 | 84.7 / 85.4 | 1.01 |
| names/compile | 96.0 / 97.0 | 1.01 | 100.0 / 101.7 | 1.02 |
| deep/compile | 122.5 / 128.3 | 1.05 | 87.1 / 93.0 | 1.04 |
| cfg/compile | 179.2 / 186.3 | 1.03 | 179.3 / 185.1 | 1.03 |
| rejected/reject | 62.7 / 65.7 | 1.03 | 78.0 / 79.6 | 1.04 |

### Stages, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/lex | 0.1 / 0.1 | 1.05 | 0.1 / 0.1 | 1.05 |
| nested/lex | 1.4 / 1.3 | 0.97 | 1.7 / 2.0 | 1.10 |
| terms/lex | 9.8 / 10.7 | 1.06 | 5.8 / 5.6 | 0.96 |
| names/lex | 34.6 / 30.2 | 0.87 | 32.3 / 39.4 | 1.22 |
| deep/lex | 13.0 / 9.8 | 0.96 | 10.6 / 10.8 | 1.03 |
| cfg/lex | 20.0 / 19.9 | 0.99 | 17.0 / 17.9 | 1.05 |
| small/parse | 2.7 / 2.8 | 1.01 | 2.6 / 2.7 | 1.01 |
| nested/parse | 5.9 / 6.0 | 1.01 | 6.2 / 6.4 | 1.05 |
| terms/parse | 28.9 / 28.3 | 0.98 | 31.5 / 31.5 | 1.00 |
| names/parse | 87.7 / 87.3 | 0.99 | 89.0 / 91.6 | 1.02 |
| deep/parse | 45.3 / 47.2 | 1.04 | 52.7 / 53.0 | 1.02 |
| cfg/parse | 89.9 / 93.7 | 1.05 | 56.5 / 58.2 | 1.03 |
| literal/parse | 36.1 / 36.8 | 1.01 | 34.5 / 34.3 | 0.99 |
| small/validate | 0.1 / 0.1 | 1.09 | 0.1 / 0.1 | 1.05 |
| nested/validate | 1.8 / 2.1 | 1.15 | 1.8 / 1.8 | 1.04 |
| terms/validate | 18.2 / 16.7 | 0.96 | 18.2 / 18.2 | 1.00 |
| names/validate | 9.0 / 10.3 | 1.14 | 11.8 / 11.4 | 0.96 |
| deep/validate | 38.3 / 39.3 | 1.05 | 36.0 / 40.1 | 1.09 |
| cfg/validate | 42.8 / 45.3 | 1.06 | 41.1 / 45.0 | 1.08 |
| literal/validate | 23.2 / 24.9 | 1.07 | 26.2 / 29.1 | 1.10 |
| hostile/validate | 50.7 / 48.8 | 1.02 | 47.5 / 51.5 | 1.07 |
| small/emit | 0.9 / 0.9 | 1.00 | 0.9 / 0.9 | 1.01 |
| nested/emit | 27.1 / 28.3 | 1.02 | 20.1 / 20.4 | 1.03 |
| terms/emit | 392.3 / 403.0 | 1.00 | 381.6 / 383.9 | 1.00 |
| names/emit | 166.4 / 163.2 | 0.99 | 101.0 / 102.6 | 1.02 |
| deep/emit | 215.8 / 230.8 | 1.01 | 273.2 / 272.7 | 0.97 |
| cfg/emit | 232.4 / 240.3 | 1.00 | 343.7 / 335.6 | 1.00 |

### Interpretation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/eval | 0.05 / 0.06 | 1.09 | 0.04 / 0.05 | 1.05 |
| nested/eval | 71.4 / 69.3 | 0.97 | 52.4 / 52.0 | 1.02 |
| literal/eval | 7.0 / 7.0 | 1.00 | 7.1 / 7.1 | 0.98 |
| arith/eval | 5384 / 5203 | 0.96 | 6208 / 6181 | 1.00 |
| gcd/eval | 1985 / 1836 | 0.95 | 2403 / 2413 | 1.01 |
| primes/eval | 5700 / 5521 | 0.97 | 7514 / 7525 | 1.00 |
| collatz/eval | 9363 / 8510 | 0.92 | 9798 / 9841 | 1.00 |
| calls/eval | 3786 / 3763 | 1.01 | 4000 / 4039 | 1.01 |
| scan/eval | 5319 / 4982 | 0.92 | 5142 / 5222 | 1.00 |
| stencil/eval | 3587 / 3102 | 0.90 | 3610 / 3642 | 1.00 |
| churn/eval | 1719 / 1686 | 0.92 | 1767 / 1776 | 1.00 |
| copies/eval | 456 / 379 | 0.92 | 372 / 402 | 1.03 |

### What moved by more than 5%

Compilation as a whole stayed within 5%, with `nested/compile` on that bound (1.05, 0.4 microseconds with GCC). Interpretation of every kernel stayed within 5% or got faster. Single stages exceeded it. Two further measurements separate added work from the position of machine code: exact instruction counts, and the same comparison with functions and loops aligned to 64 bytes in both builds.

| Workload | compiler | ratio | aligned | instructions |
| --- | --- | --- | --- | --- |
| names/validate | GCC | 1.14 | 1.08 | 1.02 |
| nested/validate | GCC | 1.15 | 1.08 | 1.07 |
| small/validate | GCC | 1.09 | 1.06 | not counted |
| literal/validate | GCC | 1.07 | 1.02 | 1.00 |
| cfg/validate | GCC | 1.06 | 1.02 | 1.06 |
| deep/validate | GCC | 1.05 | 1.03 | 1.09 |
| literal/validate | Clang | 1.10 | 0.94 | 0.85 |
| deep/validate | Clang | 1.09 | 1.05 | 1.04 |
| cfg/validate | Clang | 1.08 | 1.01 | 1.04 |
| hostile/validate | Clang | 1.07 | 1.01 | not counted |
| names/lex | Clang | 1.22 | 0.99 | same source |
| nested/lex | Clang | 1.10 | 1.01 | same source |
| small/lex, cfg/lex | Clang | 1.05, 1.06 | 1.01, 1.00 | same source |
| terms/lex | GCC | 1.06 | 1.03 | same source |
| small/eval | GCC | 1.09 | 1.00 | 1.00 |

* The lexer did not change, so its ratios are placement alone. The same holds for `small/eval`, 52 to 58 ns.
* `validate` with GCC executes up to 9% more instructions. The added work is the rules for loans: a third storage type wherever storage is told from scalars, and an inspection of calls and writes through loans. It amounted to at most 3 microseconds in any file measured. What is left of `names/validate` after alignment, less than 1 microsecond, was not attributed.
* `validate` with Clang executes fewer instructions than before on most inputs, because the two passes over a block now share one walk with a short path for instructions that only define a register.

Instruction counts for the whole of `compile` changed by -8% to +4% on the same inputs. Interpreter counts changed by less than 1% for `small`, `scan`, `calls`, examples/types/records.ery and crc32.ery.

### New workloads, microseconds

`open` is `names` without a type in any function header. Compiling it executes as many instructions as compiling `names`, within 1% (1,761,479 and 1,760,453 with GCC), so inference costs next to nothing there. `loans` passes exclusive loans through many calls. `lend` interprets the kernel of that name.

| Workload | GCC | Clang |
| --- | --- | --- |
| open/parse | 153.2 | 90.8 |
| open/validate | 16.9 | 12.9 |
| open/compile | 101.9 | 102.2 |
| loans/parse | 93.0 | 101.3 |
| loans/validate | 107.5 | 129.6 |
| loans/compile | 206.7 | 223.2 |
| loans/eval | 10.6 | 8.9 |
| lend/eval | 2434.8 | 2302.0 |

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Peak heap of one `compile`, small program | 190,504 B | 193,240 B |
| Peak heap of one `compile`, about 900 blocks | 349,336 B | 349,336 B |
| Peak heap of the parse step alone | 51,256 B | 53,992 B |
| Peak heap of one `evaluate` | unchanged | unchanged |
| `erydan` binary, stripped, GCC | 100,568 B | 116,952 B |
| `erydan` binary, stripped, Clang | 88,632 B | 105,032 B |
| Code section, GCC | 90,683 B | 103,647 B |
| Code section, Clang | 79,299 B | 92,487 B |

The parse step holds the fixed table of unknown types and the marks of finished arguments. No allocation was added to any stage. The binary grew by 16% to 19%: the inference code, the validator rules for loans and inspection v2.

### Native execution, milliseconds

The emitted C is byte identical to the old build's for all 30 examples and kernels that existed, so their native execution did not change. Medians of 11 runs in this session, at `-O2`, Erydan / C / C without index checks:

| Kernel | GCC | Clang |
| --- | --- | --- |
| mix | 152.1 / 153.4 / – | 137.5 / 147.5 / – |
| gcd | 105.2 / 105.3 / – | 80.6 / 80.0 / – |
| primes | 250.6 / 248.2 / – | 296.2 / 299.4 / – |
| collatz | 78.1 / 78.3 / – | 79.6 / 78.7 / – |
| scan | 352.8 / 352.7 / 363.8 | 371.4 / 365.3 / 363.5 |
| stencil | 280.1 / 282.3 / 275.9 | 345.7 / 369.1 / 356.5 |
| churn | 72.2 / 62.4 / 61.7 | 60.8 / 59.3 / 59.5 |
| lend | 60.8 / 61.1 / 61.2 | 96.8 / 73.3 / 96.5 |

The machine switched between two speeds during the last kernels, so `churn` and `lend` were repeated with 41 alternating runs. `lend` writes 61 million elements through exclusive loans at the speed of its checked C counterpart: paired ratio 1.00 with both compilers, and instruction counts that differ by less than 0.01%. `churn` was 1.08 with GCC and 1.03 with Clang, with 8% and 4% more instructions than its counterpart. Its emitted C did not change with this version.

### Command line, milliseconds (old / new), GCC build, 21 runs

| Command | Time | ratio |
| --- | --- | --- |
| cli/version | 0.82 / 0.84 | 1.03 |
| cli/check | 0.90 / 0.91 | 1.02 |
| cli/run | 0.96 / 1.07 | 1.03 |
| cli/build-O0 | 48.5 / 47.7 | 0.98 |
| cli/build-O2 | 59.9 / 61.2 | 1.01 |

## Type & Data Core

Host and target: Ubuntu 24 x86_64. GCC and Clang, Release builds, one machine, one session. "Old" is the accelerated tree before typed values, "new" the tree with them. Method: the median of 31 fresh processes per side, alternated and pinned to one processor; 41 for commands. "Ratio" is new over old, the median of paired ratios. Running the old GCC build against itself gave ratios from 0.99 to 1.04, most within 0.01. See [how to reproduce](README.md).

### Lexing, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/lex | 0.1 / 0.1 | 0.74 | 0.2 / 0.1 | 0.70 |
| nested/lex | 1.9 / 1.5 | 0.80 | 2.9 / 2.2 | 0.76 |
| terms/lex | 11.8 / 10.1 | 0.81 | 12.4 / 8.4 | 0.67 |
| names/lex | 54.9 / 41.3 | 0.73 | 43.2 / 33.9 | 0.80 |
| deep/lex | 19.9 / 17.5 | 0.88 | 14.9 / 10.3 | 0.69 |
| cfg/lex | 35.5 / 21.2 | 0.73 | 23.8 / 16.4 | 0.69 |

### Parsing with name resolution and lowering, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/parse | 2.6 / 2.7 | 1.04 | 3.2 / 3.4 | 1.06 |
| nested/parse | 6.9 / 6.8 | 0.98 | 6.3 / 6.0 | 0.94 |
| terms/parse | 36.0 / 33.4 | 0.95 | 31.5 / 33.3 | 1.05 |
| literal/parse | 45.2 / 41.2 | 0.90 | 38.7 / 35.1 | 0.90 |
| names/parse | 116.9 / 111.9 | 0.94 | 148.1 / 138.3 | 0.93 |
| deep/parse | 72.1 / 70.4 | 0.97 | 66.7 / 59.5 | 0.91 |
| cfg/parse | 68.8 / 64.8 | 0.94 | 59.4 / 52.6 | 0.89 |

### Validation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/validate | 0.1 / 0.1 | 0.99 | 0.2 / 0.2 | 1.03 |
| nested/validate | 1.8 / 1.7 | 0.93 | 2.4 / 2.6 | 1.07 |
| terms/validate | 32.6 / 26.6 | 0.82 | 18.0 / 19.7 | 1.09 |
| literal/validate | 43.8 / 37.3 | 0.84 | 26.2 / 27.1 | 1.03 |
| names/validate | 12.9 / 11.4 | 0.85 | 17.7 / 17.5 | 0.99 |
| deep/validate | 30.6 / 30.1 | 0.98 | 28.7 / 29.2 | 1.02 |
| cfg/validate | 56.0 / 52.9 | 0.96 | 49.1 / 41.7 | 0.99 |
| hostile/validate | 43.1 / 43.4 | 1.00 | 43.6 / 45.1 | 1.03 |

### Compilation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/compile | 0.5 / 0.5 | 0.97 | 0.8 / 0.8 | 0.99 |
| nested/compile | 5.9 / 5.5 | 0.94 | 10.4 / 10.0 | 0.96 |
| terms/compile | 72.0 / 65.3 | 0.91 | 49.9 / 52.0 | 1.05 |
| literal/compile | 97.3 / 84.3 | 0.86 | 63.0 / 60.4 | 0.96 |
| names/compile | 164.1 / 154.3 | 0.94 | 166.5 / 155.8 | 0.94 |
| deep/compile | 135.1 / 115.5 | 0.84 | 82.3 / 67.6 | 0.82 |
| cfg/compile | 128.4 / 124.4 | 0.98 | 186.1 / 177.5 | 0.95 |

### C emission, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/emit | 0.9 / 0.9 | 1.03 | 1.3 / 1.3 | 1.02 |
| nested/emit | 30.2 / 31.0 | 1.02 | 28.9 / 29.3 | 1.02 |
| terms/emit | 620.4 / 628.2 | 1.01 | 465.7 / 460.2 | 1.01 |
| literal/emit | 512.5 / 526.3 | 1.01 | 430.7 / 434.0 | 1.00 |
| names/emit | 144.6 / 149.2 | 1.03 | 151.3 / 155.9 | 1.03 |
| deep/emit | 211.9 / 213.8 | 1.01 | 201.5 / 204.2 | 1.01 |
| cfg/emit | 223.1 / 223.6 | 1.00 | 356.5 / 361.5 | 1.01 |

### Interpretation, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| small/eval | 0.049 / 0.057 | 1.17 | 0.061 / 0.067 | 1.10 |
| nested/eval | 76.6 / 82.5 | 1.07 | 75.1 / 78.9 | 1.03 |
| literal/eval | 6.4 / 7.7 | 1.20 | 5.6 / 6.8 | 1.21 |
| arith/eval | 5754.3 / 5658.4 | 0.98 | 6033.0 / 6149.4 | 1.02 |
| gcd/eval | 1997.3 / 2035.8 | 1.01 | 2299.9 / 2375.4 | 1.03 |
| primes/eval | 6317.4 / 6600.4 | 1.04 | 7350.3 / 7592.3 | 1.03 |
| collatz/eval | 10579.6 / 11055.3 | 1.01 | 9685.7 / 10022.4 | 1.04 |
| calls/eval | 3653.5 / 3949.5 | 1.08 | 5478.3 / 5929.8 | 1.06 |
| scan/eval | 5376.6 / 5611.5 | 1.04 | 4680.4 / 4898.8 | 1.04 |
| stencil/eval | 3372.1 / 3469.0 | 1.03 | 2885.8 / 2908.0 | 1.01 |
| churn/eval | 1585.4 / 1632.7 | 1.04 | 1373.0 / 1413.8 | 1.03 |
| copies/eval | 506.2 / 441.5 | 1.05 | 339.1 / 351.1 | 1.04 |

### Rejection, microseconds (old / new)

| Workload | GCC | ratio | Clang | ratio |
| --- | --- | --- | --- | --- |
| rejected/reject | 117.9 / 101.8 | 0.86 | 106.0 / 84.9 | 0.80 |

Lexing, emission, compilation and rejection stayed within 5%, apart from one row below. These cases exceeded it, and noise does not explain them. The target of no regression beyond 5% is therefore not met for the interpreter, nor for a few Clang front-end cases.

| Case | GCC | Clang | Cause |
| --- | --- | --- | --- |
| `literal/eval` | 1.20 | 1.21 | frame setup now classifies every instruction, about 1.3 microseconds for some 3,000 |
| `small/eval` | 1.17 | 1.10 | the same setup, 6 to 8 nanoseconds |
| `calls/eval` | 1.08 | 1.07 | calls and returns test for struct values |
| `nested/eval` | 1.07 | 1.03 | not isolated |
| `copies/eval` | 1.05 | 1.04 | not isolated |
| `terms/validate` | 0.82 | 1.09 | added type checks, with Clang only |
| `nested/validate` | 0.93 | 1.07 | the same |
| `small/parse` | 1.04 | 1.06 | not isolated |
| `terms/compile` | 0.91 | 1.05 | added type checks, with Clang only |

### Command line, milliseconds (old / new)

| Command | GCC build | ratio | Clang build | ratio |
| --- | --- | --- | --- | --- |
| cli/version | 0.86 / 0.86 | 0.99 | 0.82 / 0.83 | 1.01 |
| cli/check | 0.93 / 0.92 | 1.01 | 1.19 / 1.22 | 1.03 |
| cli/run | 0.99 / 0.98 | 0.99 | 1.29 / 1.29 | 1.00 |
| cli/build-O0 | 38.44 / 38.22 | 0.99 | 51.61 / 51.84 | 1.00 |
| cli/build-O2 | 63.55 / 63.51 | 1.00 | 75.84 / 76.03 | 1.00 |

### Native execution

For programs that use no new feature the emitted C is byte for byte unchanged, so native execution of them cannot differ. This was checked by comparing emitted C across 65,929 accepted mutants of the existing programs. Linked sizes of the kernels are unchanged.

### Memory and size

| Measure | Old | New |
| --- | --- | --- |
| Peak heap of one `compile`, small program | 175,584 B | 190,504 B |
| Peak heap of one `compile`, about 900 blocks | 339,920 B | 349,336 B |
| Peak heap of the parse step alone | 45,752 B | 51,256 B |
| Peak heap of one `evaluate`, `calls` | 936 B | 984 B |
| Peak heap of one `evaluate`, `literal` | 87,720 B | 90,808 B |
| `erydan` binary, stripped, GCC | 67,800 B | 100,568 B |
| `erydan` binary, stripped, Clang | 59,952 B | 88,632 B |
| Code section, GCC | 53,354 B | 90,059 B |
| Code section, Clang | 46,412 B | 78,771 B |

Allocation counts are unchanged, and peak resident memory of the measured stages fell slightly. The binary grew by about half, and its code section by about 70%, because the lexer, parser, validator, interpreter and emitter each handle nine integer types, typed storage, structs and enums, and layout is new.

A typed buffer or array takes its element width per element, rounded up to eight bytes per allocation, so 1,048,576 `u8` elements take 1 MiB where `u64` elements take 8 MiB. The allocation-failure test asserts this bound for the interpreter.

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
