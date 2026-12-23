# Erydan · Type & Data Core

Experimental systems language with a C17 compiler, validated EryIR, reference interpreter and C-mediated native compilation. A hosted C17 toolchain and CMake 4.5+ suffice. Native builds currently use a POSIX driver. See [qualification status](HANDOFF.md).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
build/erydan --version
build/erydan check examples/calculate.ery --json
build/erydan inspect examples/calculate.ery --json
build/erydan run examples/calculate.ery --json
build/erydan build examples/calculate.ery --backend c --out program
./program
```

The language has the integers `u8` to `u64` and `i8` to `i64`, `bool`, structs and enums, checked and wrapping arithmetic, bitwise operators and shifts, checked conversions, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, typed fixed arrays, region-owned typed buffers and read-only slices ([semantics](docs/language/semantics.md), [memory](docs/language/memory.md)):

```sh
build/erydan run examples/primes.ery --json
```

[Examples](examples/) cover Fibonacci, GCD, factorial, primality and nested loops. [Memory examples](examples/memory/) cover checksums, search, reversal, prefix sums, histograms, nested regions and sliding windows. [Type examples](examples/types/) cover CRC-32, header decoding with explicit byte order, signed arithmetic, conversions, typed buffers, structs by value, records with enums and packed bytes.

```
struct Header { kind: u8, length: u16 }
fn parse(b: u8[]) -> Header {
  Header { kind: b[0], length: cast(u16, b[1]) << 8 | cast(u16, b[2]) }
}
fn main() -> u64 {
  let bytes = [7u8, 1u8, 2u8]
  let h = parse(bytes[..])
  cast(u64, h.length) * 1000 + cast(u64, h.kind)
}
```

Windows is experimental: the interpreter and checks are built there, and there is no native driver.

Native builds use `-O2`. Add `--opt 0` for a debugging build, and `--json` to print the [build record](schemas/build.v1.json).

Use a fresh output path. The example prints 42. Run returns a decimal string in [JSON v1](schemas/run.v1.json). Check and inspect never execute. Native stdout is one decimal line on success, `E401 start end` on an unrepresentable arithmetic result, `E402` on a zero divisor, `E403` and `E404` on a bad index or slice, `E405` when the region budget is exhausted, `E406` when the host has no memory, `E407` on an unrepresentable conversion, `E408` on a shift count out of range and `E409` on an invalid enum discriminant. The interpreter stops after a fixed budget with `E003`. Native programs have no budget. Status 0 means success, 1 rejection, tool failure or trap, 2 CLI usage or input I/O failure. The result is independent of exit-code width.

Read the [grammar](docs/language/grammar.md), [architecture](docs/architecture.md), [semantics](docs/language/semantics.md), [development guide](DEVELOPMENT.md), [benchmarks](benchmarks/README.md) and [security model](docs/security-model.md).

## License

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
