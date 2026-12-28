# Projects

```sh
ery new hello
cd hello
ery run
ery test
```

`ery` is the short name that an [installed](cli.md#installing) compiler has. `erydan` takes the same commands.

| Command | Does |
| --- | --- |
| `ery new NAME [--web]` | makes the directory NAME with a program, or a server, and its test |
| `ery init [--web]` | the same in this directory. Files that are there stay as they are |
| `ery run [-- WORDS]` | builds what changed and runs it. WORDS are its arguments |
| `ery check` | reads the program and shows the first error |
| `ery build [--debug \| --release] [--backend native \| c \| wasm] [--json]` | builds the project with an explicit profile and backend; compatible projects default to `native` in both debug and release |
| `ery build --wasm` | makes `build/wasm/NAME.wasm`, a [module](language/portable.md) of the public functions |
| `ery test [FILE]` | runs the tests |
| `ery fmt [--check] [FILE]` | lays out the sources, or says which ones are not |
| `ery clean` | removes what was built |
| `ery doctor`, `ery targets` | what this host has, and what can be built on it |
| `ery update [--check]` | replaces an installed compiler with the newest [signed release](installation.md#updates), or says which one that is |

Commands work from every directory of the project. `run`, `check` and `fmt` also take a file by itself, which needs no project. `run` takes a Classic one with `--edition classic`, and without it only in the [form for tools](cli.md), with `--app` or `--json`. Profile (`--debug`, `--release`) and backend (`--backend native`, `--backend c`, `--backend wasm`) are independent. Compatible projects default to `--backend native` in both debug and release. When `--backend native` is requested explicitly, Erydan never falls back to C. If automatic selection must choose C (for example `std::netx` on `x86_64-linux`), it prints a note to stderr and records `fallback: true` in [build.v13](../schemas/build.v13.json). Human output reports `(backend=..., target=..., profile=..., runtime=..., verification=..., cache=...)` and `--json` emits `build.v13` with the verified artifact byte count and SHA-256.

| Status | Means |
| --- | --- |
| 0 | success |
| 1 | the program was refused, a test failed, a file is not laid out, or something is in the way |
| 2 | the command line or the manifest is wrong, or a permission is missing |

`ery run` ends with the status of the program once that has started.

## Files

| | |
| --- | --- |
| `ery.toml` | what the project is |
| `src/main.ery` | the entry. Modules are the files beside it |
| `tests/*_test.ery` | tests. They reach the modules in the directory of the entry |
| `build/` | what Erydan made. It can always be removed |

## ery.toml

```toml
name = "hello"
version = "0.1.0"
edition = "2026"
entry = "src/main.ery"
target = "native"

[permissions]
network = false
files = false

[editions]
classic = ["old_module"]
```

`name`, `edition` and `entry` are needed. `edition` is `"2026"` or `"classic"`, `target` is `"native"` or `"wasm"`. An entry is a path inside of the project. This is a part of TOML: strings on one line, `true`, `false` and one list of strings. A key that is not shown here, one that stands twice, and any other value is E018. The file is data. Nothing in it is run, and no command for projects reads the network.

Permissions hold for the program and its tests, and `--allow-net` and `--allow-files` add one for a single command.

## Building again

A build is used again if nothing that it depends on has changed: the bytes and the edition of every source that the program reaches, the compiler itself, the target, the backend, optimization profile, compiler flags, runtime archive, verification mode, fallback bit, permissions, and the versions of EryIR and of the interface for C. Times of files do not matter. What was kept is compared with its own digest before it is used, and made again if it differs. Switching `--backend native` vs `--backend c` or `--debug` vs `--release` always selects distinct cache entries. Every built executable is verified before publication (regular file, non-empty, executable mode, or `\0asm` header for WebAssembly). A program always passes the front end and the validator, also when its result is used again.

`ery clean` removes only what Erydan made under `build/`, which it knows by the mark `build/.erydan`. Other files in there stay. A `build` that has no such mark, or that is a link, is refused and not touched (E020).

## Tests

```erydan
def half(n)
    n / 2
end

test "half of an even number"
    assert half(10) == 5
end
```

`ery test` takes the files in the order of their names and the tests in the order in which they stand. `ery check FILE` checks a file with tests too. Each test is a program of its own that ends after 10 seconds, or `--timeout SECONDS`, and has no input. What a failed test printed is shown.

| | |
| --- | --- |
| E021 | an `assert` does not hold. The place is shown |
| E022 | the test took too long, ended with a trap or ended early |

A file has at most 100 assertions in one test, and no two tests of one name.

## Layout

`ery fmt` gives a source four spaces for each block, one space around operators, one empty line at most and one line break at the end. It keeps line breaks, comments and literals, and never breaks a long line. Both editions have a layout, and no file is changed from one to the other. A file that does not parse is left as it is. Before a file is replaced, the driver compares the tokens of both versions by itself and refuses a layout that changed any of them (E023). A second run changes nothing.

## Errors

```text
error[E203]: literal outside its type
 --> src/main.ery:2:15
  |
2 |     x: Byte = 300
  |               ^^^
```

An explanation follows where there is one, and `= try:` with a way out. `--diagnostics json` gives one JSON object instead, [diagnostic.v4](../schemas/diagnostic.v4.json), with the code, the file, line, column and byte offsets. Lines and columns count from 1, columns in characters. Codes never change their [meaning](internals/frontend.md).
