# Erydan

**A small systems language that checks memory, arithmetic and its own machine code.**

[Get started](#get-started) · [Examples](#a-look-at-the-language) · [Documentation](#documentation) · [Contributing](CONTRIBUTING.md)

> [!WARNING]
> Erydan is experimental and has no public release yet. The language and its tools will change. Do not use it in production, and read the [security model](docs/security-model.md) before you run code you do not trust.

Erydan is for programs close to the machine: parsers, tools, servers and libraries that C can call. It has no garbage collector and no hidden allocation. Its standard library is written in Erydan. The compiler is C17 today, and more of Erydan [moves into Erydan](docs/architecture.md#what-is-written-in-erydan) over time.

* **Memory safety without a collector.** Every buffer has one owner and is released once, at a place known when the program is checked. Loans last for one call, and there are no lifetimes to write.
* **No silent arithmetic.** An overflow, a bad index or a lossy conversion stops the program and names the place in the source. Wrapping arithmetic is there when you ask for it.
* **Types you can leave out.** Functions infer the types of their parameters and results exactly. What is not decided is an error and never a guess.
* **Machine code that is checked again.** The native backend writes its own code, and an independent checker reads the final bytes back and compares them with the program before anything is published. It is a structural check, not a proof.
* **Permission for the host.** A program reaches files and the network only if you allow it when you run or build it.
* **Output for tools.** `check`, `inspect` and `run` answer in JSON with [versioned schemas](schemas/).

## Get started

You need CMake 4.5+ and a C17 compiler, on macOS or Linux. From a clone of this repository:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
build/erydan --version
```

Install it to have the short name `ery`, then make a project:

```sh
cmake --install build --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
ery new hello
cd hello
ery run
ery test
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

[Projects](docs/projects.md) describes every command. The [command line](docs/cli.md) for tools has JSON and fixed forms.

## A look at the language

Erydan has two editions, which one program can mix. The [2026 edition](docs/language/edition.md) is the one above. Classic has braces and is what the library is written in.

### A server

Routes are read when the program is compiled, and each request is a direct call. `web.server()` listens on this host only.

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

`ery new site --web` makes a project like it, with tests. A file by itself needs `--allow-net`. [More on web applications](docs/language/web.md)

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

### C can call it

A program that uses nothing of its host can become a static library with a C header. A failed check comes back as a value and does not end the process.

```sh
build/erydan build examples/library/parts.ery --native --library --out libparts.a --header parts.h
```

This one is for Linux on x86_64. [Libraries](docs/language/library.md) has the form for macOS and clients in C, C++, Rust and Zig.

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

[Erydan Modified MIT License](LICENSE), © 2026 Enosis Labs. It adds no-resale, visible attribution and reserved name conditions, so it is not the MIT License or an open source license as defined by the OSI. Programs you compile with Erydan are not bound by those conditions.
