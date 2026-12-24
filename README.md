# Erydan · Resource Core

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

```erydan
fn add(a, b) {
    a + b
}

fn main() {
    add(10, 20)
}
```

Types in a function header are optional. The compiler infers them within one source file, exactly, and rejects a program whose types conflict or stay undecided ([inference](docs/language/semantics.md#inference)).

The language has the integers `u8` to `u64` and `i8` to `i64`, `bool`, structs and enums, checked and wrapping arithmetic, bitwise operators and shifts, checked conversions, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, typed fixed arrays, region-owned typed buffers, independently owned buffers that move between functions, read-only slices and exclusive loans that let a function write its caller's storage for one call ([semantics](docs/language/semantics.md), [memory](docs/language/memory.md)):

```erydan
struct Header { kind: u8, length: u16 }
fn parse(b) {
    Header { kind: b[0], length: cast(u16, b[1]) << 8 | cast(u16, b[2]) }
}
fn mask(b, key) {
    let mut i = 0
    while i < len(b) {
        b[i] = b[i] ^ key
        i = i + 1
    }
    i
}
fn main() {
    let mut bytes = [82u8, 84u8, 87u8]
    let n = mask(bytes[..], 0x55u8)
    let h = parse(bytes[..])
    cast(u64, h.length) * 1000 + cast(u64, h.kind) + n
}
```

A function builds a buffer for its caller with `own` and hands it over with `move`. Afterwards the name is dead, and every buffer is released exactly once at a place known at check time ([owned buffers](docs/language/memory.md#owned-buffers)). A function without a result returns nothing and is called as a statement:

```erydan
fn squares(n) {
    let mut b = own(n)
    let mut i = 0
    while i < n {
        b[i] = i * i
        i = i + 1
    }
    move(b)
}
fn double(b) {
    let mut i = 0
    while i < len(b) {
        b[i] = b[i] * 2
        i = i + 1
    }
}
fn main() {
    let mut a = squares(10)
    double(a[..])
    a[9]
}
```

`inspect FILE --json --schema 3` reports every type as decided, whether it was inferred, and whether each parameter is copied, shared, lent exclusively or moved, in [inspect v3](schemas/inspect.v3.json). `--schema 2` prints [v2](schemas/inspect.v2.json) where that can state the signatures. Without the option the output is still v1.

[Examples](examples/) cover Fibonacci, GCD, factorial, primality and nested loops. [Memory examples](examples/memory/) cover checksums, search, reversal, prefix sums, histograms, nested regions, sliding windows and sorting in place. [Type examples](examples/types/) cover CRC-32, header decoding with explicit byte order, signed arithmetic, conversions, typed buffers, structs by value, records with enums, packed bytes and typed loans. [Resource examples](examples/resources/) cover a sieve, a growing stack, merge sort, a pipeline that hands one buffer through its steps and batches that each make and release their own buffer.

Windows is not supported: CI does not build or test it, and there is no native driver.

Native builds use `-O2`. Add `--opt 0` for a debugging build, and `--json` to print the [build record](schemas/build.v1.json).

Use a fresh output path. The example prints 42. Run returns a decimal string in [JSON v1](schemas/run.v1.json). Check and inspect never execute. Native stdout is one decimal line on success, `E401 start end` on an unrepresentable arithmetic result, `E402` on a zero divisor, `E403` and `E404` on a bad index or slice, `E405` when the budget for buffers is exhausted, `E406` when the host has no memory, `E407` on an unrepresentable conversion, `E408` on a shift count out of range and `E409` on an invalid enum discriminant. The interpreter stops after a fixed budget with `E003`. Native programs have no budget. Status 0 means success, 1 rejection, tool failure or trap, 2 CLI usage, input I/O failure or a signature that the requested inspection version cannot state (`E013`). The result is independent of exit-code width.

Read the [grammar](docs/language/grammar.md), [architecture](docs/architecture.md), [semantics](docs/language/semantics.md), [development guide](DEVELOPMENT.md), [benchmarks](benchmarks/README.md) and [security model](docs/security-model.md).

## License

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
