# Command line

This page is the protocol for tools, whose answers and statuses have fixed forms. The commands for people, `new`, `run`, `test`, `fmt` and the others, are under [Projects](projects.md), and `erydan help` lists them. A command line is one of the protocol if it has `--json`, `--app` or `--backend` or one of the other forms below.

```text
erydan --version
erydan check FILE --json
erydan inspect FILE --json [--schema 2..8]
erydan run FILE --json
erydan run FILE --app [--allow-files] [--allow-net] [-- ARGUMENTS]
erydan build FILE BACKEND [--app] --out PROGRAM [OPTIONS]
erydan build FILE BACKEND (--library | --object | --dynamic) --out OUT --header HEADER [--json]
erydan build FILE --backend wasm --target wasm32-core --out OUT [--json]
```

FILE is the root module. Its [imports](language/modules.md#files) are read from its directory. Options stand in the order shown, and anything else is E012. A source is read as Classic. `--edition 2026` reads the root and what it imports as the [2026 edition](language/edition.md), and `--edition auto` each file as what it [begins like](language/edition.md#which-edition-a-file-has). It may stand anywhere.

| Command | Does |
| --- | --- |
| `check` | reads and validates the program. It runs nothing |
| `inspect` | also reports its functions, types, modules and what of the host it can reach. It runs nothing |
| `run` | runs the program in the interpreter, up to a [fixed budget](language/semantics.md#termination-and-interpreter-budget) |
| `build` | makes a program, or a [library for C](language/library.md). A program that was built has no budget |

## Backends

| BACKEND | Makes |
| --- | --- |
| `--backend c` | a program for this host, by way of C and the C compiler that Erydan was configured with |
| `--backend native --target NAME` | machine code for a named [target](internals/targets.md#native-backend) |
| `--native` | the same as `--backend native --target x86_64-linux`, on every host |
| `--host` | machine code for the system that `erydan` runs on |
| `--backend wasm --target wasm32-core` | a [WebAssembly module](language/portable.md) that asks its host for nothing. It takes no option but `--json` |

The native backend uses no C compiler or assembler. It refuses what it does not cover, with E503 for a target and E504 for a program, and never falls back to C. A program is linked only on the system it is for. Libraries, objects and `--no-linker` files can be made on any POSIX host. So can WebAssembly modules, which are refused with E509 for a program they do not cover and with E503 for another target.

## Build options

| Option | Means |
| --- | --- |
| `--out PATH` | where the result goes. An existing file is never replaced (E501) |
| `--app` | the program is an [application](language/streams.md#applications): the streams are its own and its result is the exit status |
| `--allow-files`, `--allow-net` | permission for [files](language/files.md#permission) and the [network](language/network.md#permission). Only with `--app` |
| `--opt 0`, `--opt 2` | the level for the C compiler, 2 unless stated. Only for `--backend c` |
| `--no-linker` | writes the executable for Linux [without a linker](internals/native.md#without-a-linker). Only for the native backend |
| `--json` | prints the [build record](#json) |

Permissions limit what a program may ask for. They are [no sandbox](security-model.md#arguments-and-files).

## How a program ends

| | Without `--app` | With `--app` |
| --- | --- | --- |
| `main` returns | the result as a decimal line on standard output, status 0 | the result is the status, or 120 if it is over 119 |
| a trap | `E401 start end` on standard output, status 1 | the same on standard error, status 121 |

`start` and `end` are byte offsets in the source. A module that is not the root is named after them, as in `E401 10 15 m2`. The traps are E401 to E409, listed with every other code under [stable codes](internals/frontend.md). The interpreter also ends with E003 when its budget is used up.

## Exit status of `erydan`

| Status | Means |
| --- | --- |
| 0 | success |
| 1 | the program was rejected, a tool failed, or `run --json` ended in a trap |
| 2 | the command line is wrong (E012), a file cannot be read (E010), the inspection version cannot state the program (E013), or a permission is missing (E015, E016, E017) |

`run FILE --app` ends with the status of the application instead, once it has started.

## JSON

Each answer has a `kind` and a `version`, and its form is fixed by a file in [schemas](../schemas/). A published version never changes.

| Answer | Schema |
| --- | --- |
| `check` | [check.v1](../schemas/check.v1.json) |
| `run --json` | [run.v1](../schemas/run.v1.json), with the result as a decimal string |
| `inspect` | version 1 unless `--schema` asks for a later one. [Semantic services](internals/agent-protocol.md) says what each adds and which programs need it |
| `ery build --json` | [build.v13](../schemas/build.v13.json), reporting actual `backend`, `target`, `profile`, `flags`, `runtime`, `verification`, `cache`, `fallback`, and artifact size/SHA-256 |
| `ery update --json` | [update.v1](../schemas/update.v1.json), with the `state` `current`, `available` or `installed` |
| an error | [diagnostic.v1](../schemas/diagnostic.v1.json), [v2](../schemas/diagnostic.v2.json) in an imported module, [v3](../schemas/diagnostic.v3.json) in a module of the library. [v4](../schemas/diagnostic.v4.json) with `--diagnostics json`, for the commands of [projects](projects.md#errors) |

The version of a build record follows from what was built. The first row that fits decides:

| Build | Schema |
| --- | --- |
| `--backend wasm` | [build.v11](../schemas/build.v11.json) |
| `--dynamic`, on macOS x86_64 | [build.v10](../schemas/build.v10.json) |
| `--dynamic`, on Linux | [build.v14](../schemas/build.v14.json) |
| native, for macOS on arm64, a library or with `--allow-files` or `--allow-net` | [build.v12](../schemas/build.v12.json) |
| any other native build for macOS on arm64 | [build.v9](../schemas/build.v9.json) |
| native, for macOS on x86_64 | [build.v8](../schemas/build.v8.json) |
| `--no-linker` | [build.v7](../schemas/build.v7.json) |
| `--library` or `--object` | [build.v6](../schemas/build.v6.json) |
| with `--allow-net` | [build.v5](../schemas/build.v5.json) |
| with `--allow-files` | [build.v4](../schemas/build.v4.json) |
| with `--app` | [build.v3](../schemas/build.v3.json) |
| any other native program | [build.v2](../schemas/build.v2.json) |
| any other program through C | [build.v1](../schemas/build.v1.json) |

## Installing

See [installation.md](installation.md) for relocatable release archives, `install.sh`, verification, `ery update`, rollback, uninstall, and destination system tools. `cmake --install build --prefix DIR` puts `erydan` and its short name `ery` in `DIR/bin`, `libery_netx.a` in `DIR/lib/erydan`, and docs, examples, and editor files under `DIR/share/erydan`. The compiler resolves `libery_netx.a` relative to its own executable path and discovers `cc`, `ld`, and the macOS SDK at runtime on the destination host rather than baking build-machine paths into the binary.
