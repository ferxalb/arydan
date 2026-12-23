# Recorded results

Host and target: macOS 26 x86_64. Apple Clang, Release build of Erydan, warm cache. One machine, one session. Treat differences of a few percent with caution and do not generalize to other hosts.

Every process timing includes a spawn floor of about 53 ms on this host, shown by `/usr/bin/true`. It is not subtracted. `erydan check` is indistinguishable from that floor. In-process compilation (parse, lower, validate) takes 0.02 to 0.08 ms.

| Kernel | Run O0: Erydan / C (ms) | Run O2: Erydan / C (ms) | Artifact O2: Erydan / C (bytes) |
| --- | --- | --- | --- |
| mix | 890.5 / 860.6 | 187.7 / 189.9 | 8720 / 8656 |
| gcd | 319.6 / 306.9 | 195.0 / 196.0 | 8744 / 8680 |
| primes | 1605.2 / 1491.3 | 433.0 / 433.2 | 8640 / 8592 |
| collatz | 788.7 / 774.7 | 137.9 / 139.2 | 8720 / 8656 |

Medians of 11 runs. At `-O2` the two are within 1.2% on these kernels. At `-O0`, which is what `erydan build` ships, emitted code was 2% to 8% slower. The emitter keeps every value in its own zero-initialized local, which is a plausible cause that was not isolated.

`erydan build` took 362 to 379 ms against about 300 to 315 ms for compiling the C counterpart alone, about one spawn floor more. Peak RSS was about 32 to 34 MiB for compiler drivers and 1.7 to 1.8 MiB for kernels and for `erydan check`.

## Raw output

```text
process floor, included in every process timing below
  /usr/bin/true          raw ms: 52.6 51.8 53.1 53.5 53.8 53.5 52.9 52.6 52.9 53.3 53.0
                         median 53.0 ms, min 51.8, max 53.8, peak RSS 1.7 MiB

mix: n=20000000 seed=12345, source 379 B erydan, 349 B C
  compile, in process    mean 0.037 ms over 200
  erydan check           raw ms: 52.7 54.8 53.4 54.2 53.5
                         median 53.5 ms, min 52.7, max 54.8, peak RSS 1.7 MiB
  erydan build (O0)      raw ms: 365.6 359.2 379.9 372.0 440.4
                         median 372.0 ms, min 359.2, max 440.4, peak RSS 32.3 MiB
  erydan build artifact  8560 B
 -O0, result 3579140289128290
  compile erydan C       raw ms: 332.0 312.8 309.5 315.2 415.9
                         median 315.2 ms, min 309.5, max 415.9, peak RSS 32.2 MiB
  compile baseline C     raw ms: 314.2 314.2 306.5 315.5 308.8
                         median 314.2 ms, min 306.5, max 315.5, peak RSS 32.1 MiB
  run erydan             raw ms: 882.4 889.8 893.2 890.5 887.5 904.9 880.6 879.8 892.6 1080.9 980.9
                         median 890.5 ms, min 879.8, max 1080.9, peak RSS 1.7 MiB
  run baseline           raw ms: 859.9 854.9 856.8 860.6 858.2 946.4 860.7 856.0 863.4 864.6 973.5
                         median 860.6 ms, min 854.9, max 973.5, peak RSS 1.7 MiB
  artifact               erydan 8648 B, baseline 8696 B
 -O2, result 3579140289128290
  compile erydan C       raw ms: 355.5 315.2 324.0 339.8 327.3
                         median 327.3 ms, min 315.2, max 355.5, peak RSS 34.4 MiB
  compile baseline C     raw ms: 314.6 334.0 343.4 325.7 328.3
                         median 328.3 ms, min 314.6, max 343.4, peak RSS 34.2 MiB
  run erydan             raw ms: 190.4 188.7 241.4 188.5 187.4 185.4 186.6 186.8 187.6 187.7 188.1
                         median 187.7 ms, min 185.4, max 241.4, peak RSS 1.7 MiB
  run baseline           raw ms: 189.8 188.6 190.1 187.5 242.2 187.8 187.6 190.3 191.6 189.9 190.0
                         median 189.9 ms, min 187.5, max 242.2, peak RSS 1.7 MiB
  artifact               erydan 8720 B, baseline 8656 B

gcd: n=1500000 seed=7919, source 380 B erydan, 380 B C
  compile, in process    mean 0.030 ms over 200
  erydan check           raw ms: 59.1 55.3 54.4 55.6 54.0
                         median 55.3 ms, min 54.0, max 59.1, peak RSS 1.8 MiB
  erydan build (O0)      raw ms: 377.5 457.0 379.2 370.3 367.1
                         median 377.5 ms, min 367.1, max 457.0, peak RSS 32.2 MiB
  erydan build artifact  8584 B
 -O0, result 2500002
  compile erydan C       raw ms: 311.6 311.2 308.4 317.7 332.0
                         median 311.6 ms, min 308.4, max 332.0, peak RSS 32.1 MiB
  compile baseline C     raw ms: 311.8 303.8 306.3 309.5 319.6
                         median 309.5 ms, min 303.8, max 319.6, peak RSS 32.2 MiB
  run erydan             raw ms: 322.3 407.0 321.7 319.3 320.8 319.6 318.9 319.7 319.0 319.0 319.0
                         median 319.6 ms, min 318.9, max 407.0, peak RSS 1.7 MiB
  run baseline           raw ms: 311.9 312.7 312.5 307.5 306.3 306.9 305.8 306.3 306.2 306.7 307.1
                         median 306.9 ms, min 305.8, max 312.7, peak RSS 1.7 MiB
  artifact               erydan 8680 B, baseline 8696 B
 -O2, result 2500002
  compile erydan C       raw ms: 312.1 312.3 313.7 315.0 311.3
                         median 312.3 ms, min 311.3, max 315.0, peak RSS 33.6 MiB
  compile baseline C     raw ms: 361.9 314.0 312.6 313.1 313.2
                         median 313.2 ms, min 312.6, max 361.9, peak RSS 33.7 MiB
  run erydan             raw ms: 195.2 253.6 258.2 195.0 195.9 194.4 194.9 194.5 195.1 194.5 195.0
                         median 195.0 ms, min 194.4, max 258.2, peak RSS 1.7 MiB
  run baseline           raw ms: 195.4 196.0 195.4 196.3 196.0 196.3 196.0 196.1 195.5 197.0 196.0
                         median 196.0 ms, min 195.4, max 197.0, peak RSS 1.7 MiB
  artifact               erydan 8744 B, baseline 8680 B

primes: n=2000000 seed=1, source 473 B erydan, 503 B C
  compile, in process    mean 0.033 ms over 200
  erydan check           raw ms: 52.3 52.2 52.4 53.5 53.7
                         median 52.4 ms, min 52.2, max 53.7, peak RSS 1.7 MiB
  erydan build (O0)      raw ms: 355.7 361.3 366.1 364.4 362.0
                         median 362.0 ms, min 355.7, max 366.1, peak RSS 32.3 MiB
  erydan build artifact  8584 B
 -O0, result 148932
  compile erydan C       raw ms: 300.1 297.9 299.9 301.6 299.1
                         median 299.9 ms, min 297.9, max 301.6, peak RSS 32.0 MiB
  compile baseline C     raw ms: 301.0 298.6 298.3 299.7 302.8
                         median 299.7 ms, min 298.3, max 302.8, peak RSS 32.3 MiB
  run erydan             raw ms: 1606.0 1606.0 1605.8 1604.5 1604.2 1603.7 1604.4 1605.6 1605.2 1604.1 1652.6
                         median 1605.2 ms, min 1603.7, max 1652.6, peak RSS 1.7 MiB
  run baseline           raw ms: 1492.7 1494.1 1495.5 1490.1 1490.6 1491.3 1490.4 1491.3 1492.2 1490.4 1490.2
                         median 1491.3 ms, min 1490.1, max 1495.5, peak RSS 1.7 MiB
  artifact               erydan 8680 B, baseline 8696 B
 -O2, result 148932
  compile erydan C       raw ms: 316.5 317.3 317.2 316.2 317.0
                         median 317.0 ms, min 316.2, max 317.3, peak RSS 33.9 MiB
  compile baseline C     raw ms: 316.2 312.0 312.2 311.4 313.5
                         median 312.2 ms, min 311.4, max 316.2, peak RSS 33.4 MiB
  run erydan             raw ms: 431.7 433.1 433.1 484.1 433.0 432.6 433.0 433.0 432.8 437.2 434.8
                         median 433.0 ms, min 431.7, max 484.1, peak RSS 1.7 MiB
  run baseline           raw ms: 433.1 432.8 432.2 487.3 433.2 433.2 432.5 433.2 432.4 450.4 442.1
                         median 433.2 ms, min 432.2, max 487.3, peak RSS 1.7 MiB
  artifact               erydan 8640 B, baseline 8592 B

collatz: n=300000 seed=1, source 419 B erydan, 410 B C
  compile, in process    mean 0.030 ms over 200
  erydan check           raw ms: 52.8 55.0 55.6 54.2 54.9
                         median 54.9 ms, min 52.8, max 55.6, peak RSS 1.7 MiB
  erydan build (O0)      raw ms: 382.0 378.9 372.8 460.1 373.4
                         median 378.9 ms, min 372.8, max 460.1, peak RSS 32.2 MiB
  erydan build artifact  8560 B
 -O0, result 442
  compile erydan C       raw ms: 311.9 315.9 316.6 307.4 307.7
                         median 311.9 ms, min 307.4, max 316.6, peak RSS 32.1 MiB
  compile baseline C     raw ms: 313.5 307.4 310.6 334.3 304.0
                         median 310.6 ms, min 304.0, max 334.3, peak RSS 32.1 MiB
  run erydan             raw ms: 845.8 786.9 782.4 782.9 788.7 788.0 879.5 807.0 805.1 794.3 788.2
                         median 788.7 ms, min 782.4, max 879.5, peak RSS 1.7 MiB
  run baseline           raw ms: 773.1 772.6 769.1 768.5 770.7 774.7 781.2 784.0 788.5 863.9 779.0
                         median 774.7 ms, min 768.5, max 863.9, peak RSS 1.7 MiB
  artifact               erydan 8648 B, baseline 8696 B
 -O2, result 442
  compile erydan C       raw ms: 316.7 311.8 313.3 358.2 312.8
                         median 313.3 ms, min 311.8, max 358.2, peak RSS 33.6 MiB
  compile baseline C     raw ms: 314.6 314.0 314.6 313.9 312.4
                         median 314.0 ms, min 312.4, max 314.6, peak RSS 33.5 MiB
  run erydan             raw ms: 138.0 137.9 137.8 138.5 137.7 137.4 138.1 137.7 137.9 136.9 204.3
                         median 137.9 ms, min 136.9, max 204.3, peak RSS 1.7 MiB
  run baseline           raw ms: 139.9 140.2 139.2 138.4 139.0 137.6 139.3 138.7 196.9 139.7 137.6
                         median 139.2 ms, min 137.6, max 196.9, peak RSS 1.7 MiB
  artifact               erydan 8720 B, baseline 8656 B

check, 1 terms
  compile, in process    mean 0.024 ms over 200
  erydan check           raw ms: 52.8 52.9 52.4 52.5 52.6 52.7 52.5 52.5 53.0 52.2 52.8
                         median 52.6 ms, min 52.2, max 53.0, peak RSS 1.7 MiB

check, 32 terms
  compile, in process    mean 0.025 ms over 200
  erydan check           raw ms: 52.2 53.4 53.1 52.6 52.5 52.7 52.8 52.8 52.8 52.8 52.4
                         median 52.8 ms, min 52.2, max 53.4, peak RSS 1.7 MiB

check, 1024 terms
  compile, in process    mean 0.082 ms over 200
  erydan check           raw ms: 52.6 52.5 52.9 52.8 52.3 53.1 52.8 52.0 53.3 52.4 52.7
                         median 52.7 ms, min 52.0, max 53.3, peak RSS 1.8 MiB
```
