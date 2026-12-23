# Erydan · Foundation 1

Experimental systems language with a C17 compiler, validated EryIR, reference interpreter and C-mediated native compilation. A hosted C17 toolchain and CMake 3.20+ suffice. Native builds currently use a POSIX driver. See [qualification status](HANDOFF.md).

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

Use a fresh output path. The example prints 42. Run returns a decimal string in [JSON v1](schemas/run.v1.json). Check and inspect never execute. Native stdout is one decimal line on success or `E401 start end` on overflow. Status 0 means success, 1 rejection, tool failure or trap, 2 CLI usage or input I/O failure. The result is independent of exit-code width.

Read the [grammar](docs/language/grammar.md), [architecture](docs/architecture.md), [development guide](DEVELOPMENT.md) and [security model](docs/security-model.md).

## License

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
