# Erydan

![ERYDAN](assets/erydan-banner.jpeg)

**A systems programming language with compile-time ownership checks and an independent checker for native machine code.**

[Get started](#get-started) · [Examples](#a-look-at-the-language) · [Platforms](#platforms) · [Documentation](#documentation) · [Contributing](CONTRIBUTING.md)

Build command-line tools and HTTP servers, export functions to C, or run the same request handler as native code and WebAssembly. Erydan infers types across calls and gives you explicit control over integer widths, allocation and ownership. It runs without a garbage collector.

> [!WARNING]
> Erydan is experimental and has no public release yet. Do not use it in production. Read the [security model](docs/security-model.md) before running untrusted code.

## What Erydan checks

* **Before execution**, the compiler checks that values are initialized, each owned buffer has one owner and exclusive loans cannot overlap. A separate validator checks these rules again on the [intermediate representation](docs/internals/ir.md).
* **During native compilation**, an independent [checker](docs/internals/native.md#witness) decodes the machine instructions and follows them alongside the validated program. If the compiler removes a bounds check, the checker must establish for itself that the index is in range. This structural check has [limits](docs/security-model.md#native-code) and gives no formal proof of equivalence.
* **At run time**, an invalid index, integer overflow or lossy cast traps at the first failing operation. The trap identifies its source span. Explicit wrapping operations let you choose modular arithmetic.

Programs need permission to access files and the network. The [command line](docs/cli.md) also exposes [versioned JSON](schemas/) so tools can inspect a program and its use of host services without running it.

Erydan already [builds parts of its own toolchain](docs/architecture.md#what-is-written-in-erydan). The standard library, formatter, project manifest reader and WebAssembly encoder and checker are written in Erydan. A fresh build starts from C17.

## Get started

You need CMake 4.5+ and a C17 compiler, on macOS or Linux. From a clone of this repository:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
build/erydan --version
```

Install it to have the short name `ery`, then make a project:

```sh
cmake --install build --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
ery new hello
(cd hello && ery run && ery test)
```

A file by itself needs no project. Save this as `total.ery` and use `ery run total.ery`:

```erydan
def add(a, b)
    a + b
end

values = [10, 20, 30]
total = 0

for value in values
    total = add(total, value)
end

print("Total: {total}")
```

The script prints `Total: 60`. Try the [language tour](examples/edition/tour.ery) next, or see [projects](docs/projects.md) for formatting, testing and building.

## A look at the language

The [2026 edition](docs/language/edition.md) uses `def` and `end`. [Classic](docs/language/grammar.md) uses `fn` and braces. Modules from both editions can share a program.

### Serve a JSON API

The compiler resolves routes to direct handler calls. Save this as `server.ery` to serve requests on the loopback interface.

```erydan
use web

def home(req)
    web.text("Hello, Erydan!")
end

def health(req)
    web.json(status: "ok")
end

app = web.server()
app.get("/", home)
app.get("/health", health)
app.listen(8080)
```

On macOS, run `ery run server.ery --allow-net` and request `GET /health` on local port 8080 to get `{"status":"ok"}`. On Linux, use the [C backend](docs/language/web.md) for web applications. See the [full API example](examples/edition/api.ery) for path parameters, typed JSON input and response headers.

### Buffers have one owner

`own` makes a buffer and `move` hands it over. `double` borrows it for one call and changes it in place. Nothing is freed by hand.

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

The result is 162. Using a buffer after its `move` is an error when the program is checked. [More on memory](docs/language/memory.md)

### Bytes become structs

Conversions are written out, and `cast` stops the program if the value does not fit.

```erydan
struct Header { kind: u8, length: u16 }

fn parse(b) {
    Header { kind: b[0], length: cast(u16, b[1]) << 8 | cast(u16, b[2]) }
}

fn main() {
    let bytes = [7u8, 1u8, 44u8]
    let h = parse(bytes)
    cast(u64, h.length)
}
```

The result is 300, from the bytes 1 and 44. [More on types](docs/language/semantics.md#declared-types)

### One handler for C and WebAssembly

The [portable service](examples/portable/service.ery) accepts a request as bytes and writes a response into a caller-provided buffer. Send `12,30,5` to `POST /sum` and it returns `{"count":3,"sum":47}`. The host handles the network. The same `handle` function parses the input and builds the response in both deployments.

From the repository root, build the [WebAssembly module](docs/language/portable.md) on Linux or macOS. It has fixed-size memory and no imports.

```sh
build/erydan build examples/portable/service.ery --backend wasm --target wasm32-core --out service.wasm
```

On a host with a native backend, build a [static library and C header](docs/language/library.md) from the same source. A trap returns an error to the caller and leaves the host process running.

```sh
build/erydan build examples/portable/service.ery --host --library --out libservice.a --header service.h
```

### More examples

| Directory | Programs |
| --- | --- |
| [`examples/edition/`](examples/edition/) | the 2026 edition: a tour, a JSON API, functions for WebAssembly |
| [`examples/`](examples/) | Fibonacci, primes and other first programs |
| [`examples/memory/`](examples/memory/), [`resources/`](examples/resources/), [`composition/`](examples/composition/) | sorting, a sieve, merge sort, structs that own buffers |
| [`examples/types/`](examples/types/), [`modules/`](examples/modules/) | CRC-32, header decoding, records, a program in several files |
| [`examples/system/`](examples/system/) | command-line tools and a small HTTP server |
| [`examples/backend/`](examples/backend/) | a JSON API over HTTP and HTTPS |
| [`examples/library/`](examples/library/) | a library and its clients |
| [`examples/portable/`](examples/portable/) | one request handler as native code and as WebAssembly |

## Standard library

Every module is [written in Erydan](compiler/std/).

| Modules | For |
| --- | --- |
| [`std::io`](docs/language/streams.md), [`std::args`, `std::fs`](docs/language/files.md) | standard streams, arguments and whole files |
| [`std::text`](docs/language/text.md), [`std::json`](docs/language/json.md) | searching bytes, numbers and JSON |
| [`std::net`, `std::http`](docs/language/network.md) | TCP sockets, a clock and HTTP/1.1 |
| [`std::netx`](docs/language/network.md#many-connections), [`std::web`](docs/language/network.md#web) | many connections, IPv6, names of hosts and TLS, routes for a server |

## Platforms

| System | Interpreter and C backend | Native backend |
| --- | --- | --- |
| Linux x86_64 | yes | yes, except `std::netx` |
| Linux arm64 | yes | no |
| macOS x86_64 | yes | yes |
| macOS arm64 | yes | yes |
| Windows | no | no |

A program that only computes can also become a [WebAssembly module](docs/language/portable.md) that asks its host for nothing. Linux and macOS can make one.

[Targets](docs/internals/targets.md) says what was built and run on each of them.

## Documentation

| To | Read |
| --- | --- |
| use the tools | [projects](docs/projects.md), [command line](docs/cli.md), [error codes](docs/internals/frontend.md), [JSON schemas](docs/internals/agent-protocol.md) |
| write programs | [the 2026 edition](docs/language/edition.md), [web applications](docs/language/web.md), [Classic grammar](docs/language/grammar.md), [values and execution](docs/language/semantics.md), [memory](docs/language/memory.md), [modules and generics](docs/language/modules.md) |
| understand the compiler | [architecture](docs/architecture.md), [EryIR](docs/internals/ir.md), [native backend](docs/internals/native.md), [design decisions](docs/adr/) |
| judge its safety and speed | [security model](docs/security-model.md), [testing](docs/testing.md), [benchmarks](benchmarks/README.md) |
| work on it | [contributing](CONTRIBUTING.md), [development](DEVELOPMENT.md), [current state](HANDOFF.md) |

Report security problems [privately](SECURITY.md).

## License

[MIT License](LICENSE) © 2026 Enosis Labs.
