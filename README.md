# Erydan · Darwin Native Core

Experimental systems language with a C17 compiler, validated EryIR 12, reference interpreter, a complete C backend and, for Linux and macOS on x86_64, a complete [native backend](docs/internals/native.md) that writes machine code itself, and a part of it for macOS on ARM64. A hosted C17 toolchain and CMake 4.5+ suffice. Builds currently use a POSIX driver. See [qualification status](HANDOFF.md).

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

A program that reads and writes its standard streams imports [`std::io`](docs/language/streams.md):

```erydan
import std::io

fn main() {
    let done = io::write_all(b"Hello, world\n")
    if done.status != io::Status::Ok { return 1 }
    0
}
```

```sh
build/erydan build examples/system/hello.ery --native --app --out hello
build/erydan build examples/system/copy.ery --native --app --out copy
build/erydan build examples/system/count.ery --native --app --out count
./hello
./copy < README.md | ./count
```

With `--app` the streams belong to the program and its result is the [exit status](docs/language/streams.md#applications). `--native` writes machine code for Linux on x86_64 without a C compiler. For [macOS on x86_64](docs/internals/native.md#macos) write `--host` in its place, here and below, which is machine code for the system at hand. On [macOS with ARM64](docs/internals/native.md#macos-on-arm64) that covers programs without arguments, files and sockets. Elsewhere use `--backend c --app`. `erydan run FILE --app` runs the same program in the interpreter, up to its budget.

[`std::args` and `std::fs`](docs/language/files.md) give it its arguments and whole files of its working directory, and [`std::text`](docs/language/text.md) compares bytes and reads and writes decimal numbers. Files take a permission, in a run and in a build:

```sh
build/erydan run examples/system/filecat.ery --app --allow-files -- README.md
build/erydan build examples/system/filecopy.ery --native --app --allow-files --out filecopy
build/erydan build examples/system/number.ery --native --app --out number
./filecopy README.md copy-of-readme
./number 40 2
```

A path is one name, links are not followed and nothing that exists is replaced. That is a limit of the language and [no sandbox](docs/security-model.md#arguments-and-files).

[`std::net` and `std::http`](docs/language/network.md) give it TCP sockets, a clock and the text of HTTP/1.1. A socket belongs to a byte of a buffer and is closed when the buffer is released, nothing waits without a time, and every failure is a value. The network takes a permission too:

```sh
build/erydan build examples/system/server.ery --native --app --allow-net --out server
./server 8080 &
curl 127.0.0.1:8080/health
```

[This server](examples/system/server.ery) is one static executable without a C library, and on macOS one that needs only the library of the system. It takes its buffers at the start and asks for no memory while it serves. It has one thread and at most 63 connections, listens on 127.0.0.1 and has no TLS.

The other way round, C can call Erydan. A program that uses nothing of its host becomes a [static library or an object](docs/language/library.md) with a header, in which a trap is a value and ends no process:

```sh
build/erydan build examples/library/parts.ery --native --library --out libparts.a --header parts.h
cc -I. -pthread examples/library/client.c libparts.a -o client
```

Types in a function header are optional. Ordinary functions infer them within their own module, exactly, and reject conflicting or undecided types ([inference](docs/language/semantics.md#inference)). Programs can split across local modules (`import`, `pub`, `module::item`) and opt into bounded static monomorphization with `generic fn` ([modules and generic functions](docs/language/modules.md)).

The language has the integers `u8` to `u64` and `i8` to `i64`, `bool`, structs and enums, checked and wrapping arithmetic, bitwise operators and shifts, checked conversions, comparisons, short-circuit logic, `let mut`, `if`, `while`, `return`, typed fixed arrays, region-owned typed buffers, independently owned buffers that move between functions, structs that own such buffers, read-only slices and exclusive loans that let a function write its caller's storage, or disjoint ranges of it, for one call ([semantics](docs/language/semantics.md), [memory](docs/language/memory.md)):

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

A number takes its type from its use, a name lends all of its storage where a slice is wanted, and `b"..."` spells bytes ([numbers](docs/language/semantics.md#numbers-without-a-suffix), [byte literals](docs/language/memory.md#byte-literals)):

```erydan
import text

fn method(request: u8[]) -> u8 {
    if text::starts_with(request, b"GET ") { return 1 }
    if text::starts_with(request, b"HEAD ") { return 2 }
    0
}
fn main() -> u64 {
    let request = b"HEAD / HTTP/1.1\r\n"
    cast(u64, method(request))
}
```

[`starts_with`](examples/modules/text.ery) is written in Erydan. Nothing is converted and nothing widened: `let x: u8 = 256` is an error, and `x + 1` still traps where it does not fit.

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

A struct can own buffers. It is made whole, moved whole and released once, and its fields can be lent, written and replaced ([structs that own buffers](docs/language/memory.md#structs-that-own-buffers)). One call may be lent several ranges of one storage when their bounds show that they cannot overlap ([disjoint ranges](docs/language/memory.md#disjoint-ranges)):

```erydan
struct Frame { kind: u8, body: own u8[], check: own u8[] }
fn seal(body, check) {
    let half = len(body) / 2
    check[0] = body[0] ^ body[half]
}
fn swap(a, b) {
    let t = a[0]
    a[0] = b[0]
    b[0] = t
}
fn frame(kind, n) {
    let mut f = Frame { kind: kind, body: own(u8, n), check: own(u8, 1) }
    f.body[0] = 7u8
    let half = n / 2
    swap(f.body[..half], f.body[half..])
    move(f)
}
fn main() {
    let mut f = frame(1u8, 4)
    seal(f.body[..], f.check[..])
    f.body = own(u8, 8)
    cast(u64, f.check[0]) + len(f.body)
}
```

`inspect FILE --json --schema 8` reports what version 5 does and which streams, arguments, files, sockets and clock the program can reach, in [inspect v8](schemas/inspect.v8.json). Programs that import `std::net` need it. `--schema 7` prints [v7](schemas/inspect.v7.json), which those that import `std::args` or `std::fs` need. `--schema 6` prints [v6](schemas/inspect.v6.json), which those that import only `std::io` or `std::text` need. `--schema 5` reports every module in dependency order with its imports and SHA-256 revision, module-qualified symbols and types, visibility (`public`), specialization flags, access modes and inferred marks, in [inspect v5](schemas/inspect.v5.json). `--schema 2`, `--schema 3` and `--schema 4` print [v2](schemas/inspect.v2.json), [v3](schemas/inspect.v3.json) and [v4](schemas/inspect.v4.json) where those can state the program. Without the option the output is still v1. Diagnostics from imported modules use [diagnostic v2](schemas/diagnostic.v2.json) with a `module` field, those from modules of the library [v3](schemas/diagnostic.v3.json); single-file and root diagnostics remain v1.

[Examples](examples/) cover Fibonacci, GCD, factorial, primality and nested loops. [Memory examples](examples/memory/) cover checksums, search, reversal, prefix sums, histograms, nested regions, sliding windows and sorting in place. [Type examples](examples/types/) cover CRC-32, header decoding with explicit byte order, signed arithmetic, conversions, typed buffers, structs by value, records with enums, packed bytes and typed loans. [Resource examples](examples/resources/) cover a sieve, a growing stack, merge sort, a pipeline that hands one buffer through its steps and batches that each make and release their own buffer. [Composition examples](examples/composition/) cover frames whose buffer is replaced by a shorter one, work on two halves of one array and a table whose columns own their cells. A [module example](examples/modules/) matches the first bytes of requests. [System examples](examples/system/) print a line, copy a stream, count its bytes and lines, show arguments, print and copy files, add numbers and answer requests. A [library example](examples/library/) has clients in C, C++, Rust and Zig.

Windows is not supported: CI does not build or test it, and there is no native driver.

Builds with the C backend use `-O2`. Add `--opt 0` for a debugging build, and `--json` to print the [build record](schemas/build.v1.json).

```sh
build/erydan build examples/primes.ery --backend native --target x86_64-linux --out program
```

builds without a C compiler or assembler. Backend and target are always stated. It takes [every operation and type](docs/internals/native.md#coverage) of the language, arrays, buffers, slices, loans, structs and owners included. A target that is not implemented is refused with `E503` ([targets](docs/internals/targets.md#native-backend)). Before anything is published, an independent [check](docs/internals/native.md#witness) reads the final bytes back and compares them with the validated program. It is a structural check and not a proof. `--json` prints the [second form of the record](schemas/build.v2.json), the [third](schemas/build.v3.json) for a build with `--app` the [fourth](schemas/build.v4.json) with `--allow-files`, the [fifth](schemas/build.v5.json) with `--allow-net` and the [sixth](schemas/build.v6.json) for a library. `--native` is short for that backend and target, on every host. A build for `x86_64-macos` has the [eighth](schemas/build.v8.json) in each case, needs the linker and the SDK of the developer tools, which configuring finds, and has no form without a linker.

```sh
build/erydan build examples/primes.ery --native --out program --no-linker
```

writes the static ELF64 executable for Linux [itself](docs/internals/native.md#without-a-linker) and starts no tool, so any POSIX host can make it. Its record is the [seventh](schemas/build.v7.json). Without the option the configured linker is used as before.

Use a fresh output path. The example prints 42. What follows holds without `--app`. Run returns a decimal string in [JSON v1](schemas/run.v1.json). Check and inspect never execute. Native stdout is one decimal line on success, `E401 start end` on an unrepresentable arithmetic result, `E402` on a zero divisor, `E403` and `E404` on a bad index or slice, `E405` when the budget for buffers is exhausted, `E406` when the host has no memory, `E407` on an unrepresentable conversion, `E408` on a shift count out of range and `E409` on an invalid enum discriminant. The interpreter stops after a fixed budget with `E003`. Native programs have no budget. Status 0 means success, 1 rejection, tool failure or trap, 2 CLI usage, input I/O failure, a signature that the requested inspection version cannot state (`E013`), a program with streams that is run without `--app` (`E015`), one with arguments or files that lacks permission for them (`E016`), or one with sockets that does (`E017`). The result is independent of exit-code width.

Read the [grammar](docs/language/grammar.md), [architecture](docs/architecture.md), [semantics](docs/language/semantics.md), [development guide](DEVELOPMENT.md), [benchmarks](benchmarks/README.md) and [security model](docs/security-model.md).

## License

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
