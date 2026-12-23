# Erydan · Inference and Ownership Core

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

Types in a function header are optional. The compiler infers them within one source file, exactly, and rejects a program whose types conflict or stay undecided ([inference](docs/language/semantics.md#inference)). The language has `u64` and `bool`, checked arithmetic, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, fixed arrays, region-owned buffers, read-only slices and exclusive loans that let a function write its caller's storage for one call ([memory](docs/language/memory.md)):

```sh
build/erydan run examples/add.ery --json
build/erydan run examples/memory/sort.ery --json
build/erydan inspect examples/memory/sort.ery --json --schema 2
```

`inspect --schema 2` reports every inferred type and whether each parameter is copied, shared or lent exclusively, in [inspect v2](schemas/inspect.v2.json). Without the option the output is still v1.

[Examples](examples/) cover Fibonacci, GCD, factorial, primality and nested loops. [Memory examples](examples/memory/) cover checksums, search, reversal, prefix sums, histograms, nested regions, sliding windows and sorting in place.

Native builds use `-O2`. Add `--opt 0` for a debugging build, and `--json` to print the [build record](schemas/build.v1.json).

Use a fresh output path. The example prints 42. Run returns a decimal string in [JSON v1](schemas/run.v1.json). Check and inspect never execute. Native stdout is one decimal line on success, `E401 start end` on overflow or underflow, or `E402 start end` on a zero divisor, `E403` and `E404` on a bad index or slice, `E405` when the region budget is exhausted and `E406` when the host has no memory. The interpreter stops after a fixed budget with `E003`. Native programs have no budget. Status 0 means success, 1 rejection, tool failure or trap, 2 CLI usage or input I/O failure. The result is independent of exit-code width.

Read the [grammar](docs/language/grammar.md), [architecture](docs/architecture.md), [semantics](docs/language/semantics.md), [development guide](DEVELOPMENT.md), [benchmarks](benchmarks/README.md) and [security model](docs/security-model.md).

## License

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
