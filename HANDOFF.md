# Linux x86-64 Native Parity · 2027-01-02

Version 0.20.0, on top of `aa0fdb8` (0.19.0). Linux on x86-64 has every native feature that macOS has. Host and target: `Ubuntu 24 x86_64`. EryIR, its validator, the interpreter, the C backend and `ERY_ABI_VERSION` are unchanged. Linux on ARM64 was left as it was.

## What was added

1. **`std::netx` and TLS as native code** ([how](docs/internals/native.md#stdnetx-on-linux), [why](docs/adr/035-linked-programs-on-linux.md)). Such a program was refused with E504, so the web server of Edition 2026 had only the C backend on Linux. The driver links `libery_netx.a`, the C library and, if the configure found it, OpenSSL. The start of the process is code of Erydan that lets the C library prepare itself. Everything else is the runtime that was there.
2. **`--dynamic`** for Linux, with the record [build.v14](schemas/build.v14.json).
3. **The check of these files** in compiler/backend/check/linked.c: segments, loader, dynamic table, libraries, relocations, jumps, symbols and the code of the object. Eleven runtimes more are known by digest.
4. **Buffers that are kept for reuse** ([rules](docs/internals/native.md#mappings-that-are-kept)), by the classes and the limit of macOS x86_64, in compiler/backend/native/x64/kept.c. The runtimes with memory have 291 bytes more and new digests.
5. The suites `elf_linked` and `kept`, and 41 planted defects.

| | Linux x86_64 before | now |
| --- | --- | --- |
| Native `std::netx`, TLS | refused, E504 | yes |
| `--dynamic` | refused, E503 | yes |
| Buffers kept for reuse | no | yes |
| Check of the linked file | files without libraries | all |

The table of 0.16.1 [below](#capabilities) holds for the rest.

## Defects found on the way

* **A type name of the frontend outlived the function that built it.** `T?` and `List[T]` were named in a buffer of the stack that the table of names kept an address of. The address sanitizer stopped `json_models` and `format` on Linux. The names now belong to the program.
* **A Debug build on Linux did not compile**: `realpath` was not declared in driver/posix.c.
* **tests/defects.cmake could not start** since 0.18.0, as it did not copy `cmake`. Eleven entries were stale, four of them before this change. All are repaired under their old numbers.
* **The documents said that TLS on Linux needs the C backend.** The interpreter had it as well.

## Evidence on `Ubuntu 24 x86_64`

* **Every registered suite, Release: 114 of 114.** The last run was of this revision. Before this work `serve_conc` and `stream_web` failed there, as native code of their programs was refused.
* **Every registered suite, Debug with ASan and UBSan:** 113 of 113 before the buffers that are kept. With them 113 of 114: `minisign` reached its limit of 60 seconds while other work ran on the host, and passed alone in 56. Its limit with sanitizers is 170 seconds now. `edition`, `elf_linked` and `minisign` changed after that, and ran again with sanitizers, as did `library_programs`.
* **`elf_linked`** changes the linked files in about 80,000 places, and each change is refused. **`kept`** changes the two new routines in 2,623 ways. 54 make no difference and are listed with the reason.
* **A server by hand**: `api.ery` over HTTP and HTTPS. From an archive of tooling/package.cmake installed below a path with a space, a program of Edition 2026 with two workers answered, ended by SIGTERM with status 0, and was uninstalled without a rest.
* **A million buffers of 1,032 bytes**, one after the other, take 0.02 seconds. They took 1.9.
* **The 41 planted defects that are new and the 11 repaired ones** are all noticed. In their first run 15 survived or did not compile, so `edition` got a text that is lent for writing (E225), and `elf_linked` got cases for two segments on one page, headers from another place of the file, storage of threads, a word of the loader twice, another library for a library, a version that is no number, kinds of relocations, a pointer outside of what is protected and bytes behind the code.
* **`exhaustive.cmake`, part `mutation`**, which 0.18.0 and 0.19.0 left for later: passed, with 2,000,000 graphs, 1,000,000 programs with streams and 1,000,000 with files and arguments. **Part `campaigns`**: 5 of 5 passed.
* **The whole list of planted defects**: of 750, 19 need macOS. Of the 731 others suites notice 657. With 56 more the compiler refuses its own parts in Erydan, with E505 mostly, so its build ends before a suite runs and the list calls them undecided. 18 are open, see below. The run took place before three entries were corrected, and those ran again alone. The list now runs `edition` too.

## Limits and what remains

* **A program with `std::netx` is loaded with the C library and OpenSSL of its host.** It needs versions that are not older than those it was linked with. `--no-linker` stays E504 for it.
* **The code of the archive is not compared** by the witness, as on macOS.
* **Buffers near 256 KiB gain nothing** from being kept: clearing one costs as much as the pages of a new one.
* **Linux on ARM64 has no native backend**, as before.
* **For CI, and not run here:** macOS on both processors. compiler/backend/check/object.c, the frontend and driver/ changed for them too.
* **16 planted defects that no suite notices**: 99, 101, 102, 221, 298, 406, 416, 417, 463 to 468, 573 and 575. Two are undecided: 318, whose build gives no reason, and 462, where `network_programs` could not say. All 18 give the same result on `aa0fdb8`, so they are older than this work. Each needs a case, first those of `std::io` (416, 417: a write that the system took in part) and `std::text` (462 to 467).
* **`tests/defects.cmake` should count a compiler that refuses its own parts as noticed.** Until then a whole run ends as failed.

## File size review (>700 lines)

* `tests/defects.cmake` (1,203) is above the limit as before and has no recorded approval. It is one list, whose numbers are the names of its entries.
* `CMakeLists.txt` (969): the targets of the two new suites and their helper.
* `driver/posix.c` (697): the linking of the two systems. What only Linux needs could go to a file of its own next.
* `tests/conformance/sockets.c` (999), `darwin.c` (961), `library.c` (876) and `emulate.c` (740) got a few lines each and no second responsibility. What puts the system calls back for them is in `unkept.c`.

# Signed Updates · 2026-12-28

Version 0.19.0, on top of `25ec0b8` (0.18.0). Host and target tested locally: `macOS 26 x86_64`. EryIR, its validator, the interpreter, the backends, the witness and `ERY_ABI_VERSION` are unchanged.

## What was added

1. **`ery update`** replaces an installed compiler with a release that is signed in the format of minisign ([why](docs/adr/034-signed-updates.md), [how to use it](docs/installation.md#updates)): `--check`, `--version`, `--allow-downgrade`, `--from` and `--json` ([update.v1](schemas/update.v1.json)), with the errors E024 to E028. `ery doctor` names the keys. No other command fetches anything.
2. **The check is in the driver**, by driver/minisign.c, ed25519.c and digest64.c, without a library or a tool. The keys come from tooling/release.pub when the compiler is built.
3. **One signed index** for each release ([form](docs/internals/artifact-format.md#release-index)). tooling/release.cmake makes it, signs it and the archives on the machine of a maintainer, and checks the signatures by the public key ([steps](DEVELOPMENT.md#publishing-a-release)).
4. **tooling/install.sh** puts everything back after a signal too, removes files that the new release does not have, and replaces the compiler last and by one rename. In 0.18.0 a signal at the wrong moment left no compiler.
5. **Signing and notarization by Apple were removed** from release-package.yml, and `signed` from the manifest of an archive. What 0.18.0 says of them below no longer holds.
6. `std::model` keeps its working memory in owned buffers, and the first offset of its keys is set.
7. The suites `minisign`, `release`, `update` and `installer`.

## Evidence on `macOS 26 x86_64`

Incremental Release build without warnings, two jobs, and at most two suites at a time. Passed: `minisign`, `release`, `update`, `installer`, `core`, `protocol`, `command`, `driver`, `project`, `edition`, `edition_web`, `format`, `tools`, `json_models`, `serve`, `serve_conc`, `serve_tls` and `stream_web`.

With minisign itself and a key made for it, outside of the repository: 0.19.0 was packaged, signed and installed below a path with a space, named its key in `ery doctor`, refused a changed index (E026), replaced itself with 0.19.1 from a directory and refused to go back (E027). From the network it answered E025, as there is no release yet. For that `curl` is held to HTTP/1.1: over HTTP/2 it gave another status for a missing file.

## Limits and what remains

* **tooling/release.pub does not exist yet.** Until a maintainer makes the key and commits its public half, builds have no key, `ery update` answers E024 and release-package.yml stops.
* **No release was published**, so a download of one from the hosting was not tried. The suite `update` has a stand-in for `curl`.
* **Compilers of 0.18.0 and before** have no `ery update`. They are replaced by hand once.
* **For CI, and not run:** Linux, macOS on ARM64, the full gates with sanitizers and the exhaustive campaigns. No rule of the validator, of ownership or of loans was changed, so no defect was added.
* **The installer starts several processes for each file**, so it takes seconds where starting one is slow.
* **What signatures do not cover** is in [the security model](docs/security-model.md#updates).

## File size review (>700 lines)

* `driver/develop.c` (728): the commands for projects. `ery update` has its own files and only its call is here.
* `CMakeLists.txt` (944): the new suites are in tests/updates.cmake and the keys in cmake/identity.cmake.

# Runtime Reliability & Distribution · 2026-12-28

Version 0.18.0, on top of `bb5090e` (0.17.0). Host and target tested locally: `macOS 26 x86_64` (Release build, at most 2 compiler jobs, 1 suite at a time). EryIR, its validator, the native witness and `ERY_ABI_VERSION` are unchanged. Classic and Edition 2026 remain compatible.

## What was added

1. **Backend and build transparency**: optimization profile (`--debug`, `--release`) is separated from backend selection (`--backend native`, `--backend c`, `--backend wasm`). Compatible projects default to `native` in both debug and release. Explicit `--backend native` never falls back silently to C. Human output and `ery build --json` ([build.v13](schemas/build.v13.json)) report actual `backend`, `target`, `profile`, `flags`, `runtime`, `verification`, `cache`, `fallback` and verified artifact size/SHA-256. Cache identity includes backend, profile, flags, runtime, verification mode and fallback bit. Destination `cc`, `ld` and macOS SDK paths are resolved at runtime via `xcrun` (with `-isysroot` passed for `--backend c` on macOS).
2. **Supervised multi-worker web runtime**: opt-in `app.workers(n)` (default `1`, max `64`), `app.connections(n)` (global target across workers with a decoupled active-buffer pool fitting `HEAP_CELLS`), `app.timeout(ms)` and `app.max_body(bytes)`. `runtime/netx/netx_supervisor.c` (and C-backend mirror `compiler/backend/c/netx_sup.c`) implement a POSIX pre-fork supervisor started before TLS (`Security.framework`/`CoreFoundation`) or event-loop initialization. Each worker owns independent `std::netx` state, memory, event loop and TLS context, plus a non-blocking `FD_CLOEXEC` control pipe for orphan prevention and drain. Handler traps isolate to the failing worker, log exit status/signal, apply exponential backoff (`100 ms..2,000 ms`) and cap restarts at 5 per 10 seconds. `SIGINT`/`SIGTERM` stop accepting new connections, drain in-flight requests up to the bounded timeout, kill stragglers and reap all children. Application state is process-local; in-flight requests on a crashing worker do not survive worker death. The interpreter rejects `supervise` with `workers > 1` (`Failed`).
3. **Bounded request and response streaming**: `app.get_stream`, `app.post_stream`, `app.put_stream` take `(req, stream)` using caller-owned bounded buffers via `stream.read(buf)` (`Content-Length` and chunked, immediate `TooLarge`/413 when declared `Content-Length > max_body`), `stream.begin_sized`, `stream.begin` (chunked), `stream.write`, `stream.finish`, `stream.is_chunked()`, `stream.total_bytes()`, and `web.stream_from`. Bodyless streaming requests keep connections alive once finished. Example: [examples/edition/storage.ery](examples/edition/storage.ery).
4. **Typed JSON models**: nested typed objects, bounded typed lists (`List[T]`, `List[T, N]`), optional/nullable fields (`T?`) distinguishing `missing`, `is_null` and `present`, strict UTF-8 validation in `std::json`, decoded-key duplicate rejection (at most 64 keys, depth 16, input/output 65,536 bytes), field and array-index diagnostics (`json.diagnose`, `req.json_diagnose`, including struct-list elements), and round-trip `json.encode` in `compiler/frontend/model.c` and `compiler/frontend/model_list.c` (zero reflection, zero GC). Example: [examples/edition/json_models.ery](examples/edition/json_models.ery).
5. **TLS keychain safety**: both `runtime/netx/netx_tls.c` and `compiler/backend/c/netx_tls.c` now fail closed (`NET_FAILED`) if `kSecImportToMemoryOnly` is unavailable (macOS < 15) rather than persisting private keys into the login keychain, and OpenSSL builds wipe temporary password buffers via `OPENSSL_cleanse`.
6. **Distribution and installation**: `cmake/install.cmake` installs `erydan`, `ery`, `libery_netx.a`, license, selected docs, examples and `editors/vscode/`. `tooling/package.cmake` creates reproducible relocatable archives (`MTIME` fixed + `gzip -n -9`) with `manifest.json`, `SHA256SUMS` and `tooling/install.sh` (user-local/custom prefixes including spaces, checksum check, unrelated-file refusal, staged swap with rollback, safe uninstall, no shell edits). `.github/workflows/release-package.yml` defines manual `workflow_dispatch` packaging with pinned actions, read-only permissions and guarded optional macOS signing/notarization steps.
7. **VS Code integration and documentation**: minimal zero-dependency extension under `editors/vscode/` (`.ery`, TextMate grammar, snippets, `ery check --diagnostics json`, `ery fmt`, workspace trust honored). Added [docs/installation.md](docs/installation.md) and [docs/quickstarts.md](docs/quickstarts.md), updated CLI, project, web, JSON, network, target and security-model contracts. New examples: `examples/edition/concurrent_api.ery`, `examples/edition/storage.ery`, `examples/edition/json_models.ery`. New focused suites: `serve_conc`, `stream_web`, `json_models` (registered in `tests/preview.cmake` and `tests/profiles.cmake`).

## Evidence on `macOS 26 x86_64`

* **Baseline CI inspected before edits**: run `52204088289` on `bb5090e` (`ubuntu-24.04` ON/OFF passed; `macos-15` ON cancelled; remaining macOS jobs were in progress).
* **Incremental Release build** (`-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow`, 2 jobs): built cleanly with zero warnings, including all 8 self-hosted Erydan parts.
* **Focused CTest suites** (`-j 1`): passed `core`, `protocol`, `edition`, `edition_web`, `format`, `driver`, `backend_core`, `netx`, `http`, `macho_netx`, `project` (including `build.v13`, cache separation, doc snippets, WASM, and space-path install), `serve`, `serve_tls` (trusted/untrusted/wrong-host/plaintext, interrupted handshake, mid-request TLS disconnect, graceful SIGTERM drain, and 2-worker supervised TLS), `serve_conc` (concurrent `/health` in `217 us` while `/slow` ran `52.7 ms`, trap isolation + `556 us` recovery with stderr status log, bounded restart cap, slow reader/disconnect, SIGTERM drain, and SIGKILL orphan check), `stream_web` (20 KiB sized upload, 12.3 KiB partial-write chunked upload, immediate 413, 16 KiB sized download + keep-alive, chunked download, mid-stream disconnect), and `json_models` (missing/null/present, literal & escaped duplicate keys, nested/bounded lists, array-index diagnostics including struct elements, UTF-8/escapes/depth bounds, and interpreter/native/C round-trip).
* **Bounded single-worker vs two-worker probe** (from `serve_conc_test`, 200 keep-alive `/health` requests after 20 warmup, compiled `--host`): 1 worker `37,257.8 rps`, `p50=25 us`, `p99=41 us`; 2 workers `34,668.1 rps`, `p50=28 us`, `p99=46 us`. Cumulative `RUSAGE_CHILDREN` CPU/RSS includes test-harness compilation and restart tests and is not isolated server RSS.
* **Packaging & strings**: packaged archive tested outside source/build trees with spaces in prefix (`verify-only`, unrelated-file refusal, install, `ery version`/`doctor`/`new`/`check`/`test`/`build --release --backend native --json`, uninstall). `strings build-release/erydan` found no baked Xcode, SDK, repo or user paths.

## Limits and what remains

* **For CI, and not run locally:** Linux (`x86_64-linux`), macOS ARM64 (`aarch64-macos`), full Release and ASan/UBSan qualification matrices, exhaustive differential campaigns, stress/load campaigns, `release-package.yml` multi-target packaging, and `tests/defects.cmake` (no validator, ownership or loan rule changed).
* **macOS < 15 TLS runtime test** was not executed locally (fail-closed path is compiled into both runtimes).
* **Developer ID signing and notarization** require authorized credentials not present in this environment; workflow paths remain guarded and unsigned archives are marked `"signed": false`.
* **In-flight requests do not survive worker death** in supervised mode.
* **Standalone VS Code UI loading** was not run locally; JSON/JS syntax checks only.

## File size review (>700 lines)

* `runtime/netx/netx_core.c` (992): event loop, socket table, adopted listener and `nx_ctl` dispatch; next addition should split event-loop code out.
* `compiler/frontend/model.c` (816): JSON model decoding and diagnostics (serialization and list access decomposed into `compiler/frontend/model_list.c`, 402 lines).
* `compiler/std/serve.ery` (735): single-worker and supervised HTTP/streaming state machine (constant getter helpers removed to stay under `FUNCS = 64`).
* `driver/develop.c` (717): CLI developer commands, `build.v13` JSON reporting and `doctor`/`targets`.
* `CMakeLists.txt` (941): install rules moved to `cmake/install.cmake` and 0.18.0 suites placed in `tests/preview.cmake`.

# Developer Experience · 2026-12-27

The maintainer approved the change to the [MIT License](LICENSE). The previous conditions on resale, visible attribution and names and the separate compiler output exception have been removed.

Version 0.17.0, on top of `927ed2f` (0.16.1). Host and target: `macOS 26 x86_64`, and WebAssembly in Node.js on it. EryIR, its validator, the interpreter, the backends, the witness and `ERY_ABI_VERSION` are unchanged. Classic and the JSON protocol answer as before.

## What was added

1. **[The 2026 edition](docs/language/edition.md)** in the same frontend ([why](docs/adr/033-second-edition.md)): `def` and `end`, assignment, `const`, `for`, compound assignment, scripts, `Text` and `Bytes`, interpolation, methods, named arguments, `try`, `use`, `test` and `assert`.
2. **[Projects](docs/projects.md)**: `new`, `init`, `run`, `check`, `build`, `test`, `fmt`, `clean`, `doctor`, `targets`, `version` and `help`, the short name `ery`, ery.toml, and builds kept by the digest of all that they depend on.
3. **[Web applications](docs/language/web.md)**: `use web`, with routes and JSON models read when the program is compiled, hooks, responses, and a server on `std::netx` that ends in order.
4. **A formatter** for both editions, whose result the driver compares with the source by itself. **Errors for people**, with the line, an explanation and a way out, and [diagnostic.v4](schemas/diagnostic.v4.json) for tools.
5. The suites `edition`, `edition_web`, `format`, `project`, `serve` and `serve_tls`.

New production code: about 1,500 lines of Erydan (five modules of the library, the reader of ery.toml, the formatter), 3,300 of C in the frontend and 2,200 of C in the driver, of which about 290 replaced or moved others.

## Evidence on `macOS 26 x86_64`

Release build without warnings, two jobs, one suite at a time. Passed: the four new suites, `core`, `protocol`, `modules`, `modules_native`, `inspect`, `command`, `library`, `library_programs`, `tools`, `infer`, `types`, `memory`, `resource`, `compose`, `hostile`, `separate`, `control`, `context`, `whole`, `flow`, `access`, `streams`, `network`, `netx`, `http`, `reach`, `heap`, `revision`, `abi`, `driver`, `ready`, `native_code`, `macho`, `darwin`, `spared`, `inline`, `backend_core`, `wasm`, `wasm_modules` and `wasm_host`. The frontend also passed the suite `edition` with ASan and UBSan, built apart from the gates.

That suite found a write past the table of arguments, by a named argument that no parameter has. It was in no version before this one.

**After the first runs in CI** six things were repaired. The suite `edition` passed its limit with GCC and sanitizers, so its two programs are two suites now, with the limit that others have there. `run FILE` without `--app` ran a Classic file where the protocol answers E012, which `streams_programs`, `access_programs` and `network_programs` noticed. It is E012 again. GCC could not see that `holds` in edition.c sets its results, so it always does now. benchmarks/core.c, which only Linux builds, did not follow the interface of `parse`. The suite `edition` used `sprintf`, which macOS refuses in a build with sanitizers. Such a build also installed the runtime of `std::netx` under a name that nobody looks for.

**`listen_tls` did not work with `ery run FILE` on macOS.** The import of a PKCS #12 identity put the key into the keychain of the user, and failed for a program whose file is gone. From macOS 15 on it stays in memory, in both copies of the runtime. Earlier versions of Erydan left the key of every server with TLS in that keychain. The suite `serve_tls` holds this path now.

## Limits and what remains

* **For CI, and not run:** Linux, macOS on ARM64, the full gates with sanitizers, the exhaustive campaigns and `tests/defects.cmake`. No rule of the validator, of ownership or of loans was changed, so no defect was added.
* **`listen_tls` before macOS 15** still uses the keychain, so `ery run FILE` cannot serve TLS there. A project can.
* **A trap in a handler ends the server**, and one request is answered at a time.
* **Models of JSON** have numbers, `Bool` and `Text`. Nested objects, arrays and optional fields have none.
* **WebAssembly has no owned buffers**, so a program that makes `Text` or uses `use web` is refused there (E509).
* **The new edition has no generic functions of its own** and no constants that are public. Parameters cannot be assigned.
* **There is one error at a time**, the first.
* **No suite generates random programs of the 2026 edition.** `edition` changes two programs at every byte, and one program runs on every engine against a written output.
* **Speed was not measured.** The generated code of Classic programs comes from the same stages as before.
* **Formatting** of C was not checked, as there was no clang-format.

## File size review (>700 lines)

* `frontend/expr.c` (885): operators, literals and struct literals of both editions. What makes a struct is the part to move out next.
* `frontend/lexer.c` (795): tokens of both editions and the reading of types, which has callers of its own and should follow into types.c.
* `CMakeLists.txt` (934): the build and the list of the suites. The second has to move out before the next suites come.
* `tests/defects.cmake` (1,142) is above the limit since before 0.16.0 and has no recorded approval.
* check/macho.c (824), native/arm64/network.c (952) and tests/conformance/arm64.c (768), arm64_machine.c (743) and modules.c (740) are as they were.

# Native Platform Completion · 2026-12-27

Version 0.16.1, on top of `8cc620a` (0.16.0). macOS on ARM64 has the whole native backend. EryIR, the language, the traps and `ERY_ABI_VERSION` are unchanged. The work was done on Ubuntu 24 x86_64, a container, and code for ARM64 ran in hosted jobs only.

## What was added

1. **The runtime for `aarch64-macos`**: arguments, files, the clock, `std::net` and all nine operations of `std::netx`, by the convention of Darwin ([how](docs/internals/native.md#macos-on-arm64)). `examples/backend/api.ery --host` is native there. E504 and the E503 for libraries are gone because the code is there, and `--no-linker` stays E503.
2. **Libraries**: `--object`, `--library` and `--dynamic`, with entries by the convention of C on Darwin that the witness writes down again from the types. `stage --native` makes the parts of the compiler in Erydan as machine code on such a host. The way by C stays (`-DERYDAN_C_PARTS=ON`).
3. **Vectors** for FIND_BYTE, COUNT_BYTE, EQUAL_BYTES and PREFIX_BYTES, beside the copy that PUT_BYTES already had, and the reuse of released buffers up to 256 KiB, five classes, at most 1,280 KiB kept.
4. **The witness**: eleven more runtimes by digest, the entries of a library, the result of a call of `std::netx`, dynamic libraries and images with `std::netx` for this processor.
5. **The record** [build.v12](schemas/build.v12.json) for what version 9 has no word for.

## Defects found on the way

* **The generator wrote past a table on ARM64.** `Moves` had 16 places and a call or a structure can move 31 registers there. A parser of `std::http` was enough: the program was refused or worse. A program in the suite `arm64` fails without the repair. 0.13.0 to 0.16.0 have this defect for `aarch64-macos`.
* **The ARM Lab refused every ARM64 host.** The version was compared before the match that sets it. No run of it had got past that.
* **The check of images with `std::netx` had two gaps, on x86-64 too.** It did not look at what the loader adds to a bound pointer, so a call could go behind the start of the right function, and it believed the addresses that sections state without comparing them with their segments. It had no suite: the change of bits named under 0.15.0 was done by hand. The suite `macho_netx` does it now on both processors.
* **tests/defects.cmake could not start.** It did not build `dylib_test`, without which `library_programs` does not run. Two of its entries for ARM64 also named code that was gone. Both are repaired, and seven others are still stale, as below.

## Capabilities

`run` is executed on that system and architecture by the job named under Evidence, `refused` has a diagnostic.

| | Linux x86_64 | macOS x86_64 | macOS arm64 | Linux arm64 |
| --- | --- | --- | --- | --- |
| Interpreter, C backend, WebAssembly | yes | yes | run | run |
| Native: numbers, storage, owners, streams | yes | yes | run | refused, E503 |
| Native: arguments, files, clock, `std::net` | yes | yes | run | refused, E503 |
| Native: `std::netx`, TLS | refused, E504 | yes | run | refused, E503 |
| `--object`, `--library` | yes | yes | run | refused, E503 |
| `--dynamic` | refused, E503 | yes | run | refused, E503 |
| `--no-linker` | yes | refused, E503 | refused, E503 | refused, E503 |
| Vectors for bytes | SSE2, AVX2 | SSE2, AVX2 | NEON | by the C compiler |
| Buffers kept for reuse | no | yes | run | no |
| Witness of functions and runtime | yes | yes | yes | nothing to judge |
| Check of the linked file | yes | yes | yes, the signature is not read | nothing to judge |

## Evidence

**A release is qualified by the runs on its own commit, not by this table.** `gh run list --commit SHA` shows them, and [DEVELOPMENT.md](DEVELOPMENT.md#qualifying-a-release) says which have to pass. What had run before the last commit:

| Where | What ran | Result |
| --- | --- | --- |
| CI, on `129231a` | every registered suite, Release and with sanitizers: 99 on Ubuntu 24 x86_64, 97 on macOS 15 x86_64, 96 on macOS 15 arm64 | passed |
| ARM Lab, macOS 15 arm64, `native`, `simd`, `network`, `interop`, `memory` | their suites, libraries called from C, the vectors, `api.ery` over HTTP and HTTPS | passed |
| ARM Lab, macOS 15 arm64, `benchmark` | the kernels and the operations on bytes beside `clang++ -O3` | passed. Nearly every kernel was unstable |
| ARM Lab, macOS 26 arm64, `smoke`, on `f9d85ae` | 8 suites, the same probes, and `api.ery` made by an installed compiler | passed |
| ARM Lab, Ubuntu 24 arm64, `smoke` | 8 suites and the probes by the interpreter and C | passed. No native code, E503 |

The Release job on macOS 15 x86_64 reached its limit of 20 minutes twice, so both jobs of that system have 30. The limits of the suites are unchanged.

**The planted defects** had not run as a whole since 0.9.1. Seven entries were stale and nine did not compile, each of which ended its part of the list. They are repaired under their old numbers. The 19 that need macOS had no job and have two now, on arm64 and x86_64.

## Limits and what remains

* **Linux on ARM64 has no native backend.** It needs a runtime of system calls and an ELF object of its own. For macOS, no suite makes the words of the runtime from host_source.c again.
* **Short calls of a library** on bytes take 11 to 15 ns against 2 to 7 for a C++ function, most of it the entry. A large PUT_BYTES takes 1.2 to 2 times as long as `memcpy`, since it moves 16 bytes at a time.
* **Kernels** ran 0.39 to 1.39 times as long as `clang++ -O3` on macOS 15 arm64, but nearly every row was unstable and claims nothing. `scan` was stable and 8% slower. `lend` was the slowest: some of its functions are made again with every check. The throughput and the latency of the server were not measured.
* **No more helpers were moved to Erydan.** Paths, diagnostics and the wording of records are still C.

# ARM Lab and CI Corrections · 2026-12-27

On top of `a1d54ed` (0.16.0), without a change of the compiler. `.github/workflows/arm-lab.yml` with tooling/arm_lab.cmake is described in DEVELOPMENT.md. The pinned CMake for Linux arm64 has the digest of Kitware's list, whose signature was not verified. `actions/upload-artifact` (MIT), pinned, is a dependency of that workflow alone.

* `forged_access`, case 31, changed a byte at a place that the allocator of 0.15.1 had moved. `infer` read examples/portable, a program of two files, one at a time. Both suites were repaired.
* The reports give the architecture, processor features and major versions only, as AGENTS.md demands. A maintainer decides whether more may be published.
* **Benchmarks** are whole processes on shared virtual machines. A spread above 5% claims nothing. Peak memory of a build is that of the direct child only.

# Native Independence and Portable Execution · 2026-12-27

Version 0.16.0, on top of `bd6e58e` (0.15.2). Host and target: `macOS 26 x86_64`, and WebAssembly in Node.js on it.

## What was added

1. **`--backend wasm --target wasm32-core`** makes a core WebAssembly module from validated EryIR, without C, another compiler or a library. The emitter and the check of the finished bytes are written in Erydan ([how](docs/internals/wasm.md), [why](docs/adr/032-portable-modules.md)). New codes: E509 (outside the profile), E510 (refused by the check), E411 (a slice of the host in the wrong place). The record is [build.v11](schemas/build.v11.json).
2. **A contract with the host, version 1** ([portable modules](docs/language/portable.md)): the exports, the exchange memory, the trap record, and one form for a function that answers a request. The frame of a request is in examples/portable/exchange.ery and no part of the compiler or the library.
3. **One application in two forms.** `handle` of examples/portable/service.ery runs as native code behind C and as WebAssembly behind examples/portable/host.mjs, which uses the standard interface of WebAssembly alone.
4. **What a command line means** is tooling/erydan/command.ery. The C for it is gone from the driver and is the reference of the suite `command`.
5. `driver/part.h` is tooling/erydan/part.h, since the compiler uses parts now.

**Operations.** Supported: arithmetic of every width with its traps, wrapping and bitwise operations, shifts, comparisons, conversions with those to an enum, calls, arrays, copies, slices and loans, the bulk operations on bytes, structs that own nothing, regions and `alloc`. Refused: owned buffers and structs with them, streams, arguments, files, sockets, the clock.

## New production code by language

| | Lines without empty ones |
| --- | --- |
| Erydan: the emitter (5 files), the check (3 files), the command line | 1,769 |
| C: tables of EryIR, choice of functions, memory, calls of the parts | 902, and 47 changed in other files |
| C removed from driver/main.c | 163 |

What is still C: the frontend, the validator, the interpreter, the C backend, the native backend and its witness, the runtimes, and of the driver files, processes, streams, sockets and the wording of build records. `stage` links the compiler as a whole, so those parts cannot become parts in the way that ADR 031 has.

## Evidence on `macOS 26 x86_64`

Release build without warnings, two jobs, one suite at a time. All passed on the finished sources: `core`, `protocol`, `driver`, `inspect`, `revision`, `archive`, `library`, `tools`, and the new `command`, `wasm`, `wasm_modules` and `wasm_host`. No other suite was run.

* **Generated programs:** 10,000 typed programs beyond those of the suite give the same value, or the same trap at the same place, in their evaluator, the interpreter, native code and WebAssembly: 5,908 values and traps of seven codes. The suite has 2,000 others.
* **One application:** 958 requests to `handle`, whole, cut, changed and with too little room, give the same bytes as native code and as WebAssembly. 168 calls hold the exports against every wrong window.
* **The check of modules:** of 32,208 changes of a byte it let 6,692 pass, and a sample of 419 of these was valid for the engine too.
* **The command line:** 3,424,684 command lines mean the same as with the C that was there before.
* **By way of C** (`-DERYDAN_C_PARTS=ON`): `command`, `wasm`, `wasm_modules` and the content of `wasm_host` pass, and three modules had the same bytes as with parts of machine code.
* **Defects:** the 18 of tests/defects_wasm.cmake were planted by hand in a copy. Four were not noticed at first, and `wasm` got a case for each. All 18 are noticed now.


## Limits and what remains

* **For CI, and never run:** Linux, macOS on ARM64, ASan and UBSan, the exhaustive campaigns, `tests/defects.cmake` as a whole. The new suites that need an engine exist only where the configure finds `node`. No workflow was changed.
* **No proof of meaning.** The check of a module is of its form. That it computes what the program does rests on tests, unlike native code with its witness.
* **One engine.** Modules ran in Node.js only. No other engine or validator was tried.
* **No WASI, WIT, component or `wasi:http`**, and no streaming of a request. The numbers of methods and the outcomes leave room for an adapter outside the module.
* **Next for the emitter:** owned buffers, which `std::http` and `std::json` need in part, and imports with a permission for each.
* **Speed was not measured**, neither of modules nor of the compiler. Every scalar is an `i64` in a local of its own, so modules are larger than they have to be.
* **For ARM64** the parts are made by way of C, which was built and tested here with `-DERYDAN_C_PARTS=ON`, for this host and not for that one. They will be machine code there once `emit_library` has that target. Nothing in them is for one processor.
* **Formatting** was not checked, as there was no clang-format.

# Native Memory and Server Performance · 2026-12-27

Version 0.15.2, on top of `b68b371` (0.15.1 and the inspection tooling). Host and target: `macOS 26 x86_64`. Not committed. Numbers are in [benchmarks/results.md](benchmarks/results.md).

## What changed

1. **Buffers of more than 1,024 bytes on macOS x86_64.** The adapters of `mmap` and `munmap` in `native/x64/darwin.c` keep released mappings of up to 256 KiB in seven classes, at most 1,792 KiB in all, and clear what is asked for at reuse ([rules](docs/internals/native.md#mappings-that-are-kept)). A buffer of 129 `u64` went from 4,142 to 30 ns. The runtime routines, their distances and their contracts are unchanged. The witness has new digests for the runtimes with buffers. Linux and ARM64 are as before.
2. **Byte sequences** (`native/x64/bulk.c` and the witness's own copy). `find` reads 64 bytes at a time and asks for AVX2 only from 8,192. `eq` and `prefix` use SSE2 alone and ask nothing: 401 → 316 and 404 → 322 bytes. `put` uses `rep movsb` from 1,024 bytes. `find` grew from 363 to 415 bytes and `put` from 141 to 164.
3. **`std::netx`.** `send` asks the system how much is queued only when the limit could be reached, in both copies of the runtime. That question was about 11 % of the samples of `api.ery`. The new suite `netx` holds the limit against what the system says.
4. **`std::http`.** The incremental parser passes over runs of plain characters in targets, names and values without going through its stages for each. The last byte that is there always takes the full way.
5. **`examples/backend/api.ery` stopped at a valid request.** A record had 168 bytes and needs 172, so an email of 93 to 96 bytes ended the server with E404, or put its last bytes under the next record. Every version with this example has that. `bench_api verify` has the request now and fails with the old example.
6. **Benchmarks.** `api_cpp.cpp` makes every check of `api.ery`, with its JSON reader in `api_json.hpp`. `bench_api same` compares two servers byte for byte. `bench_bytes` has GB/s where it said GiB/s, no rate for early answers, and a case that walks through memory.
7. **`tests/defects.cmake` could not configure its copy** since `runtime/` exists, as it did not copy it. It does now. Seven defects are new, of which two replace one whose text is gone.

## What was measured wrongly before

The local `build` directory was configured as Debug. A server is linked with the `libery_netx.a` beside its compiler, so `api.ery` was measured with a runtime without optimization, probably in the 0.15.1 record too. The slowness that 0.15.1 put down to short slices was not found: the sequences hardly appear in a profile, of which about 85 % is the kernel. All numbers of 0.15.2 are from `build-release`.

## Evidence on `macOS 26 x86_64`

Release build without warnings, one suite at a time, all passed: `core`, `protocol`, `facts`, `bulk`, `image`, `macho`, `darwin`, `macho_programs`, `spared`, `inline`, `forged`, `forged_memory`, `forged_network`, `http`, `backend_core`, `netx`, `library`, `revision`, `archive`, `inspect`, `driver`, `native`, `modules_native`, `memory_native`, `resource_native`, `network_programs`, `ready`, `library_programs`, `tools`, `x64_selection`, `x64_native`.

`api.ery` made natively and with the C backend, and `api_cpp.cpp`, each pass `bench_api verify`, and both of the first give the same bytes as the last for 288 requests. Of the new defects the four of the adapters and the one of `netx` were planted by hand, and `darwin` and `netx` noticed them.

## Limits and what remains

* **For CI:** Linux, ARM64, ASan and UBSan, the exhaustive campaigns and `tests/defects.cmake`, whose two new defects of `bulk.c` were never planted. The suite `netx` has never run on Linux.
* **Slower than 0.15.1:** `eq` and `prefix` of 64 KiB and more by 5 to 11 %; `find`, `eq` and `prefix` of 17 to 65 bytes by up to about 1 ns.
* **Still behind C++:** `find` 1.8x at 4 KiB and 1.2x at 64 KiB, `put` 1.2x to 1.9x at 4 KiB, one active connection by 5 to 7 % in throughput, and p50 and p99 at 63 connections.
* **Buffers above 256 KiB**, and all above 1,024 bytes on Linux, still cost a mapping each. Clearing takes most of the time from about 32 KiB.
* **A choice of the vector unit once per program** was not made: a program without buffers has no writable state for it. Shared routines for the sequences were not either, as `api.ery` has only 14 of them, about 4.4 KB.
* **`api.ery` is run by no suite of CTest**, only by `bench_api`, by hand.
* **Formatting** was not checked, as there was no clang-format.

# Native Performance Engine · 2026-12-27

Version 0.15.1, on top of `fe40f29` (0.15.0, preserving CI fixes). Host and target: `macOS 26 x86_64`.

## What was added

1. **Verified SIMD byte operations (EryIR 14)**:
   * Added read-only `FIND_BYTE`, `COUNT_BYTE`, `EQUAL_BYTES` and `PREFIX_BYTES` across EryIR, validator (`compiler/ir/rules.c`), library-only frontend builtins (`compiler/frontend/expr.c`: `bulk_find`, `bulk_count`, `bulk_eq`, `bulk_prefix`), interpreter (`interpreter/eval.c`), C backend (`compiler/backend/c/`), native backend (`compiler/backend/native/`), and independent witness (`compiler/backend/check/`).
   * x86_64 (`compiler/backend/native/x64/bulk.c`, mirrored independently in `compiler/backend/check/bulk.c`): SSE2 baseline with SSE2 first-16-byte fast path for `FIND_BYTE` (363 B), `EQUAL_BYTES` (401 B) and `PREFIX_BYTES` (404 B), branchless scalar tail for `COUNT_BYTE` (364 B), and runtime-checked AVX2 dispatch for remaining lengths of 8192 bytes or more (`CPUID(1)` `OSXSAVE`+`AVX`, `XGETBV(0)` XMM+YMM, `CPUID(7,0)` `AVX2`, `rbx` saved in `r10`, `vzeroupper` on exit). Zero out-of-bounds loads (including tails and guard pages), zero stack touches, exact-sequence witness verification starting with a `0x31` form refused by `check/decode.c`. Changed `Machine.length` in `compiler/backend/native/x64/x64.h` from `unsigned char` to `uint16_t` so sequences over 255 bytes are never truncated.
   * ARM64 (`compiler/backend/native/arm64/bulk.c`, mirrored in `compiler/backend/check/decode_arm64.c`): portable scalar sequences (11–13 words).
   * Standard library adoption with no new user syntax: `compiler/std/text.ery` (`equals`, `starts_with`, `find_byte`, `find_bytes`, new `pub fn count_byte`), `compiler/std/http.ery` (`equals`, `find_header`, `path_of`), and `compiler/std/json.ery` (`eq_slice`, `prefix_slice`, `find_ch`).
   * Updated `docs/internals/ir.md`, `docs/internals/native.md` and `docs/language/text.md`. Added 4 planted defects to `tests/defects.cmake`.
2. **Native code quality**:
   * `compiler/backend/native/x64/steady.c`: raised `WANTED` from 3 to 6 (hoists the 4th large constant `0x624dd2f1a9fbe77` in `mix::_ery_f0` into `%r12`) and checked commutative `arg[0]` constants (hoists `0x5555555555555555` in `collatz::_ery_f0` into `%rbx`).
   * `compiler/backend/native/allocate.c`: weight-primary spill victim selection (keeping hot loop values over short-lived branch temporaries) and stricter `prefer()`/`wish()` retention.
   * `compiler/backend/native/x64/select.c`: single-scalar `RETURN` move folding in `terminator()`. (`M_LEA` for `*3`/`*5`/`*9` was tested and reverted because the witness forbids `D_LEA` on non-address integer terms.)
   * `compiler/backend/native/facts.h`, `orders.c`, `facts.c` and `compiler/backend/check/witness.h`, `facts.c`, `meaning.c`: added `sums_within()`/`within()` and witness `narrow_fits()` to omit proven-safe narrow unsigned `ADD`/`SUB` range checks (removed redundant `fits()` checks on `c - 32u8` and `c + 32u8` in `bytes::_ery_f0`). Updated `tests/conformance/facts.c` expectations for the 3 cases where `narrow_fits` now participates in `OMIT_FIRST` checking.
3. **Performance infrastructure**:
   * Added `benchmarks/bytes_cpp.cpp` and `benchmarks/bench_bytes.c` (wired in `CMakeLists.txt` under `links_all`) comparing Erydan native byte ops against `clang++ -std=c++20 -O3` with warmups, alternating order, independent verification, compile/witness time, spills, text size and peak RSS.
   * Extended `benchmarks/native.c` with `Observer` compile/witness timing, spills, text size, `getrusage` peak RSS, and C++20 `-O3` support for handwritten kernels (`extern "C"` linkage; C++ compatibility casts in `benchmarks/checked.h` and `benchmarks/kernels/bytes.c`).
   * Recorded actual results on `macOS 26 x86_64` in `benchmarks/results.md`.
4. **Portable macOS toolchain**:
   * `CMakeLists.txt`, `driver/posix.c` and `driver/main.c`: removed baked build-machine `HOST_LD`/`HOST_SDK` absolute paths; `resolve_darwin()` resolves the active Apple linker and SDK path at runtime via `/usr/bin/xcrun --sdk macosx` with `execve`, minimal fixed environment, deadline, and `stat` validation while preserving `libery_netx.a` discovery and explicit errors. `strings build/erydan` confirms zero baked Xcode/SDK paths.

## Evidence on `macOS 26 x86_64`

Incremental Release build (`--parallel 2`, `-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow`, zero warnings), strictly sequential single-suite execution:

* `bulk_test`: passed (`copies followed: 79228, claims accepted: 6, refused: 36117`), including `PROT_NONE` guard-page boundary tests for lengths `0..16384` (both SSE2 `< 8192` and AVX2 `8192`, `16384`, `20480` rollover), unaligned offsets, early/mid/last/missing matches, aliasing, truncated sequence refusal, and interpreter vs native differential test.
* `facts_test`: passed (`calls: 3315, of which trap: 1729, forgeries: 707868`).
* `backend_core_test`: passed (`char literals, text, json, http incremental/chunked, web, netx contracts OK`).
* `http_test 20000`: passed (`requests: 20516, 3147, 2887, 10967, 7, 218, 3290`).
* `driver_test`, `revision_test`, `archive_test`: passed (exit 0).
* `ctest -j 1 -R '^(protocol|macho_programs)$'`: `macho_programs` passed (4.09 s, links real executables via runtime `xcrun`), `protocol` passed (11.48 s, verifies `erydan 0.15.1`).
* Previously passed before SIMD v2/facts-test update (not re-run after those two edits): `access_test`, `arm64_test`, `native_test` (5,345,682 calls), `spared_test`, `inline_test`, `darwin_test`, `library_test`, `macho_test`.
* Disassembly verified via `erydan build benchmarks/kernels/{bytes,parcel,stencil,collatz,mix}.ery --host`: `bytes::_ery_f0` omits `fits()` on `c - 32u8`/`c + 32u8`, `mix::_ery_f0` hoists all 4 constants (`%r11`, `%rbx`, `%rbp`, `%r12`), `collatz::_ery_f0` hoists `0x5555555555555555` into `%rbx`.
* `bench_bytes` (7 alternating rounds vs `clang++ -std=c++20 -O3`, peak RSS 3,536 KiB): `len=65536 early` dropped from ~128 ns (v1) to 3.00–3.20 ns vs C++ 4.20–4.60 ns (0.70x–0.76x); `len=64`/`65` avoided CPUID overhead (4.89–6.84 ns, `count`/`eq`/`prefix` 0.34x–0.96x); `len=31 eq`/`prefix` 3.67 ns vs 12.26/26.16 ns (0.30x/0.14x); `len=65536 miss/eq` `count` 1,030.00 ns (63.63 GB/s) vs 13,171.20 ns (0.08x), `eq`/`prefix` 0.91x–0.93x, `find` 1,139.40 ns vs 746.20 ns (1.53x).
* `bench_native` (5 alternating rounds vs `cc -O2` and `clang++ -O3`, peak RSS 7,776 KiB): 0 spills on 10 of 12 kernels (`relay` 3/29, `parcel` 14/65); native vs `clang++ -O3` is 0.24x–0.43x on `churn`/`relay`/`parcel`, 0.76x on `primes`, 0.91x–0.92x on `collatz`/`stencil`, 1.02x–1.19x on `split`/`scan`/`bytes`/`mix`/`gcd`/`lend`.
* `examples/backend/api.ery` (`--host --app --allow-net --allow-files`, object 132,200 B, executable 165 KiB) passed full `bench_api verify`; alternating 1.5 s probe vs `api_cpp` (`-std=c++17 -O3`, executable 35 KiB): 42,303 vs 47,379 req/s (`1/1`), 139,779 vs 173,736 req/s (`63/63`), 36,149 vs 42,739 req/s (`JSON(10)`).

## Unverified targets & remaining limitations

* **CI-only (not run locally)**: Linux x86_64, macOS ARM64 execution, full Release and ASan/UBSan qualification, exhaustive differential campaigns, mutation/planted-defect verification (`tests/defects.cmake`, including the 4 new defects), large benchmarks and stress tests.
* **Stateless `cpuid` threshold**: without writable global cache in position-independent machine code, AVX2 dispatch queries `CPUID`/`XGETBV` per call and is gated at remaining length >= 8192 bytes; `len=4096 miss/eq` `find` therefore runs SSE2 (133.78 ns vs libSystem `memchr` 36.17 ns) and `len=65536 miss/eq` `find` is 1.53x vs `memchr`.
* **Short-slice HTTP overhead**: `api.ery` (`--host` native) at `63/63` is 139,779 req/s vs `api_cpp -O3` 173,736 req/s (and lower than 0.14.0 `--backend c -O2` 179,028 req/s) because short header/path comparisons execute the full inline bulk sequences.
* **No cross-block live-range splitting**: implementing it requires extending the `Claim` format and witness transition tracking; left for a future version.
* **`stencil::_ery_f0`**: inner loop 2 still emits `leaq (%rsp), %rdx; movq -0x8(%rdx,%rdi,8), %r9` because `storage.c` checks negative displacement against frame bounds.
* **C backend & Apple tools**: `HOST_CC` remains CMake-configured for the C backend; macOS linking still requires installed Apple developer tools (`xcrun`, `ld`, SDK).
* **`benchmarks/api_cpp.cpp`**: pre-existing file fails `bench_api verify` on duplicate-email `409 Conflict` (returned `201 Created`). Not modified in 0.15.1.
* **Not re-run after final SIMD v2/`facts.c` edits**: `native_test`, `arm64_test`, `access_test`, `spared_test`, `inline_test`, `darwin_test`, `library_test`, `macho_test`.

# Native Self-Hosting and Interoperability · 2026-12-27

Version 0.15.0, on top of `1e56ac0`. Host and target: `macOS 26 x86_64`.

## CI corrections after `c7973c7`

* tests/conformance/driver.c passes `false` for `with_netx` in the four calls of `link_native`. The calls are compiled on Linux only, so macOS did not notice.
* `campaign_compose` overran its deadline on the macOS Intel runner. Its range is now shared with `campaign_compose_rest`: the same programs, deadlines and total minimum (12,750 each), with the C comparison and the complete builds once.
* Open: Linux has not compiled past driver.c in the runs inspected, so later errors there would still be unseen. Neither half of compose has run in full.

**Written in Erydan:** the standard library (compiler/std), the tool `digest`, and of the driver SHA-256 and the archive of a library (tooling/erydan/sha256.ery, revision.ery, archive.ery). No further utility was moved in this version.

**Compiled directly to verified machine code:** revision.ery with sha256.ery, and archive.ery, on x86_64 macOS (run here) and x86_64 Linux (configured, not run). `stage --native` uses `emit_library`. Other hosts and `-DERYDAN_C_PARTS=ON` use `emit_c_part`.

**Still in C:** the frontend, validator, interpreter, both backends, the witness, the driver, `stage`, runtime/netx, and beside the parts the chunk loop of SHA-256 and the copy of the object into its archive.

What else was added:

* `--dynamic` on macOS x86_64, checked by `witness_macho_dylib` (check/macho.c), record [build.v10](schemas/build.v10.json), tamper test tests/conformance/dylib.c.
* `ERY_ABI_VERSION` in generated headers, a Swift client, `cmake --install`, and discovery of `libery_netx.a` from the place of the compiler.
* tests/defects.cmake follows the changed lines of check/macho.c and has four more defects. One of its older ones, of the jump through a pointer, no longer matched the source before this change and was corrected.

Verified here (incremental Release, 2 jobs, one suite at a time): `revision`, `archive`, `library`, `library_programs` (C, C++, Rust, Zig, Swift, dynamic library), `darwin`, `macho`, `driver`, `protocol`; `revision` and `archive` also with `ERYDAN_C_PARTS=ON`; an installed copy built examples/backend/api.ery.

**Not verified:** every other suite, Linux, ARM64, sanitizers, exhaustive campaigns, performance, and the planted defects (none was run). CI has to run them.

**Not done:**

* Native libraries for ARM64 are still refused (E503). They need ARM64 entries and their own check.
* No work on the speed or size of machine code, and no claim about them. The parts that moved from C to machine code were not measured.
* A packaged compiler still depends on the linker and SDK paths of the machine that configured it, and on macOS `--dynamic` and `--host` need them.
* check/macho.c is past 700 lines. It was reviewed: it still has one responsibility, the files around the code on macOS.

# Native Network Core · 2026-12-27

Version 0.14.1, on top of `78fddff` (0.14.0). Primary target: `macOS 26 x86_64`, preserving Linux and Apple Silicon compatibility.

What was added:

* **Native `x86_64-macos` lowering for EryIR 13 `std::netx`** (`NETX_BIND`, `NETX_CONNECT`, `NETX_ACCEPT`, `NETX_RECV`, `NETX_SEND`, `NETX_WAIT`, `NETX_CTL`, `NETX_TLS_CONFIG`, `NETX_RESOLVE`): `examples/backend/api.ery` compiles directly through `--host` with the native machine-code backend, with no generated C, no external C compilation of user programs, and no silent fallback. `compiler/backend/native/profile.c` allows `NETX_*` only on `x86_64-macos`; `x86_64-linux` and `aarch64-macos` keep `E504`, `aarch64-linux` keeps `E503`, and `--allow-net` (`E017`) is preserved.
* **Shared precompiled `netx` runtime (`runtime/netx/`)**: `netx_internal.h`, `netx_core.c`, `netx_dns.c`, `netx_tls.c`, and `netx_abi.c`, compiled once at Erydan build time into `libery_netx.a` (with `-mmacosx-version-min=13.0` on macOS). `driver/netx.c` now delegates to `runtime/netx/`, removing the duplicated `driver/netx_tls.c` and `driver/netx_internal.h`.
* **System libraries linked for native `x86_64-macos` `std::netx` binaries**: `/usr/lib/libSystem.B.dylib` (including `dns_sd.h` / `DNSServiceGetAddrInfo`), `Security.framework`, and `CoreFoundation.framework`. Non-`netx` binaries keep the exact existing 4-segment `libSystem`-only link and Mach-O verification unchanged.
* **Independent witness & Mach-O verification**: `compiler/backend/check/storage.c` (`netx_checked`) independently validates operand counts, `VIEW`/`LOAN`/`u64` parameter rules, `rdi..r8` register assignment, `LINK_EXTERNAL(EXTERNAL_NETX_*)` call targets, and memory invalidation. `compiler/backend/check/runtimes.c` allows `EXTERNAL_NETX_*` relocations only in generated functions (`l->at < t->entry`) and skips them when hashing runtime libSystem calls. `compiler/backend/check/macho_netx.c` verifies native `netx` executables against `unit.o` (strict header, load-command allowlist, 3-dylib allowlist, no RWX segment, `__LINKEDIT` bounds, `LC_MAIN` offset, byte-for-byte `unit.o` `__text` match, chained-fixup libSystem imports, and exact `LC_SYMTAB` target matching for every `_ery_netx_*` call).
* **Defect fixes** (synced across `runtime/netx/`, `compiler/std/netx.ery`, and `compiler/backend/c/netx.c` + `netx_tls.c`):
  * Effective `set_high_water` backpressure: `send` queries pending bytes (`SO_NWRITE` on macOS, `TIOCOUTQ` on Linux), caps writes to `high_water - pending`, returns `Again` with write-readiness bit (`2`) when at/above `high_water`, guards in-flight TLS writes with `tls_blocked`, and applies `SO_SNDBUF` on `set_high_water`.
  * End-to-end `connect_until` deadlines including DNS: added `netx::set_connect_deadline` (`NETX_CTL` cmd `17`), consumed and cleared on entry to `connect`/`resolve` and cleared defensively after `connect`.
  * Asynchronous Darwin `DNSServiceGetAddrInfo` (`runtime/netx/netx_dns.c`, `compiler/backend/c/netx.c`): passes `kDNSServiceFlagsTimeout | kDNSServiceFlagsReturnIntermediates`, filters records with `kDNSServiceFlagsAdd`, tracks IPv4/IPv6 completion, enforces a finite default deadline (5 s) when no caller deadline is given so negative lookups never hang in `poll()` (root cause found during verification via `sample` stack capture on `nonexistent.invalid`), supports cooperative cancellation/shutdown, and always calls `DNSServiceRefDeallocate`.
* **Build version**: bumped `CMakeLists.txt`, `driver/main.c`, and `tests/differential/cli.cmake` to `0.14.1`.

Verification on `macOS 26 x86_64` (incremental Release, max 2 compile jobs, 1 check at a time):

* `erydan`, `libery_netx.a`, `backend_core_test`, and `macho_test` built cleanly with `-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow` and zero warnings (including zero macOS version-min linker warnings).
* `erydan build examples/backend/api.ery --host --app --allow-net --allow-files --out ... --json`: succeeded (`version: 8`, `target: x86_64-macos`, object 128,886 bytes, executable 164,832 bytes; `otool` confirms only `libSystem.B.dylib`, `Security.framework`, `CoreFoundation.framework`, and zero RWX segments).
* Live HTTP smoke test of native `api.ery`: dual-stack `::` listen, IPv4 `127.0.0.1` and IPv6 `[::1]` `GET /health` 200, `POST /users` 201, duplicate 409, `GET /users/1` 200, `404`/`405`/`415`/`422`/`400`, graceful `SIGTERM` exit 0.
* Live HTTPS/TLS 1.2 smoke test of native `api.ery` with CA + leaf cert: untrusted client refused (`Refused`), trusted CA native Erydan client passed over `127.0.0.1`, `localhost`, and `::1`, graceful `SIGTERM` exit 0.
* Live defect-fix verification across native `--host`, interpreter, and `--backend c` (each run separately with 30 s external timeout and progress markers): all 3 exited 0 in under 1 s covering expired `connect_until` deadline, `resolve("localhost")`, `resolve("nonexistent.invalid")`, `set_high_water(4096)` partial write + `Again` (`watch_write`) + drain, `cancel(h)`, and `live_count() == 0`.
* `backend_core_test`: passed (all 9 `NETX_*` ops emit and pass witness on `x86_64-macos`; `E017` preserved; `E504` preserved on `x86_64-linux` and `aarch64-macos`; `E503` preserved on `aarch64-linux`).
* `macho_test`: passed (`166567` forged files refused).
* Focused `macho_netx` tampering check against native `api.ery`: valid image accepted; `__text` flip, RWX segment, corrupted dylib path, and all 64 redirected relocations refused.

Not run locally (CI only):

* Full Release/ASan/UBSan qualification, `fast`/`pr`/`local` full gates, Linux execution (including OpenSSL), ARM64 execution, exhaustive fuzzing, stress tests, and benchmarks. No performance claims are made for 0.14.1.

Remaining limits & dependencies:

* Native `std::netx` on `x86_64-macos` depends on the precompiled `libery_netx.a` runtime archive built by CMake from `runtime/netx/` (and public `libSystem.B.dylib`, `Security.framework`, `CoreFoundation.framework`). It is not yet implemented for `x86_64-linux` or `aarch64-macos` (`E504`).
* Linux `std::netx` continues to use `getaddrinfo` (no async DNS deadline cancellation beyond pre/post checks) and optional OpenSSL when configured (no interpreter TLS without OpenSSL).
* Darwin `DNSServiceGetAddrInfo` uses a 5 s default timeout when the caller sets no deadline.

# Backend Development Core · 2026-12-27

Version 0.14.0, on top of `680ba68` (0.13.0). Primary platform: `macOS 26 x86_64`, preserving ARM64 and Linux compatibility.

What was added:

* **Character literals** (`TK_CHAR` in `compiler/frontend/lexer.c`, `expr.c`): `'a'`, `'\r'`, `'\n'`, `'\t'`, `'\\'`, `'\''`, `'\0'`, `'\xHH'`, participating in contextual integer inference alongside numeric literals. `\0` is also accepted in byte literals, `\'` is not.
* **`std::text` extensions** (`compiler/std/text.ery`): `equals_ascii_ci`, `starts_with_ascii_ci`, `find_byte`, `find_bytes`, `contains`, `trim_ascii`, `split_once`, `parse_u16`, `parse_i64`, `format_i64`, `append`, `append_byte`, `append_u64`, `append_i64`.
* **`std::json`** (`compiler/std/json.ery`): strict bounded RFC 8259 decoder and encoder over `u8[]`/`mut u8[]` with zero heap allocation, depth limit 32, full `\uXXXX` and UTF-16 surrogate pair decoding, exact checked `u64`/`i64` parsing, trailing-garbage rejection, control-character escaping, and `bulk_put` run copies.
* **`std::http` extensions** (`compiler/std/http.ery`): incremental `StreamParser` (`parser_new`, `parse_step`, `parse_stream_step`, `parsed_request`) scanning each byte at most once; chunked transfer-encoding decoder (`chunk_new`, `chunk_next`); streaming response writers (`write_head`, `write_chunked_head`, `write_chunk`, `write_chunk_end`, `respond_json`); `find_header`, `path_of`, `query_of`, `query_param`, `route_match`, `route_param`; additional status reason phrases while preserving existing `http::parse`/`http::respond` contracts (including `304`).
* **EryIR 13 & `std::netx`** (`NETX_BIND`, `NETX_CONNECT`, `NETX_ACCEPT`, `NETX_RECV`, `NETX_SEND`, `NETX_WAIT`, `NETX_CTL`, `NETX_TLS_CONFIG`, `NETX_RESOLVE`): dual-stack IPv4/IPv6 sockets, DNS via `getaddrinfo`, scalable generational opaque handle table up to `NETX_SOCKETS = 4096` (beyond the legacy 64-socket `std::net` table, which stays unchanged), persistent `kqueue` on macOS / `epoll` on Linux / `poll` fallback, `EVFILT_SIGNAL` (`SIGINT`/`SIGTERM`) graceful shutdown, `EVFILT_USER` cancellation wakeup, backpressure (`SO_NWRITE` / writable transitions), deadlines, and public Darwin `Security.framework` TLS 1.2+ (`SSLContext` + `SecTrustEvaluateWithError` hostname verification + `SecPKCS12Import` + PEM/DER custom CA anchors) with optional OpenSSL provider on Linux. Handled in `compiler/backend/c/netx.c`, `compiler/backend/c/netx_tls.c`, `interpreter/netx.c`, `driver/netx.c`, `driver/netx_tls.c`, and `driver/netx_internal.h`. Enforces `--allow-net` (`E017`) and `inspect --schema 8`; native backend rejects `std::netx` with `E504` (no silent fallback).
* **The SHA-256 of the driver and the archives of libraries are written in Erydan** (docs/adr/031-erydan-in-erydan.md). `stage` makes C of tooling/erydan/revision.ery and archive.ery while Erydan is built, and driver/sha256.c and archive.c only call it. `erydan_part` in CMakeLists.txt adds another. On `macOS 26 x86_64` in Release: digests equal to those of the C before for 3,310 inputs, with ASan and UBSan too, and no slower. Archives are byte for byte those of the C before, for both systems. New suites `revision` and `archive`. Not run: other hosts, the gates, and a cross build, which now needs an emulator. Next is the JSON of driver/inspect.c, which needs a form for what it reads from a program.
* **Local workflow profile**: added `local` label to `tests/profiles.cmake` and `tooling/gates.cmake` (incremental Release build, max 2 compile jobs, 1 suite at a time; excludes `arm64`, Linux-only suites, cross-target checks, exhaustive campaigns and large generated workloads). Updated `AGENTS.md` and `DEVELOPMENT.md` so full Release + ASan/UBSan qualification, Linux/ARM64 validation, cross-compilation and exhaustive campaigns remain CI-only. All existing `fast`, `pr`, `full` labels and CI workflows are unchanged.
* **Defects fixed during local validation**: offset Mach-O symbol table lookup by `iextdefsym` (`dysymtab + 16`) in `driver/archive.c` so `global_symbol()` and Mach-O archives index exported symbols instead of local `_ery_f*` entries; delegated `text::append` to `text::put` in `compiler/std/text.ery` so `bulk_put` stays singular for `bulk`; renamed `StreamParser.method` to `verb` in `compiler/std/http.ery` so `Request.method` stays unambiguous for `infer` on `examples/system/server.ery`; reordered `save_parser` in `examples/backend/api.ery` to read unique `p.line_end` before `p.stage` for `infer`; aligned `tests/conformance/whole.c` and `tests/conformance/modules.c` with 0.14.0 escapes and standard library count.
* **`std::web`** (`compiler/std/web.ery`): `Context`, routing, path param extraction (absolute offsets into the request buffer), query/header lookup, `is_json_content`, and middleware headers (`X-Request-Id`, `X-Content-Type-Options: nosniff`) with JSON error helpers. `compiler/frontend/link.c` now resolves transitive `std::` imports only for actually imported standard modules.
* **`examples/backend/api.ery`**: real dual-stack HTTP/HTTPS API implementing `GET /health`, `GET /users`, `GET /users/:id`, `POST /users` (strict JSON validation, `400`/`404`/`405`/`409`/`415`/`422`/`413`/`431` JSON errors), persistent keep-alive, incremental parsing, reusable response buffer (avoiding per-request `own(u8, 8192)` allocation), `>64` concurrent sockets, and graceful `SIGTERM` shutdown.
* **`tests/conformance/backend_core.c`**: registered CTest suite `backend_core` covering char literals, `std::text`, `std::json`, `std::http` incremental/chunked/routing, `std::web`, and `std::netx` `E017`/`E504` contracts.
* **`benchmarks/api_cpp.cpp`** and **`benchmarks/bench_api.c`**: equivalent optimized C++17 server and macOS `kqueue`/TLS benchmark + functional verifier.

* **Documentation**: README.md is now for new readers and holds no version news. Commands, options, exit statuses and record versions moved to docs/cli.md. The audit of the tests of 0.9.0 was removed. The rules are in AGENTS.md under Documentation scope. text.md, network.md and modules.md in docs/language describe the modules as they are now, and json.md is new. docs/architecture.md says what is written in Erydan.
* **Found while documenting, not changed**: `netx::set_high_water` stores its number and nothing reads it. The interpreter has no TLS on Linux, only emitted C has. `netx::connect_until` has no deadline while the host looks up a name.

Measured on `macOS 26 x86_64` (see `benchmarks/results.md`; collected before the `driver/netx_tls.c` split, `text::append` delegation, and `StreamParser.verb` rename): `api.ery` matches or exceeds the equivalent `-O2` C++17 server across `1/1`, `63/63`, `1/256`, `64/256`, `256/256`, `1/500`, IPv6 `::1`, TLS 1.2 HTTPS (`35,240 req/s` vs `32,971 req/s`), and `GET /users` JSON(10) (`45,336 req/s` vs `43,564 req/s` after eliminating a per-request buffer allocation). Legacy `examples/system/server.ery` shows no regression (`170,452 req/s` native, `178,042 req/s` C backend at `63/63`).

Limits & remaining items:

* `std::netx` is supported by the interpreter and the C backend (`--backend c --app --allow-net`); the native x86_64 and ARM64 backends refuse it with `E504`. Existing `std::net` remains unchanged on native x86_64 (`64` sockets).
* Darwin TLS uses `Security.framework` `SSLContext` (TLS 1.2, strict `SecTrustEvaluateWithError` certificate and hostname verification). Linux OpenSSL integration is compiled optionally when `OpenSSL` is found at configure time and was not executed on Linux here.
* Local validation on `macOS 26 x86_64` (Release, `--parallel 1`): `local` profile passed 47/52 on first run; all 5 failures (`bulk`, `infer`, `whole`, `modules`, `library_programs`) were fixed and re-passed sequentially alongside `backend_core` and `http`. Live HTTP/HTTPS integration test of `examples/backend/api.ery` passed (IPv4/IPv6 dual-stack, keep-alive, 1-byte incremental parsing, JSON, `400`/`404`/`405`/`409`/`415`/`422`, 200 concurrent sockets, untrusted cert refused, trusted CA Erydan client and `curl --cacert` over IPv4/`localhost`/IPv6, graceful `SIGTERM` exit 0).
* Not run locally (CI only): full Release and ASan/UBSan qualification, Linux and ARM64 validation, cross-compilation, exhaustive differential testing, large mutation campaigns and stress tests. Release qualification requires CI to pass the complete matrix.

# Darwin Native Core · 2026-12-27

Version 0.13.0, on top of `5f45c71` and the Native Platform Core below. The decisions are in docs/adr/030-darwin-native-core.md, the contracts in docs/internals/native.md and targets.md, what is trusted in docs/security-model.md, numbers in benchmarks/results.md.

What there is:

* **`aarch64-macos`**: numbers, structs, storage, regions, owners and the standard streams, with an encoder, a runtime, a decoder and an account of the processor of its own. Arguments, files, sockets and the clock are E504, libraries and `--no-linker` E503. The record is schemas/build.v9.json.
* **`--host`** builds for the system at hand. `--native` still means x86_64-linux.
* **Waits on macOS x86_64** ask one kqueue that the program keeps. A first version read it from a wrong place in the state and crashed on macOS. A hosted job found that, and it is repaired.
* **Short functions** are put in the place of their calls, by the generator and again by the witness, and their steps are folded when the call gives constants. Loops test at their end, keep constants in registers and prefer registers for what is used in them.
* **Names** `_ery_fN` for functions in objects for macOS.
* **tooling/erydan/digest.ery**, SHA-256, is the first tool in Erydan. C stays the reference.

Defects found and repaired on the way:

* The check of a linked file took the first symbol for the entry after the local names were added, and refused every program that the linker of macOS made. The library test had the same mistake.
* A function for ARM64 with a frame above a page that saves an odd number of registers was refused with E505, benchmarks/kernels/stencil.ery among them. `arm64` now has every such frame around one, two and three pages.
* `runtime_2` and `runtime_3` of version 0.12.0: these suites take about 110 s on a usual hosted Mac of a limit of 170 s, and all four reached it on one that was two to four times slower, where they are killed. They are eight suites now with the same cases. That the kill of 0.12.0 was the same is likely and not proven.
* Eleven planted defects no longer matched the code. They do again.

What is planted: 654 defects on Linux, 661 on macOS. The 19 for short functions and the 24 for ARM64 were each seen to be noticed. The whole list was not run for this version, nor were the eleven that were brought back.

Limits, for the next release:

* **ARM64:** in `lend` and `stencil` the witness refuses the first code of a function with "an element is not read as it must be", so it is made again with every check. The result is right and slower. An element at a constant distance behind an indexed one in an array of the frame is where to look.
* **ARM64** uses the selection for x86-64, and nothing was measured there.
* Behind C at `-O2` with the same checks: `parcel` 1.49, `bytes` 1.32, `stencil` 1.26, `collatz` 1.25 and `mix` 1.15 times as long. `bytes` needs several bytes at once, which was not begun.
* A register keeps one value for its whole life: there is no splitting of live ranges beyond what loops keep.
* 64 sockets stay the most. An executable for macOS needs the system's linker, whose time was not measured again.
* No comparison with C++ was made, only with C at `-O2`.

# Native Platform Core · 2026-12-26

Version 0.12.0, on top of `5f45c71`. Native code for macOS on x86_64, `--backend native --target x86_64-macos`. The decision is in docs/adr/029-native-macos.md, the contracts in docs/internals/native.md#macos and docs/internals/targets.md, what it trusts in docs/security-model.md, the record in schemas/build.v8.json.

What there is:

* The functions are those of Linux, byte for byte. Each `syscall` of a runtime is a call of an adapter behind it (native/x64/darwin.c) that asks libSystem and answers as the kernel of Linux would. No instruction enters the kernel, and an object names only what its program needs.
* native/macho.c writes the object. The linker and the SDK that `xcrun` names at configure time make the executable. check/macho.c checks both, and check/runtimes.c, taken out of object.c, knows the runtimes of both systems and each function of the system that they call.
* Libraries and objects for C too, from any host with files. The two adapters for memory put `errno` back to what the caller had, whether the system refuses or not, in calls that return and that trap.
* `--native` still means Linux, and no published record changed.

Measured on macOS 26 x86_64, see benchmarks/results.md: the driver builds the server in 0.42 s against 1.21 s by the C backend, with a peak of 32 MiB against 61. Programs run with 1.7 to 2.0 MiB. Beside emitted C at `-O2` a stream is copied equally fast, count.ery takes about 1.6 times as long without the start of the process, the kernels take from 0.2 to 1.6 times as long, and the server answers 4% fewer requests with 63 connections and as many with fewer.

Compatibility: for Linux, 335 builds of this compiler and of the one before it, of every example, kernel and fixture, without a linker, as objects and as libraries, were compared: 186 have equal files and records, 149 are refused equally and none differs.

Qualification:

**Not qualified.** The full gates were started once on the final tree and stopped by hand during the Release suites. The publication check and the Release build passed, and four suites of 74. `runtime_2` and `runtime_3` ended with "Subprocess killed" after 84 and 34 seconds, before the stop. Why is not known, and they were not run again. The sanitizer build was never made, so nothing of this version was run under ASan or UBSan.

On macOS 26 x86_64, Release, two at a time:

* After the last change to the compiler, which was that for `errno`: `darwin`, `library`, `library_programs`, `macho`, `macho_programs`, `direct` and `network_programs` pass, and `image` and `witness` in a copy of the sources. The checks for `errno` fail without the repair.
* Before it: `native_code`, `guard`, `abi`, `modules_native`, `streams_programs`, `streams_random`, `access_programs`, `scalar_native_0`, `campaign_memory`, `sockets`, `protocol`, `driver` and others pass. The other parts of the scalar suite and the other campaigns were not run.
* Planted defects: of the 31 that are new or moved, 30 are noticed by short suites. 384 and 593 were not at first, and `macho` now has a test for each: a link to a routine that the runtime lacks, and bytes behind the last name. 592 was taken out, as no runtime has a place where it could matter. The other defects of the list were not run.

Limits:

* Nothing was executed on Linux, for want of such a system. Linux results here are cross-emission only.
* There is no hosted job for macOS x86_64. The one for macOS runs on arm64, where the driver refuses native programs and code is only made and checked.
* No `--no-linker` for macOS, no names for a debugger or profiler, no signature, and macOS 13 or later.
* A build needs the developer tools. A later linker may write something that the check does not list. Then a build fails with E505, and `macho_programs` shows it.
* `net::wait` asks `poll` in native code. Emitted C has a queue on macOS, which is faster with many idle connections.
* On macOS no limit of the system refuses memory to a program, so a whole program with E406 is shown on Linux only. The adapters and a library are tested with refused mappings.
* arm64 is refused with E503, and nothing about it was built or run.

Files above 700 lines were reviewed. native/x64/darwin.c (703) is the byte tables of the adapters and what joins them, one responsibility. tests/conformance/library.c (790) holds the diagnostics, the forged objects and the calls of a library. The calls could become a file of their own if it grows.

Next: a run of the suites on Linux x86_64, and the hosted jobs.

# Sockets on macOS · 2026-12-26

On top of `34616f9`. The C backend and, for two repairs, the host of the interpreter. EryIR, the native backend, its runtimes and the schemas are as they were.

Changed: a program with `net::wait` keeps a kqueue on macOS and tells it only what changed since the last wait. `poll` stays the reference, asks for a single socket, answers after any failure of the queue, and is used while a quarter of the asked sockets or more had an answer the last time. compiler/backend/c/ready.c has the rules. `-DERY_KQUEUE=0` for the C compiler leaves only `poll`, which is also all there is on every other system.

Measured on macOS 26 x86_64, see benchmarks/results.md: 62% more requests and half the p99 with 8 of 63 connections active, 26% more with one, no difference with all 63 or with one alone. A queue without the rule of a quarter was rejected: the p99 of a full server was 629 microseconds and not 365.

**Two older defects of sockets on macOS are repaired**, in the interpreter's host (driver/network.c) and in generated C. `network_programs` failed there for them:

* A refused connection was given as `Ok`: macOS answers a second `connect` with EISCONN then too. A connection that was begun is now asked whether it is ready, and then for its error with SO_ERROR.
* `accept` without a free descriptor dropped the connection, against docs/language/network.md. Whether there is one is asked first, with a kqueue that is closed at once, and the queue of the waits gives its own back for it. Another process can still take the last entry of the system's table between the two calls. As on Linux the answer is `Exhausted` also if nobody waits. It costs a few microseconds for each new connection, 66 to 69 before and 70 to 75 now in a client that connects for each request, and nothing for a request.

All of it is for macOS only. The C of server.ery without the parts for macOS compiles to the same instructions as that of `34616f9`.

Two programs of the tests took for granted what no contract says, and failed at times on macOS: loopback.ery that a full socket is full at once (5 of 60 runs), wait.ery that two sockets are ready in one answer. They wait for it now. The checks stayed.

Tested on macOS 26 x86_64, Release: `ready`, `network_programs`, `network`, `forged_network`, `network_generated` and `http` pass, the first two with ASan and UBSan too. tests/fixtures/system/connect.ery and exhaust.ery fail on `34616f9` in both engines. `ready` compares waits with `poll` on real sockets, for both ways to wait, and covers deadlines, signals, the end of connections, refusals, descriptors that are used again, the last descriptor, a queue that fails and load that goes from none to all sockets and back while connections come and go. Fourteen defects planted by hand in the generated C are each noticed. They are not in tests/defects.cmake, which runs on Linux, where this code is not compiled. Choosing the queue or `poll` at other times changes no answer, and no suite notices it.

Not run: Linux, arm64, the full gates, a fixed rate of requests and long runs.

Next: the hosted jobs of both systems.

# Build and Validation Performance, unfinished · 2026-12-26

Scalar and campaign suites run `ERYDAN_LANES` C compilers at once, 2 unless stated, and take as many of CTest's places. The goal of a 70% shorter full run was not met or measured. Most of its time is C compilation of generated programs and the emulation of the runtimes. DEVELOPMENT.md describes the options.

# Native Performance Core · 2026-12-26

Version 0.11.0, on top of `3318f1f`. Decisions are in docs/adr/027-bulk-bytes.md and 028-direct-executable.md, the contracts in docs/internals/ir.md, docs/internals/native.md and docs/language/text.md, and what they do not protect from in docs/security-model.md. Where older sections below disagree with this one, they describe earlier versions.

Repaired, each from a test that failed without its repair, and each with a planted defect:

* **`witness_object` read a library's entry out of bounds** when the entry lay past the text. compiler/backend/check/library.c compares it first. Test: `library`.
* **`http::respond` wrote a body for 204 and 304.** It writes none now. Test: `http`.
* **server.ery ended with 4 when the system had no memory for a wait.** It pauses and goes on without the wait, looking at every place in turn. benchmarks/http_c.c does the same. Test: `network_programs`, where tests/differential/starved.c refuses the calls of the system.

Implemented:

* **PUT_BYTES, EryIR 12**, puts the bytes of one parameter into another or none if they do not fit. It never traps. `text::put` and `std::http` use it. Native code copies 16 bytes at a time with one sequence of 141 bytes, which the witness knows only as a whole. Both operands have to be parameters, so the rule for loans of a call shows that they are apart.
* **Calls that give a constant are left out** if the function takes nothing and has no instruction but its constant. The witness looks at that function itself.
* **`--no-linker`** writes the ELF64 executable for Linux x86_64 without a tool. The witness checks the file as the linker's is checked and knows every byte of it. Without the option nothing about a build changed. Objects and libraries are as before.
* **server.ery** no longer searches all its places in each turn.
* **Schema** build 7, for `--no-linker`. No published version changed.
* **`emit_program`** in include/erydan/ery.h gives the object and the executable at once.

Measured, and what was decided by it. Numbers are in benchmarks/results.md:

* A request of server.ery costs 4,948 instructions outside the system, 7,436 before. The goal was fewer than 5,000. The same in C by hand costs 2,170, so more than twice as many are left, and 640 of them are the routine for a wait, which looks at all 64 sockets.
* That was 2 and 5% more requests with 63 connections in two runs, as the system does most of the work. Two copies of the same machine code differed by 5% in a third, so the gain is not shown to be more than noise. The p99 with that load was higher than that of 0.10.0 in both runs, 1,311 to 1,188 and 1,425 to 905 microseconds. Whether that is noise is open. Native code is 3 to 5% behind C by hand from GCC there, and 8% behind that from Clang. With 16 connections two runs contradict each other, and no order can be given.
* `rep movsb` was not taken. It is ahead only from about 4 KB on. Words of 8 bytes are never ahead of SSE2 by more than the noise.
* **Code is still made by one thread.** All stages up to the object take 12 ms for 9,597 lines and 133 ms for 95,881, and the server's build is 5 ms without a linker. Threads would save at most a few milliseconds for the programs that exist, and would need an arena, working memory and a witness for each. So artifacts for several counts of workers were not compared: there is one.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* **All 74 suites pass in three of four builds, and 73 in the fourth**: GCC, Release and Debug with ASan and UBSan, and Clang, Release. In the run of Clang's sanitizers `witness` was ended by its limit of 170 seconds, and passed afterwards alone in 130. With GCC `cmake -P tooling/gates.cmake` ran from start to end without a failure. With Clang the same builds and suites ran by the commands of that script and not by the script. That host needs 135 to 150 seconds for `witness` alone with version 0.10.0 too, and this version took 6 to 14% longer than it side by side. The limit was not changed. It has no room left there.
* Programs that use neither `std::http`, `text::put` nor a function for a constant are what they were: of 390 builds of the sources of 0.10.0, native and through C, 346 give the same executable byte for byte, 30 are refused with the same message, and 14 of parts.ery, number.ery, args.ery and server.ery differ. The four examples were measured only as a server.
* `bulk` follows the bytes of the copy in an emulation for 79,092 combinations of length, room and place, up to 4,096 bytes, and runs them on the host beside pages that may not be touched. It offers 36,117 false claims and changed bytes, every other value of each of the 141 bytes among them, and each is refused for the reason beside it.
* `image` changes the file of `--no-linker` in each bit and each field, and cuts it. Everything is refused. `direct` and `network_programs` build and run their programs also without a linker.
* `spared` has functions that are nearly constant, and claims that leave out a call of them.
* 50 new defects in tests/defects.cmake, 534 to 583, are each noticed by a suite. So are the three older ones whose text had changed, 388, 389 and 507. The first runs missed fourteen. Thirteen led to a new test or a sharper defect, and one was taken out: that the generator asks for the check of an executable can be noticed by no test, as its writer makes none that is wrong. The other 531 older defects were checked to still name text in the sources and were not run again.
* Five minutes at full load with 63 connections, made without a linker: 25.6 million answers, each right, a peak of 336 KiB and no growth.

Limits, beside those of 0.10.0:

* A copy between ranges of one buffer that are not shown to be disjoint, and a loop over bytes in a program, stay loops.
* 141 bytes of code for each place that copies.
* A file made with `--no-linker` has no symbols and no sections.
* A server without memory for a wait pauses for up to 10 ms in each turn, and all places are looked at in each turn until a wait succeeds.

Open proof obligations, beside those of 0.10.0:

* That the 141 bytes do what PUT_BYTES says is trusted by contract. The witness compares them and does not follow them. `bulk` follows them in an emulation of a processor, which is a test and no proof.
* That the kernel loads the file of `--no-linker` as its headers say. `direct` runs every program so, on one system.

Not run: macOS. No such host was there, so nothing of this version or of 0.10.0's last repair for it has been built on one. The longer campaigns of tooling/exhaustive.cmake were not run either.

Next: the macOS jobs. Then the p99 with 63 connections, in more and longer runs on a quiet host. Then the routine for a wait, which is the largest part of a request that is left, and whose change means new runtimes and new digests. A decision whether servers need more than 63 connections belongs to it.

# Native Interop and Network Core · 2026-12-26

Version 0.10.0, on top of `7cc6d6a`. Decisions are in docs/adr/025-sockets.md and 026-c-libraries.md, the contracts in docs/language/network.md, docs/language/library.md, docs/internals/ir.md and docs/internals/native.md, and what they do not protect from in docs/security-model.md. Where older sections below disagree with this one, they describe earlier versions.

Implemented:

* **`std::net`**: TCP over IPv4 with sockets that belong to bytes of buffers, a monotonic clock, and waiting for one or for up to 64 sockets until a time. Every failure is a value. Nothing else waits. **`std::http`**: a strict and bounded parser for heads of HTTP/1.1 and 1.0, and answers. Both are written in Erydan.
* **EryIR 11** adds ten operations. Everything of EryIR 10 keeps its number and meaning. The validator, the interpreter, the C backend, the native backend and the witness know them. There is no fallback between backends.
* **Permission** `--app --allow-net` in `run` and `build`, and `Net` in `Grants` for callers of the library. E017 without it.
* **Two more native runtimes**, 2,588 and 2,976 bytes, known to the witness by digest. The six older ones are the same bytes as before.
* **examples/system/server.ery**: `GET /health` on 127.0.0.1 with one thread, up to 63 connections, a time for each and fixed buffers. Built natively it is one static ELF64 executable without a C library.
* **Libraries for C**: `--library` or `--object` with `--header`. Integers, `bool` and slices of integers. A trap is returned and ends no process, state lies on the stack of each call, and nothing of the process is touched but by `mmap` and `munmap`. The witness checks each entry and the object. examples/library has clients in C, C++, Rust and Zig.
* **Schemas** inspect 8, build 5 and build 6. No published version changed.

Allocation, as it is and was not changed: buffers of at most 1,024 bytes come from blocks of an arena that is mapped once and reused, larger ones have a mapping each. At most 4,096 live buffers and 1,048,576 live elements, then E405, which is a trap. A mapping that the system refuses is E406, also a trap. So a server that must go on takes its buffers at the start, as server.ery does. It makes 4 mappings then and none for a request, a connection or a refused connection.

A defect found on the way: `relevant` in compiler/backend/native/facts.c shifted by the number of an operation, which passes 63 since EryIR 11. The sanitizer builds found it. What it decided wrongly was only whether a value is looked at for facts, and the witness judges those.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* **All 71 suites pass in each of four builds**: GCC and Clang, Release and Debug with ASan and UBSan. With GCC `cmake -P tooling/gates.cmake` ran once from start to end without a failure. With Clang the same builds and suites ran by the commands of that script and not by the script. Afterwards one test was added to `library`, which passes in all four.
* Programs without sockets are what they were: of 360 builds of the repository's older sources, native and through C, 343 give the same executable byte for byte as version 0.9.1 and 17 are refused with the same message. Inspection versions 1 to 7 of all 61 sources are the same.
* `network_generated`: 60,000 random programs, 8,241 of which trapped, agree in the test's own model, the interpreter and native code, with 5,678 waits for several sockets.
* `network_programs`: the server meets 118 connections of a client that is mostly not polite, natively, through C and in the interpreter, and once more with too few descriptors.
* `sockets` follows the bytes of the runtimes beside a model. Of 1,995 changes 86 are not noticed and listed with a reason.
* `library`: 57,600 calls through the convention of C, and every change of a byte of an entry refused. `library_programs` had clients in C, C++, Rust and Zig. Hosts without the last two leave them out.
* 36 new defects in tests/defects.cmake, 498 to 533, are each noticed by a suite. So are the ten older ones whose text had changed. The first runs missed three: a process with the runtime of a library, a public `main` that is exported, and the state's register in a library that makes no buffer. Each led to a new test. The other 488 older defects were checked to still name text in the sources and were not run again.
* Five minutes at full load: 30 million answers, each right, and no growth of memory. Speed, sizes and memory are in benchmarks/results.md. With 63 connections the native server is 6 to 7% behind the same in C.
* Generator and witness were counted apart for a build of server.ery, 22.3 million instructions: the witness takes 27%, all that finds facts and orders for the generator up to 30%, and no function by itself 5%. No change promised a gain that could be measured without a risk, so none was made. Nothing about how code is generated is faster than in 0.9.1.

Limits:

* 64 sockets for a program, and so 63 connections beside a listener. One thread. `ppoll` looks at all of them in each wait.
* The clock is a call of the system each time, as the runtime has no use of the vDSO.
* No TLS, names of hosts, IPv6, datagrams, options of sockets or half-closed connections. No chunked bodies, `Expect` or HTTP/2, and a target in the absolute form is refused. A head that comes in many parts is read again from its start for each, up to 8,192 bytes.
* server.ery is an example. Its 63 places can be held by slow clients for five seconds each. It has no signal to end it but the default ones, and closes nothing gracefully then.
* The interpreter's budget ends a server after some requests.
* A call into a library that makes a buffer maps and unmaps its arena, 4,259,840 bytes of addresses, every time. Take buffers from the caller where that counts.
* A library cannot check the pointers of its caller, that slices are apart, or the room on the stack. It has no unwind information, no structs, enums, callbacks or owned results, and no operation on the host. It exists for Linux x86_64 only, and `--backend c` makes none.
* The permission for the network is one for all addresses and all modules.

Open proof obligations, beside those of 0.9.1:

* The bytes of the three new runtimes are trusted by contract, as the others. The emulation and the change of every instruction are tests and no proof.
* That the convention of C is as native/x64/library.c and check/library.c both have it rests on the calls of the tests. The header is not checked by the witness.
* That the system keeps to nonblocking sockets, one-shot counts and the monotonic clock rests on the kernel.

Hosted CI on `1bd69fc`: Ubuntu 24 x86_64 passed, Release and sanitizers, all 71 suites in each. On macOS 15 arm64 both jobs got no host in two attempts and never started. The only one that did start, sanitizers on `ab42777`, stopped at tests/differential/client.c, whose strict POSIX names hid two constants there. `1bd69fc` asks for the names of the system, and no macOS host has built it yet. So no test of this version has run on macOS. What to look at first there is a second `connect` after a refusal, which tests/fixtures/system/loopback.ery asks for. The jobs of the last commit are the record of what passed.

A review of the code after `1bd69fc`, by reading the entries of libraries, the witness, the runtime with sockets, the interpreter, the C backend, the validator's rules, `std::net`, `std::http` and the server, found this. It was done by the same author as the change and is no independent audit. All three are repaired in version 0.11.0, see above:

* **`http::respond` writes the body for 204 and 304**, which have none, and rightly no `Content-Length`. On a connection that stays open the client takes those bytes for the start of the next answer. Seen with a program. server.ery sends neither code. Until it is repaired, give those codes an empty body.
* **`witness_object` reads the entries of a library before it knows that they lie in the text.** `witness_exports` compares `end` with `entry`, and only the loop after it compares `entry` with `size`. A `Text` whose entry lies past its text is read out of bounds, seen with AddressSanitizer on a forged one. The generator makes none, so no source is known to lead there, but the witness must not rely on that. `entry <= size` belongs before the call, with a forged case in tests/conformance/library.c.
* **server.ery ends with 4 if a wait fails**, also for `Exhausted`, when the system has no memory for the wait. Running out of descriptors does not lead there. Found by reading and not made to happen.

Nothing was found against the convention of C, the state of a call, the release of sockets with their buffers, or the agreement of the engines about them.

Not run: the longer campaigns of tooling/exhaustive.cmake were not run. No comparison with a server in Blood was made, as no toolchain for it was there.

Next: the macOS jobs, then the three findings above, each from a test that fails without its repair. Then a decision whether servers need more than 63 connections, which asks for another operation than NET_WAIT. For libraries, structs of scalars are the next thing that C could state.

# Files and Process Core · 2026-12-26

Version 0.9.1, on top of `1c457cf`. Decisions are in docs/adr/024-arguments-and-files.md, the contracts in docs/language/files.md, docs/language/text.md, docs/internals/ir.md and docs/internals/native.md, and what they do not protect from in docs/security-model.md. Where older sections below disagree with this one, they describe earlier versions.

Implemented:

* **`std::args`**: `count` and `get`, which copies one argument as bytes or says that it is missing, larger than 65,536 bytes or larger than the buffer. **`std::fs`**: `read_file` and `create_file` for whole regular files of the working directory by one name. **`std::text`**: `equals`, `starts_with`, `ends_with`, `parse_u64` and `format_u64`. All three are written in Erydan.
* **EryIR 10** adds ARG_COUNT, ARG_GET, READ_FILE and CREATE_FILE. Everything of EryIR 9 keeps its number and meaning. The validator, the interpreter, the C backend, the native backend and the witness know them. There is no fallback between backends.
* **`evaluate_granted`** takes streams, files and arguments from its caller, each optional. `evaluate`, `evaluate_with` and `Host` are unchanged. A program without permission for what it imports is E016.
* **Commands**: `run FILE --app [--allow-files] [-- ARGUMENTS]` and `build ... --app --allow-files`.
* **Two more native runtimes**, 1,215 bytes with arguments and 1,603 with files too, known to the witness by digest. It requires the runtime with exactly the routines that the operations need. The other four are the same bytes as before.
* **Schemas** inspect 7, build 4 and diagnostic 3, which has the names of library modules in `module`. No published version changed.
* **Programs**: examples/system/args.ery, filecat.ery, filecopy.ery and number.ery.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* **All 63 suites pass in each of four builds**: GCC and Clang, Release and Debug with ASan and UBSan. `cmake -P tooling/gates.cmake` with the profile `full` ran once with each compiler, from start to end without a failure.
* Programs without the new operations are what they were: all 62 sources of the repository at version 0.9.0 were built natively and through C, each with and without `--app`. 224 executables are the same byte for byte and 24 builds are refused by both with the same message. Inspection versions 1 to 6 of all 62 are the same.
* `access_generated`: 60,000 random programs, half of which also run as native code, agree in the test's own model, the interpreter and native code. 8,959 trapped.
* `access_programs` runs the examples and hand-written programs in the interpreter, as C and natively with real files, links, pipes, devices, limits of the process and, for the first two, failures of each call of the system.
* `forged_access`: 55 functions by hand, of which 43 are wrong and refused, each for the reason written beside it. `witness` tried 2,364,020 changes. It accepted 103,523 as harmless and ran 5,703 of them.
* `runtime` made 29,334 changes to the bytes of the six runtimes. 745 are another form of the same instruction, 27,381 are noticed and 1,208 are listed with a reason in tests/conformance/excused.c.
* All 498 defects in tests/defects.cmake were planted in Release builds with GCC, in several runs, and each is noticed by a suite: the 416 older ones, and 82 new ones, 416 to 497 as the script counts them from 0. The first runs missed five of the new ones. Each led to a new test: a count cut to 16 bits, creating told as reading, a permission without `--app` after the output, the argument behind the last in generated C, and facts on a stale window in the native generator.
* Speed, sizes and memory are in benchmarks/results.md. Native runs take less time than the same programs in C, because they start faster, and files are read at the same speed.

Limits:

* Files are read and written whole, up to the size of a buffer, by one name in the working directory. No handles, positions, appending, replacing, removing, listing or other directories. No environment, time or network.
* This is no sandbox. Whoever can write the working directory decides what a name means. Hard links are followed as any regular file, a special file system can offer regular files with effects, and opening a device can have one before it is refused.
* A write that fails leaves its part of the file. Nothing is forced to the disk.
* The interpreter charges for the whole buffer that is offered, so 65,536 bytes offered about 1,200 times use up its budget.
* An emitted check of a number that is added to itself or subtracted from itself makes Clang print a warning during the build, as in 0.9.0. The build succeeds. Emitted C was left as it is, since it had to stay the same.
* The permission is one for all modules of a program.
* `--native` needs a Linux x86_64 host. Emitted C with files needs a POSIX host.

Open proof obligations, beside those of 0.9.0:

* The bytes of the two new runtimes are trusted by contract, as the others. The emulation and the change of every instruction are tests and no proof.
* That the system puts the arguments where its interface says and ends each with a null, and that `openat` follows no link when it is told so, rests on the kernel.
* The frontend marks the bytes of ARG_GET and READ_FILE as written, and no test can see whether it does: only the library can name these operations, and nothing in it follows them. The validator's own rule for the same has planted defects.

Hosted CI on `18b512a`: Ubuntu 24 x86_64 passed, Release and sanitizers. On macOS 15 arm64 the Release job got no host and never started, and the sanitizer build failed one line of `access_programs`. The test took `ulimit -f 1` for 512 bytes, which is 1,024 in the shell there, so its file of 1,000 bytes met no limit. It has 1,500 now, and the suite passes with a shell of either kind on Ubuntu 24 x86_64. The compiler did not change. The jobs of the last commit are the record of what passed.

Not done: The longer campaigns of tooling/exhaustive.cmake were not run.

# Test infrastructure · 2026-12-25

Maintenance of version 0.9.0. tests/profiles.cmake lists every suite once, tooling/gates.cmake takes `-Dprofile=` and `-Djobs=`, and a closed stream that is open counts as a skip only in a sanitizer build on macOS.

# Erydan System Foundation · 2026-12-25

The active compiler is C17. Run `cmake -P tooling/gates.cmake` with a single-config POSIX generator or follow README.md. CMake 4.5+, a C17 compiler and Git are the only tools the gates need. A Clang sanitizer build also needs Clang's compiler runtime package.

## Last change: System Foundation, version 0.9.0

Work on top of `4c00637`. Decisions are in docs/adr/023-standard-streams.md and the contracts in docs/language/streams.md, docs/internals/ir.md and docs/internals/native.md. Where older sections below disagree with this one, they describe earlier versions. Programs that do not import `std::io` keep their meaning and fuel, and, unless they are built with `--app`, their C and native code.

Implemented:

* **`import std::io`**: `read`, `write`, `write_err` and `write_all` on slices of `u8`, with `Status` (`Ok`, `End`, `Closed`, `Failed`) and `Result` (`count`, `status`). The module is written in Erydan (compiler/std/io.ery) and part of the compiler. No number of a host's error is visible.
* **EryIR 9** adds READ_IN, WRITE_OUT and WRITE_ERR, which take a whole parameter and name no descriptor. Everything of EryIR 8 keeps its number and meaning. The validator, the interpreter, the C backend, the native backend and the witness know them. There is no fallback between backends.
* **Permission**: `evaluate_with` takes the streams from its caller, `evaluate` refuses with E015. `erydan run FILE --app` is the only command that passes the real ones.
* **Applications**: `erydan build FILE --native --app --out PROGRAM`, or `--backend c --app`. Results 0 to 119 are the exit status, larger ones give 120, a trap 121 with its line on standard error. Without `--app` the decimal protocol is unchanged.
* **Two more native runtimes**, 389 and 1,082 bytes, each in a form for either mode and known to the witness by digest. Those of programs without streams, 223 and 916 bytes, are the same bytes as before.
* **Schemas** inspect 6 (with `effects` that can be other than empty) and build 3 (with `mode`). No published version changed.
* **Programs**: examples/system/hello.ery, copy.ery and count.ery.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* **All 57 suites pass in each of four builds**: GCC and Clang, Release and Debug with ASan and UBSan. Release ran whole inside `cmake -P tooling/gates.cmake` with both compilers. In the sanitizer half the script stopped twice and was not started again from the beginning. With Clang the runtime package of the sanitizers was missing on the host. With GCC `streams` and `forged_streams` failed, because the tests did not free their copies of a program. The two tests were corrected and run again in all four builds, and the rest of the sanitizer half ran with the commands and the step limit of the script, several suites at a time. So no single run of the script went through from start to end. After those runs a review moved `uses_streams` and `reaches_stream` from the interpreter to compiler/ir/streams.c, without a change to what they do, since the native backend must not depend on the interpreter. The build and the 31 suites that the script runs as one step passed again with GCC, Release and sanitizers.
* Hosted CI on the first commit of this version passed on Ubuntu 24 x86_64, Release and sanitizers, and on macOS 15 arm64 Release. The sanitizer build on macOS failed one line of `streams_programs`: the interpreter with a closed standard output had one. Release passed that line, so the suspect is a descriptor that the runtime of the sanitizer opens before `main`. tests/differential/closed.c now asks a program without Erydan, and each line that closes a stream is also tried with one that is open the wrong way round. The jobs of the last commit are the record of what passed.
* `streams_generated`: 100,000 random programs with 721,231 transfers, 22,258 of which trapped, agree in the test's own model, the interpreter and native code.
* `streams_programs` and `streams_random` run the three examples, hand-written programs and 24 generated ones in the interpreter, as C and natively, with files, pipes, a closed pipe, closed streams and a full device.
* `forged_streams`: 31 host operations by hand, of which 24 are wrong and refused, each for the reason that is written beside it. `witness` tried 1,912,304 changes. It accepted 76,906 as harmless and ran 5,428 of them.
* `runtime` made 23,760 changes to the bytes of the four runtimes. 620 are another form of the same instruction, 22,100 are noticed and 1,040 are listed with a reason in tests/conformance/excused.c.
* 25 new defects in tests/defects.cmake, 391 to 415, are each noticed by a suite. The first run missed two, the cost of a transfer in the interpreter and the status of a closed pipe in emitted C, and each led to a new test. The 391 older ones were checked to still name text in the sources and were not run again.
* Programs without streams: 48 examples and kernels give the same native executable byte for byte as version 0.8.1 and the same result, and 47 the same C. 1,000,000 mutated sources give the same diagnostics, results, budgets, EryIR and C.
* Speed, sizes and memory are in benchmarks/results.md. `copy` is as fast as C. `count` takes 11% longer than C from GCC and 3% less than from Clang.

Limits:

* Standard streams only. No files, arguments, environment, time or network, no closing or waiting for one of several streams, and no text type or formatting.
* There is no buffer in the library: each transfer of a slice that is not empty is a system call, or several if signals interrupt it. A program keeps its own buffer, as copy.ery and count.ery do.
* The interpreter's budget of 10,000,000 units ends `count` on inputs of 64 KiB and more with E003. `copy` has room for some tens of MiB.
* `std::io` is reachable from every module of a program that has permission. Effects are reported for the whole program. Declared bounds and capabilities are not implemented.
* `--native` needs a Linux x86_64 host. Emitted C with streams needs a POSIX host.
* The other limits of 0.8.1 below still hold.

Open proof obligations, beside those of 0.8.1:

* The bytes of all four runtimes are trusted by contract. The emulation and the change of every instruction are tests and no proof.
* That the system moves no more bytes than it was asked for, and only those of the slice, rests on the kernel.

Not run: arm64 Linux, and the campaigns of millions of programs of 0.8.1, which this change gave no reason to repeat.

Status: GO within the limits above, for programs with standard streams on x86_64 Linux. Hosted CI has to pass on the exact commit first. Merging, a tag and a release are for a maintainer to decide.

Next: see the backlog below.

## Earlier change: Native Performance & Assurance Core, version 0.8.1

Work on top of `61154b8`. Decisions are in docs/adr/022-checked-optimization.md and the contract in docs/internals/native.md. Where older sections below disagree with this one, they describe earlier versions. The language, EryIR 8, the public functions, the schemas, the diagnostics, the emitted C, the bytes of both runtimes and the fuel of the interpreter did not change.

Implemented:

* **Every constant divisor of an unsigned division is a multiplication**, with a multiplier of 65 bits where 64 are too few, as for `% 1000003`. The witness finds the divisor from the multiplier and checks the bound that makes it exact in three words. Signed division, division by a value and division of one constant by another keep the instruction. A quotient and a remainder of the same two values are computed once.
* **Loads that repeat a known element are left out** if nothing between them may write it, in one block and in blocks that only it leads to.
* **Checks that cannot fail are left out**: an index or window bound, a divisor that is not 0, and the carry of 64-bit `+`, `-` and `*`, from checks and branches that come before, and in loops by facts that hold on every way in. No check is moved.
* **The witness shows each of these by itself**, or refuses the function. Then the function is made once more with every check. A second refusal is E505. No program of the tests, the kernels or the last campaigns needs the second attempt, and tests fail if one does.
* **Fewer moves at joins** in the allocator. There is no splitting of intervals: the program of 95,881 lines spills nothing, and a preference weighted by loops gave no gain and was removed.
* **The witness checks the nesting of regions and that loans of one call are apart**, which rested on the validator alone.
* **The bytes of the runtimes run in an emulator** as a permanent suite, with every change of one instruction classified.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* `cmake -P tooling/gates.cmake` passes with GCC and with Clang, Release and with ASan and UBSan. The build with Clang's sanitizers first failed: the 20,000 programs of `typed_native` took longer than the 120 seconds of their step, with 107 before this version and 122 now. The second half is now the suite `typed_programs`. After that change the gates ran whole again with both compilers.
* 103,965 generated programs with storage and owners ran, and the evaluator of the test, the interpreter, the C backend and native code agree on each: 26,000 of `memory`, 26,219 of `resource`, 25,746 of `compose` and 26,000 of `typed`. In 82,173 further runs one mapping of the native runtime was refused. 100,000 generated scalar programs in each Release build agree as before.
* 2,202,553 further programs ran in the evaluator, the interpreter and native code, on the final compiler and with seeds that no earlier run had, and 1,058,449 with a refused mapping. None differed, and none had a function that was made twice.
* The multipliers were checked for every divisor and dividend of 2 to 11 bits, with every multiplier and shift that code could claim up to 7 bits, and for 64 bits at the dividends where a quotient changes and at random ones, against the division of C and a long division. This is a test over the whole of narrow widths and a sample of 64 bits. For 64 bits the witness checks the bound itself in three words for each multiplier it accepts.
* `facts` runs 3,315 calls beside the interpreter, 1,729 of which trap, compares code and span, and tries 631,068 forged pairs of code and claim. It states for each program how many checks and reads are left out and how many are not.
* The `mutants` suites tried 3.9 million changes of code and files, and all 6,738 accepted changes of code and 21,806 accepted files were run and behaved as they must. `witness` tried 1.48 million changes of code, claims, objects and images.
* 390 planted defects of tests/defects.cmake, 68 more than before, are each noticed by a suite, all in one run. The review below added one more, which `facts` notices.
* Speed, sizes and memory are in benchmarks/results.md. `lend`, `split`, `primes` and `stencil` need 54%, 54%, 49% and 35% less time, `mix` 18% and `bytes` 13%. No kernel is slower. What it costs is below.

Aims and costs, measured against `61154b8`:

| Aim | Result |
| --- | --- |
| at least 25% less time in `lend`, `split`, `stencil` and `primes` | met: 54%, 54%, 35% and 49% |
| no loss in `churn`, `relay` and `scan` | met within the noise: ratios 0.992, 0.988 and 1.002 |
| a complete build of 95,881 lines below 250 ms | **not met reliably**: 239.3 ms in the recorded session, 259.3 ms in an earlier and slower one |
| no unexplained loss above 5% | two losses above 5%, both explained below |
| hardware counters | **not recorded**: the host has none to offer, so instructions were counted by a simulator |

* **A complete build takes 15% longer**, 239.3 ms instead of 207.4. `emit_native` alone takes 33% longer: finding what may be left out adds 31 ms, and showing it again in the witness 14 ms, a third more than the witness took. The encoder gives back 7 ms.
* **The compiler is 17% larger**, 445,312 bytes instead of 381,840, not stripped. The code for the facts, their proof in the witness and the wider multipliers is new.

What the campaigns found, all in the new code and before it was finished. In no case was code accepted that behaves differently. The witness refused, and the function was made with every check:

* A repeated division or read whose first result nothing reads had no place.
* While uses were counted the generator read the roles of values that the function before had left. So the code of a function could depend on its neighbour.
* The witness gave an element a new name when it was read again by another name of the same storage.
* The generator and the witness treated constants above 2^61 differently: sums of them, bounds below them, and values that nothing can have.

Each has programs in tests/conformance/facts.c. They were rare: the last ones came less than once in 100,000 programs of `typed`.

What the review of the pull request found: the table of orders in the witness has 640 places, and one write could go past it. A constant above 2^61 brings an order of its own, which could take the last place after the room had been checked. A program with more than 600 orders in one block could reach this, and the write changed other state of the witness, which could in principle have made it accept a check that is missing. No program of the campaigns did. The write is checked now. `facts` fills the table one order at a time, which shows the mistake in Release builds too, and a planted defect repeats it. The gates, the campaigns and the run of all defects above are from before this correction. The pull request records what was repeated after it. The code generated for the twelve kernels is the same, byte for byte.

What hosted CI found on macOS, where native code does not run: `witness` gave functions random bytes in several places and required that each such change is refused. That was never quite so. In one function the bytes lay in the report of a check that compares 4 with 5, which nothing reaches, and the witness accepted them rightly. The random numbers there were others than on Linux, because arguments for calls were drawn from the same row. Now the changes are the same on every host. An accepted one has to be accepted for each of its bytes alone as well, and on Linux the changed function runs beside the right one.

The unsettled changes of the runtime from the audit of 0.8.0 were about 60 of 536, and no list of them was kept. So the campaign was made anew and wider: each bit, the absence, the constants by one and the conditions of each of the 334 instructions, 10,322 changes. 270 are another form of the same instruction, 9,591 are noticed and 461 are not. Each of those 461 is in tests/conformance/excused.c with its reason, under the model of tests/conformance/world.c:

| Why it makes no difference | Changes |
| --- | --- |
| the system looks at whole pages, at an int or at 8 bits | 101 |
| the condition is the same for every number there can be | 71 |
| only the lower half counts, or the upper one is 0 | 69 |
| no mapping has an address between the two | 56 |
| more room on the stack | 51 |
| nothing reads what is different | 49 |
| it is combined with 0 | 39 |
| never reached: the process has ended, or the system would refuse to take back what it gave | 22 |
| two numbers of the state are equal there | 3 |

None is unresolved. The reasons are arguments on paper that the suite holds to an exact list. They are no proof.

Limits and unsupported cases:

* Those of 0.8.0 for targets, frames, sizes and large buffers. A buffer above 1,024 bytes still costs a mapping. No kernel spends its time there.
* Checks stay for signed values, for the overflow of types below 64 bits, for products beyond what bounds of both operands show, and for sums of two unknown values. Loads stay across calls, and in blocks with more than one way in.
* A block has at most 32 facts and the analysis has fixed tables. What does not fit keeps its checks.

Open proof obligations. Nothing here is formally verified:

* The witness is trusted, and it grew from 3,256 to 4,261 lines: orders, known elements, the division with 65 bits, loans and regions. A mistake in one of these rules could accept code without a check that it needs. Tests plant defects in each of them and try 631,068 forged pairs of code and claim.
* The bytes of the two runtimes, 1,139 together, are trusted by contract. Emulation and the campaign above are tests and no proof.
* That EryIR is well formed rests on the validator, as do the limits of a whole program.
* A buffer held where a program can no longer return is not reported.
* The proof of the stack rule is an argument on paper, as before.
* Also trusted: the validator, the C compiler that built Erydan, the kernel with its loader and its mappings, and the processor.

Not run before this commit: hosted CI, and with it macOS. The jobs of the commit are the record of what ran there. Not run at all: arm64 Linux. Hardware counters are not available on the host of the measurements.

Status: GO within the limits above, for native programs on x86_64 Linux. Hosted CI has to pass on the exact commit first. Merging, a tag and a release are for a maintainer to decide.

## Earlier change: Native Memory & Ownership Core, version 0.8.0

Work on top of `ebbad38`. Decisions are in docs/adr/021-native-memory.md and the contract in docs/internals/native.md. Where older sections below disagree with this one, they describe earlier versions. The language, EryIR 8, the public functions, the schemas, the diagnostics and the emitted C did not change, and the C backend stays the default.

Implemented:

* **Native code for every operation and type of EryIR 8** on x86_64 Linux: fixed arrays, byte literals, views, loans, regions, owned buffers, enums, structs, owning structs, as parameters and results, across modules and in generic instances. E504 is left for an operation that a later EryIR adds and for programs past a bound.
* **Values in parts.** A struct is its scalars, addresses and lengths, each with a register or a frame word. It never exists as bytes, so there is no padding to read and no area to hand over.
* **One private convention** for all signatures, the same as before for scalars.
* **A second runtime** of 916 bytes for programs that allocate. Others keep the 223 bytes of 0.7.0 and use no memory from the system. Budgets, E405, E406, zeroed memory and the order of releases are those of the other engines.
* **A model of memory in the witness**, written apart from the generator: where each address comes from, bounds, width, permission, initialization, lifetime and ownership, and the runtimes known by digest and called by contract.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* `cmake -P tooling/gates.cmake` passes with GCC and with Clang, Release and with ASan and UBSan: 45 suites in each of the four builds, no suite over its limit.
* On the implementation of commit `f33ecef`, which later commits change only in documents: 103,865 generated programs with storage and owners ran, and the evaluator of the test, the interpreter, the C backend and native code agree on each: 26,000 of `memory`, 25,991 of `resource`, 25,874 of `compose` and 26,000 of `typed`. In 81,917 further runs one mapping of the native runtime was refused, and each ended as it must. The gates run the same number natively, but compile the C of 800 of each kind only. The campaign ran in 19 parts. In four parts of `compose` the C compiler passed its time limit of 150 seconds while other parts ran beside them. Repeated one at a time with the same programs and limit, they passed.
* 100,000 generated scalar programs in each Release build agree as before.
* The routines of the runtime agree with a model over 1,215,000 random steps, 2,804 of them with a refused mapping. 147 programs stand on both sides of both budgets for nine element types, empty buffers included. 12,000 random signatures passed 520,388 words, 211,284 of them on the stack.
* The three `mutants` suites tried 3.8 million changes of code and files. All 10,337 accepted changes of code and all 21,806 accepted files were run and behaved as they must. `witness` tried 1.57 million changes of code, claims, objects and images. Accepted changes of code were run. The other accepted ones are claims that leave the code as it is, and fields that no loader or linker reads.
* The 322 planted defects of tests/defects.cmake, 121 more than before, are each noticed by a suite, all in one run on the same commit. When the first 316 were planted 41 went unnoticed, in rules of the witness that no suite had broken one at a time, and each got a case.
* The suite `guard` entered native functions 304,944 times at every distance from a guard page. 234,665 runs were stopped by that page and none wrote below it. The frames go up to 418,040 bytes, with struct arguments and results and routines of the runtime below them.
* Speed, sizes and memory are in benchmarks/results.md.

What the gates found: the witness read the places of a claim without knowing how many there are. Only a test that hands it the claim of another function did that, and AddressSanitizer reported it. The generator always gives as many as the function has. A claim now says how many values and blocks it speaks of, and one that does not fit is refused before it is read.

What the audit before the merge found. It read the witness and the 916 bytes of the runtime against their contracts:

* **Three gaps in the witness, all closed.** With EryIR changed behind the validator it accepted a call that took one owner twice, one that took an owner and a window into it, and one that gave a view to a parameter that is written. The validator refuses all three, so no program was ever miscompiled, but the witness is documented to show ownership and permission by itself. It does now, with four cases in reach.c and four planted defects.
* **The runtime agrees with its contracts.** All 267 instructions of its listing are those that another disassembler reads from the bytes. An emulator of these instructions, which allows a load or store only where the contracts do, ran every one of them in 4.5 million calls of its routines, with refused mappings, all 4,096 buffers in use, and interrupted, partial and failed writes. It found nothing. No region can be the 65th that is open, since a program has at most 64 and no function calls itself. The emulator is no proof either: of about 536 changes of one instruction it noticed 474. Most of the others looked equivalent or lay in checks against misuse that no valid sequence reaches, and they were not all settled one by one.
* **The decoder agrees with that disassembler** on all 320,376 instructions that it accepted of 53 million byte strings, over every prefix, opcode and operand byte.
* A program with a frame of 157 KB, started as a process with 645 different stacks, gave its result or was stopped by the system, and nothing else.

The emulator and the comparison of decoders were written for the audit and are not in the repository.

Limits and unsupported cases:

* Targets other than `x86_64-linux` are refused with E503. There is no foreign interface, and the convention is not one.
* Frames of up to 418,048 bytes, 256 MiB of text and the bounds of docs/internals/native.md. A program past one is refused as a whole.
* A buffer of more than 1,024 bytes costs a mapping and its release, about 3 microseconds together, against 25 nanoseconds for a smaller one.
* A 64-bit division or remainder by a constant without a short multiplication uses the division instruction. That is most of the distance to optimized C in `stencil`, `lend` and `split`. Elements are loaded again where a C compiler would keep them.

Open proof obligations. Nothing here is formally verified:

* The bytes of the two runtimes, 1,139 together, are trusted. They were reviewed, emulated and tested against a model, which is no proof.
* The witness, its rules for terms and its account of the processor and of EryIR are trusted. No proof covers them.
* That EryIR is well formed, that the innermost open region is the one it names and that two loans of one call do not overlap rest on the validator alone.
* A buffer held where a program can no longer return is not reported.
* The proof of the stack rule is an argument on paper, as before.
* Also trusted: the validator, the C compiler that built Erydan, the kernel with its loader and its mappings, and the processor.

Hosted CI builds and tests each commit on Ubuntu 24 x86_64 and macOS 15 arm64. Commit `f33ecef` had two runs there. Each of the four configurations passed in at least one of them, in at most 10 minutes of the 20 that a job has. In each run one macOS job was cancelled before a runner took it, so both runs are marked as failed. Native programs do not run on macOS, where the suites for them say so. Not run for this version: arm64 Linux.

Status: GO within the limits above. Merging, a tag and a release are for a maintainer to decide.

Next: a rule in the witness for the longer reciprocals, reuse of loaded elements where no write lies between, and a decision on `emit_x64_body`, whose cases the native backend covers.

## Earlier change: Pure Syntax & Safety Core, version 0.7.1

Work on top of `b3f3f8a`. Decisions are in docs/adr/020-context.md. Where older sections below disagree with this one, they describe earlier versions. EryIR stays at version 8, and no public function or schema changed.

Implemented:

* **Numbers without a suffix take the type of their use.** The old reading comes first. Only if it ends in E208 is the module or instance read once more with such numbers as unknowns. Rules: docs/language/semantics.md.
* **A name lends all of its storage** where the parameter is a slice: `f(x)` is `f(x[..])`, shared or exclusive as the callee needs. `move` stays explicit.
* **Byte literals**, `b"..."`, for a `let` and as an argument that is lent for reading. New codes E239 for a malformed escape or an open literal and E240 for one in a `let mut`.
* **`starts_with`** in Erydan, examples/modules/text.ery, with a user of it beside it.
* **The stack rule of native code** in the generator and, for itself, in the witness, with its proof in docs/internals/native.md.

What the audit of the stack gap found: 0.7.0 documented that 4,104 bytes could lie between two touched words. Its witness accepted such a function, and tests/conformance/forged.c shows it with a function by hand that the old witness passes. Its generator never made one, because a frame with that remainder has an odd number of words. So no program built with 0.7.0 was affected. Both sides now state and enforce the rule, and a source cannot tell the difference: every native program compared has the same bytes.

Expectations that changed in existing tests, because the language now accepts what they refused: 4 in tests/conformance/infer.c, 1 in memory.c and 8 in types.c. The rule that each stood for is still tested, with the suffix `u64` written out or the name in parentheses. No test was removed, skipped or weakened.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* `cmake -P tooling/gates.cmake` passes with GCC and with Clang, Release and with ASan and UBSan: 35 suites in each of the four builds, no suite over its limit.
* Against the exact 0.7.0 build, 6,000,000 mutated sources: 1,041,742 were accepted by 0.7.0, and each has the same resolved types and EryIR, result, first trap with its span, place where a smaller budget ends, and emitted C. 490 more are accepted now. All had ended in E208 or E213. 1,000,000 mutated EryIR programs, 209,853 of them valid, behave the same. After a last change to the lexer the comparison was repeated with other counts and with both compilers: 3,000,000 sources, 520,750 accepted, and 500,000 EryIR programs, 104,026 valid, again without a difference.
* 20,000 generated pairs of a full and an abbreviated source per run, 200,000 in one longer run, have equal EryIR but for spans, results, traps, and the same C and native code. The default run also compares the smallest budget that lets a program end.
* The 201 planted defects of tests/defects.cmake, 30 of them new, are each noticed by a suite, in one complete run on the final sources.
* The suite `guard` entered native functions 51,357 times at every distance from a guard page. 20,070 runs were stopped by that page and none wrote below it.
* Four longer campaigns of `mutant_test` on the changed witness tried 25.1 million changes of code and linked files. 5,101 changes of code were still accepted, and all of them ran as the interpreter does.
* A separate review used models that share nothing with the suites. 1,590,000 mutated sources with suffixes taken away: the 0.7.0 build accepts each of the 305,774 compared sources that only the second reading accepts once their types are written out as suffixes, with the same EryIR and result, so no other error was hidden. 400,000 random byte literals agree with a second decoder in bytes, code and span. 3,580 failed allocations in 180 sources were each reported as E004 with nothing left. Of 20,000,000 random beginnings of functions the witness accepts none in which a write, a call included, passes a page by a model of addresses. By the same model the witness of 0.7.0 accepts 20,521. The review found one fault, a new use of E214, which became E240.
* Speed, allocations and memory are in benchmarks/results.md. No existing path is more than 5% slower. The parser executes 0.3% to 2.1% more instructions. A program of 95,881 lines builds natively in 0.22 s.

Limits and unsupported cases:

* `let a = -5` that nothing else uses is E224 and `f(-5)` for a generic `f` is E232. A number that decides an instance is a `u64` unless something before it decided it.
* A source with several errors may report a later one than 0.7.0 did.
* A byte literal costs three instructions for each byte, so a function holds at most 1,023 bytes of them. It cannot be `let mut`, a field, a result or an element, and `len(b"...")` is refused.
* Native code stays scalar. Byte storage, and so `starts_with`, is refused there with E504, before any file is made, and never falls back to C.
* The proof of the stack rule is an argument on paper about a model: pages of 4 KiB, an aligned stack pointer and no signal handler. The witness enforces its premises for each function. It is tested and not verified.

Trusted as before: the validator, the witness with its account of x86-64, the runtime's bytes, the C compiler that built Erydan, the kernel and the processor. For the C backend the emitter and the C compiler too. The solver and the second reading are not trusted for safety, since the validator checks their result, but an error in them could give a number a type that the source did not mean.

Hosted CI builds and tests each commit on Ubuntu 24 x86_64 and macOS 15 arm64, as before. `guard` has nothing to run on macOS and says so. Not run for this version: arm64 Linux.

Status: GO within the limits above for a commit whose hosted CI has passed. Merging, a tag and a release are for a maintainer to decide.

Next: a memory model in the witness and storage in the native profile, as before.

## Earlier change: Native Execution Core, version 0.7.0

Work on top of `937d612`, part of `b3f3f8a`.
Decisions are in docs/adr/019-native-backend.md and the contract in docs/internals/native.md. Where older sections below disagree with this one, they describe earlier versions.

Implemented:

* `erydan build FILE --backend native --target x86_64-linux --out PROGRAM [--json]`: validated EryIR 8 to x86-64 bytes, an ELF64 object, the system linker and a static executable. No C compiler, assembler or code generation library takes part. EryIR, the language, the interpreter and the C backend are unchanged, and the C backend stays the default.
* The scalar profile: all integer widths, `bool`, all their operations, slots, control flow, functions of up to eight scalars or without a result, modules and generic instances. Every other program is refused as a whole with E504, every other target with E503.
* compiler/backend/native: profile, liveness, linear scan, selection, encoding, a runtime of 223 bytes, the object writer. compiler/backend/check: the witness, which decodes the final bytes, follows them beside EryIR and checks the object and the linked file. A refusal is E505 and publishes nothing. The driver publishes a copy of the bytes that passed.
* The build record version 2 (schemas/build.v2.json). Version 1 is unchanged.
* Suites `native_code`, `witness`, `forged`, `mutants`, `direct` and `scalar_native_0` to `3`, and more in `driver`, `oom` and tests/defects.cmake. `bench_native` and the option `native` of `bench_scale`.

Kept: `emit_x64_body`, the experimental emitter of AMD64 assembly text, with its tests, because the public header declares it. An earlier state of this change had removed it. The native design planned to drop it once a backend covers its cases, which is now so. That is for a maintainer to decide.

The CI job limit went from 12 to 20 minutes, because each job runs more long suites. No limit of the product or of a suite was raised.

Evidence for this version, Ubuntu 24 x86_64, the target's own architecture without emulation:

* `cmake -P tooling/gates.cmake` passes with GCC and with Clang, Release and with ASan and UBSan: 32 suites in each of the four builds, no suite over its limit.
* 100,000 generated scalar programs in each Release build agree between the evaluator of the test, the interpreter, the C backend and native code, trap codes, spans and modules included. 1,000 of them, 250 per suite, go through complete `erydan build` runs. Sanitizer builds do 20,000 and 200.
* 5,345,682 direct calls at the limits of every type agree. 573,124 changed programs were offered to the witness. It accepted 17,764: 50 changes of code, all run and all without effect, and otherwise changes of claims, which leave the code as it is, and of parts of files that a loader ignores.
* An audit of the witness ran every accepted change apart and against the interpreter. The suite `mutants` tries 2.9 million changes. Four longer campaigns tried 270 million: about 24,900 accepted changes of code and all 58,834 accepted values of header bytes behaved as they must. So did 38,158 of a file from the LLVM linker, and 2,637 accepted changes of an object that the GNU linker still linked.
* The decoder agreed with an outside disassembler on operation, operands and constants of 2,000,000 random instructions. The equalities of terms held for 42 million built terms with concrete values.
* The 171 planted defects of tests/defects.cmake are each noticed by a suite, in one complete run on the final sources. Earlier runs had missed a first step of the stack pointer beyond a page and an address of a segment beyond the limit, for want of a test. Both tests were added.
* Object bytes are the same from GCC, Clang and an arm64 build of Erydan. For the largest program of `bench_scale` the witness's decoder finds the same 964,217 instruction boundaries as a disassembler that shares no code with it.
* The C backend writes the same bytes and the interpreter gives the same results as 937d612 for all 54 programs in the repository, and 160,000 mutated inputs get the same answer.
* Speed, size and memory are in benchmarks/results.md. No median of an existing path differs by 5%. `check` built with GCC is about 3% slower, 0.03 ms for each start, for a reason not found.

Found and fixed by the audit: the check of the linked file accepted segments that the system cannot map, or that share the last page of the code. Such a program would have been published and would have crashed at its start. No wrong code could run. Segments must now lie as docs/internals/native.md says.

Not covered by changed code: changes that need three or more edits at once, functions beyond those of the suites, more than 48 inputs for each, and other processors than the one at hand. The bytes of the runtime are fixed by comparison and not by such runs.

Found and fixed while qualifying: an addition of zero to a null pointer in native.c, seen only by Clang's UBSan, and three faults that stopped the tests from building or passing on a host that cannot run the target.

Hosted CI builds and tests each commit on Ubuntu 24 x86_64 and macOS 15 arm64. The macOS jobs run every suite that needs neither the target nor its linker tools and refuse native builds. Not run: arm64 Linux hardware. Erydan was cross-compiled for arm64 Linux and the suites `core`, `control`, `native_code`, `witness` and `forged` passed under user-mode emulation. There `erydan build --backend native` refuses with E503 and leaves no file. The suite `oom` passes there when it is linked dynamically. It cannot be linked with `-static`, on x86_64 either and at 937d612 too: it fails at its first program.

What is trusted, what is not shown and the bounds are listed in docs/internals/native.md and docs/security-model.md. In short: the witness is tested and not verified, its acceptance is a structural check and no proof, and the validator, the account of x86-64 in the witness, the runtime's bytes, the C compiler that built Erydan, the kernel and the processor are trusted.

Known limits of the native backend: one target, no storage, no debug information, no position-independent output, a linker of the host. Code is 1.0 to 2.0 times slower than that of C at `-O2`. Values have one place for their whole life and nothing merges equal operations.

Next steps for it, in order: a memory model in the witness and storage in the profile, then owned buffers and their release at traps, then a second architecture. The recommended task is the first.

## Earlier change: Native Generic and Module Core, version 0.6.0

Work on top of `8862f18` (`79a3535` is an ancestor), part of `937d612`. Decisions are in docs/adr/018-modules-and-generics.md and language rules in docs/language/modules.md. Where older sections below disagree with this one, they describe 0.5.0.

Implemented: local modules (`import`, `pub`, `name::item`), private-by-default declarations, deterministic acyclic graph loading confined to the driver (driver/modules.c), opt-in `generic fn` with bounded static monomorphization and deduplication by canonical declaration and concrete type identities, EryIR 8 with independent validation of module and instance rules (compiler/ir/graph.c, rules.c), dynamically grown and compacted program storage, interpreter and C backend support, `schemas/inspect.v5.json` (with `sha256:` source revisions) and `schemas/diagnostic.v2.json` (with `module`), `tests/conformance/modules.c`, `tests/differential/modules.cmake`, `benchmarks/scale.c`, and updated docs (README.md, docs/internals/agent-protocol.md, docs/internals/frontend.md, docs/testing.md, benchmarks/README.md, benchmarks/results.md).

Fixes and fast-path work completed in this pass:

* Fixed `owned_result()` in compiler/frontend/statement.c to pass `p->ordinal` instead of `p->ir->nf` to `variable()`/`term_of()`. Previously, multi-module programs with owning results indexed the wrong variable slot and wrote out of bounds into `Parser.types.cell` when `p->ir->nf >= 64`.
* Eliminated the `Parser` (80,416 B) allocation in `imports()` (compiler/frontend/lexer.c) by sharing `utf8_bytes()` and `keyword_id()` with a zero-allocation leading-import scanner that preserves E011, E103 (including reserved words and digits) and E002 with matching spans.
* Added a single-file fast path in `link_modules()` (compiler/frontend/link.c) skipping `Links` allocation when there are no imports, skipped hashing in `valid_identities()` (compiler/ir/graph.c) when `nt + nf <= 1`, and deferred `root[]` allocation in `emit_c()` (compiler/backend/c/emit.c) until an owner is seen. Reverted an initial `p->length / 2` instruction-capacity hint in compiler/frontend/lower.c that over-allocated on `cfg`, `deep`, `loans` and `names`.
* Added `schemas/inspect.v5.json` and `schemas/diagnostic.v2.json`, validated with `jq` and checked against CLI output. Updated `tests/differential/cli.cmake` to expect `--schema 5` success and `--schema 6` E012.
* Expanded `tests/conformance/modules.c` with `owned_result()` regressions (1-function and 64-function modules returning open owning struct and `HEAP` buffer), cross-module generic owning struct with disjoint loans, `generic fn` calling an undecided earlier ordinary function (E232), boundary tests for `GENERICS` (1024/1025), `PROGRAM_FUNCS` (8192/8193), `NAMES` (65535/65536), `PROGRAM_OPS` (1<<20), `PROGRAM_BLOCKS` (1<<19), `PROGRAM_SLOTS` (1<<18), `compile_modules(NULL, 0, &e)`, and tighter malformed-IR checks exercising `same_types()`, `specialized`, `header()` caps, and program totals.
* Expanded `tests/differential/modules.cmake` with `import fn`/`import 123` E103 checks, a case-collision test (`m.ery` and `M.ery`, guarded for case-insensitive filesystems), diagnostic v2 field assertions, and SHA-256 reference and padding-block boundary tests (55, 56, 63, 64, 65, 119, 120, 128 bytes).
* Expanded `tests/defects.cmake` with 2 `owned_result()` defects and 1 `SPECIALIZATIONS` validator defect (59 total) and fixed defects 44 and 52 to avoid `-Werror=unused-function`/`-Werror=unused-variable` aborting compilation before tests run.
* Independent review confirmed and fixed 5 code defects plus 1 schema tightening: enforced `SPECIALIZATIONS` (1024) in `valid_identities()` (compiler/ir/graph.c) with validator boundary test; extracted `scan_numeral()` and `head_token()` in compiler/frontend/lexer.c so zero-alloc `imports()` preserves `E101`, `E218`, and exact numeral spans on `import @`, leading `@`, `import €`, `import m @`, `import 123u8`, `import 0x10`, and `import 0x1z`; started `read_links()` lookup at index `1` (compiler/frontend/link.c) to ignore `source[0].name` when `n > 1`; tightened `schemas/inspect.v5.json` to require `returns.owned: false` when `returns.type` is `"()"`.

Qualification evidence for 0.6.0 (host and target Ubuntu 24 x86_64, CMake 4.5+ provisioned as in .github/workflows/ci.yml; `CMakeLists.txt` remains `VERSION 4.5`):

* `cmake -P tooling/public.cmake`: passed.
* GCC Release (`tooling/gates.cmake`): **23/23 passed** (166.5 s total).
* GCC Debug with ASan and UBSan (`tooling/gates.cmake`, final 3 suites run sequentially after the command runtime cap): **23/23 passed** (`typed_native`: 165.05 s, `modules_native`: 1.60 s, `mutate`: 94.97 s).
* Clang Release: **23/23 passed** (211.30 s total).
* Clang Debug with ASan and UBSan: **22/23 passed** at CTest's default timeouts (`memory_native`: 57.61 s, `resource_native`: 83.36 s, `compose_native`: 134.16 s, `modules_native`: 2.01 s, `mutate`: 112.14 s); `typed_native` timed out at CTest's 170 s limit (unoptimized instrumented build compiles generated C with ASan+UBSan).
* Planted defects (`tests/defects.cmake`, GCC Release): earlier 58/58 passed; after adding defect 46 (`SPECIALIZATIONS` in `graph.c`), parts 2 and 3 of 4 passed (15/15 and 14/14, defect 46 noticed by `modules`).
* Benchmarks vs `79a3535` (21 alternating fresh processes, benchmarks/results.md): all 5 CLI commands stay within 5% on GCC (0.963–1.010) and Clang (0.979–1.023). Scaling (`bench_scale`, GCC Release): 970 lines / 4 modules (compile 1.03 ms, emit 2.34 ms, peak RSS 4,028 KiB), 9,597 lines / 15 modules (13.82 ms, 24.06 ms, 9,404 KiB), 95,881 lines / 127 modules (134.67 ms, 246.70 ms, 79,324 KiB). Native builds of the 95,881-line single 28.8 MB emitted C unit succeeded under Clang `-O0` (25.6 s) and hit the POSIX driver's 30 s compiler deadline under GCC and Clang `-O2`.
* Hosted CI (`.github/workflows/ci.yml`) runs Ubuntu 24 x86_64 and macOS 15 arm64 in `Release` with `SANITIZE=OFF` and `SANITIZE=ON`. Not run locally: macOS x86_64/arm64, Linux arm64 (hardware or emulated), Windows, and `observe_tool` diff against `79a3535` (EryIR 8 changed internal headers).

## Entry points

`build-release/erydan run examples/composition/table.ery --json` and `build-release/erydan build examples/composition/table.ery --backend c --out demo`, then ./demo under a timeout. Use a fresh destination. Builds use `-O2`; `--opt 0` debugs and `--json` prints the flags. `erydan inspect FILE --json --schema 5` prints modules, source revisions, functions, inferred types and access modes.

The language has integers of 8 to 64 bits, signed and unsigned, `bool`, structs, enums, checked and wrapping arithmetic, bitwise operators, shifts, checked `cast`, `sizeof` and `alignof`, typed fixed arrays, typed region buffers, owned buffers that move between functions, structs that own buffers, read-only typed slices, slice parameters that are shared or lent exclusively for one call, also over disjoint ranges of one storage, local modules (`import`, `pub`, `name::item`), opt-in `generic fn` with bounded static monomorphization, `let mut`, `if`, `while`, `return`, calls to earlier functions, functions that return nothing and function headers whose types are optional. Rules: docs/language/grammar.md, semantics.md, memory.md and modules.md. No recursion, floating point, named mutable slices, owners in elements, moves out of a field, FFI or runtime library.

Start at include/erydan/ery.h and compiler/compile.c. compiler/frontend lowers to EryIR 9 (docs/internals/ir.md), compiler/frontend/owner.c holds the rules of moves, apart.c those of disjoint ranges, link.c module linkage, call.c generic monomorphization and compiler/semantic/infer.c decides open types. compiler/ir/layout.c computes sizes and offsets. The validator, compiler/ir/validate.c with graph.c, rules.c, flow.c and separate.c, gates the interpreter and both backends. driver/modules.c performs confined source-root loading. compiler/std/io.ery is the standard library and driver/streams.c gives `run --app` the real streams. docs/architecture.md says which file owns what.

## Earlier change: structs that own buffers and loans of disjoint ranges, version 0.5.0

Decisions are in docs/adr/017-composition.md.

* A struct field may be `own T[]`. A struct with such a field, or with an owning struct in it, is an owner as a whole: constructed complete, moved with `move`, returned, passed to a parameter that takes it, and released once, fields last declared first. Its buffers are lent, written and replaced through paths such as `q.inner.body[..]`. Fields that own nothing are copied out.
* Moving a part is E229. Reading a field of an owner that has no name is E208. An owning struct declared without a value is E221.
* One call may be lent several ranges of one storage if their bounds, as sums of names and numbers, show that they cannot overlap. Everything else stays E223. There is no run-time check for it.
* EryIR 7: EXTRACT and REPLACE, field type `BUFFER + t`, and MOVE, REFILL, DROP and the element accesses on owning structs. The validator finds out from EryIR alone which types own, which buffer an instruction means, who owns what on every edge and which ranges are separate. EryIR has nowhere to claim any of it.
* Inspection v4 is new and must be asked for. v1 to v3 are unchanged. Asked about a signature that they cannot state, v2 and v3 answer E013.
* The parser had 1,054 lines in one file and the validator 787. Both are divided by responsibility, as are the C emitter and the interpreter. AGENTS.md has rules for ownership of data between subsystems, dependencies and file size, and docs/architecture.md says who owns what.
* The path conditions of the validator check uses while they follow the graph, in one pass instead of two.
* New suites `compose`, `hostile`, `separate` and `compose_native`, new kernels `parcel` and `split`, and tests/defects.cmake, which plants 41 defects and is run by hand.

Files over 700 lines, as the review rule asks: tests/conformance/flow.c (872) and tests/differential/compose.c (716) were changed and have one responsibility each, a graph model and a program generator. tests/conformance/infer.c (942) changed in one line. tests/conformance/types.c, tests/conformance/resource.c and tests/differential/resource.c were not touched, nor was tests/differential/typed.c, which has 1,448 lines and must be divided, or approved by a maintainer, before its next change.

Measurements are in benchmarks/results.md.

## Compatibility

Every program accepted before this change is still accepted, with the same result, traps, fuel consumption and byte-identical C. Programs with an `own T[]` field were E202 or E221 and programs with two loans of one storage E223. Some of them are now accepted. No name became reserved.

Codes E213 to E217 and E403 to E406 belong to the Memory Core, E218 to E222 and E407 to E409 to the Type & Data Core, E223 to E225 to inference and loans, E226 to E228 and E013 to the Resource Core, E229 to this one. Build tools against EryIR must handle IR 7. It requires `target` to be 0 in an element access that does not name an owning struct, where IR 6 ignored it. The CMake floor is 4.5 and hosted CI provisions it as DEVELOPMENT.md describes. The gates once passed in a scratch copy with the floor lowered to 3.20, so the floor is a policy choice that only a maintainer should change.

## Evidence

Record host and target by OS name, major version and architecture only, as set out in AGENTS.md.

For this change:

* Host and target Ubuntu 24 x86_64, GCC and Clang: `cmake -P tooling/gates.cmake` passed in fresh trees with both. Publication check, then nineteen suites in Release and in Debug with ASan, UBSan and leak detection.
* Differential: 20,000 generated programs with owning structs agreed between an independent evaluator with its own ownership rules and the interpreter: 8,080 values, 6,936 traps, 4,984 refused, 259,620 injected allocation failures, and the order of every release. The suite repeats 10,000 and runs 24 natively at `-O0` and `-O2`.
* Separation: on 1,000,000 random calls the parser and the validator accepted exactly the 268,215 that an independent model accepts, 38,246 of them through a third range, and no accepted call lent an element twice for any small value of its variables.
* Ownership model: the validator agreed with the path-state model on 2,000,000 random graphs with four seeds.
* One pass instead of two in the path conditions: over 1,553,000 functions from random graphs, mutated EryIR and the control and resource suites, a scratch build also ran the two-pass form and got the same verdict and facts. For every accepted function it walked each block again from its stored facts and compared every edge, so the accepted facts are shown to hold without relying on the order of visits. That build is not in the repository.
* Planted defects: 41 in the new rules, one at a time. Each was noticed by a suite. The first run missed five, which led to new tests: a load of the same slot in another block, a window of a window, windows that a REPLACE makes stale, the element type of a member, and a copy of an owning member.
* Old against new, compared with 7bd6448: 400,000 source mutations over all earlier examples and kernels gave identical verdicts, codes, spans, results and C. Of 400,000 mutations of EryIR, 1,896 that the old build accepted are now refused, all of them for a `target` that IR 7 requires to be 0. A build without that rule gave identical lines for all 400,000.
* Memcheck: 3,000 mutations, 200 generated programs with 2,630 allocation failures and the `compose` suite, no error and no leak.
* Host Ubuntu 24 x86_64, target Linux arm64 under user-mode emulation, not on hardware: core, control, memory, resource, types, compose, hostile, flow, infer, separate (20,000 calls), mutate (16,000 cases) and 2,000 generated programs in the interpreter. 60 generated programs and the three composition examples, cross-compiled at `-O2`, matched their expectations. The driver, the CLI script, oom and the native suites were not run there.
* Performance against 7bd6448: benchmarks/results.md. No compilation or command is slower by more than 1%. Three interpreter workloads with GCC are 5% to 8% slower with equal instruction counts, and equal when the code is aligned. The smallest takes 3 nanoseconds more to prepare.
* Hosted CI runs Ubuntu 24 x86_64 and macOS 15 arm64, each in Release and with sanitizers. The jobs of the commit are the record of what ran there.
* Not run: macOS on any architecture, Linux arm64 hardware, Windows, coverage-guided fuzzing, model checking.

For version 0.4 and not repeated since:

* 60,000 generated programs with owned buffers and 1,800,000 graphs agreed with their models.

For version 0.3 and not repeated since:

* Hosted CI passed on Ubuntu 24 x86_64 in Release and with sanitizers, and on macOS 15 arm64 in Release. The macOS sanitizer job passed for the same source on its pull request. On the main branch that job was cancelled before it ran. Nothing has run on macOS x86_64 since before version 0.3, and hosted CI has no job for it.

For the Type & Data Core:

* Exhaustive in native code: only the 8-bit combinations that do not trap, with shift counts 0 to 7. Native traps are sampled. The suites repeat this on every run.

## Risks and limits

Ownership is whole and static, for a struct as for a buffer: no field can be moved out or exchanged, only replaced, and a struct cannot be lent as a whole. An owner moved on one branch cannot be used after the join, a buffer moved in a loop must be replaced in the same iteration, and a part of a buffer cannot be moved. A replaced buffer counts against the budget until the new one exists. The place of release is visible in EryIR and not in the source. Reported spans of a release are those of the statement that causes it. Released memory is not cleared. A function that takes a buffer only to release it needs `own T[]`. A trap in a native program finds its buffers through a table that the emitter maintains and nothing proves.

Disjoint ranges are accepted only when sums of names and numbers prove them. A condition such as `if i < j` proves nothing, a product or `len` must be given a name to stand in both bounds, and slices of named slices never qualify. A slice made before a loan is dead after it even if the loan wrote elsewhere. One function has one signature, so an unannotated function cannot serve two types. An unused parameter gets its type from a caller and needs one written only if no caller decides it. So does a parameter whose uses fit several integer widths. Numbers without a suffix are `u64` and do not adapt. A field read of an open type needs the field name to belong to one struct. Suites share a build directory and the driver suite inspects it, so do not run `ctest` in parallel within one tree.

While a binding or function is named like a literal ending, such as `u8` or `x10`, the literals `1u8` and `0x10` read as a number and that name. This is almost always a compile error in new code, but `let u8=2 let x=1u8` is accepted with its earlier meaning. Linux and macOS are the primary platforms. Windows is outside hosted CI.

Memory safety of native output rests on the emitter and the C compiler and is sampled, not proven. Index, slice, arithmetic and conversion checks are dynamic. The C backend eliminates none of them, and native code leaves out those that the witness shows to pass. Structs cannot hold arrays, region buffers or slices and cannot be elements. A struct in the interpreter takes eight bytes per scalar member. The slice freeze is lexical and rejects some safe programs. A region buffer cannot be returned, moved or allocated into an outer region. Allocations in a loop accumulate until their region exits. Fixed arrays and struct values live on the C stack. The program arena is not cleared, so any new consumer of EryIR must stay below the validated counts. Clang reports a self-comparison warning when a program compares an immutable binding with itself; the build succeeds and the result is unaffected. Known limitation: emitting a large multi-module program as one C translation unit (such as the 95,881-line scaling workload, 28.8 MB of C) can exceed the POSIX driver's 30-second C-compiler deadline (GCC `-O0`/`-O2` and Clang `-O2` time out; Clang `-O0` finishes in 25.6 s); keep the deadline unchanged rather than hiding the single-unit scalability bottleneck. Trusted toolchain and output parent, limited process containment, filesystem races, best-effort scratch cleanup, no external IR reader, no proof of translation or artifact safety. Native programs may not terminate. The interpreter budget has no CLI option. Byte spans and function identity associations still depend on correct lowering. Distribution terms are in LICENSE and have had no legal review.

## Dependency-ordered backlog

1. **Recommended next task**: decide whether the runtimes stay trusted by digest, or whether the witness should follow their bytes too. They are the largest part of native code that only tests cover. After that, a decision on `emit_x64_body`, whose cases the native backend covers.
2. Decide whether macOS x86_64 and Linux arm64 hardware need hosted jobs or leave the list of primary targets. Neither has evidence for this version beyond emulation of the second.
3. Close the interpreter regressions of the Type & Data Core: frame setup classifies each instruction on every run, and calls test for struct values.
4. Move the checkout action to a release that runs on the current action runtime, since the pinned one draws a deprecation warning.
5. Arrays of structs and tagged unions, once element access has a rule for aggregates. Owners in elements need a rule for moving one of them first.
6. Retain declaration spellings and expose a revision-bound read-only symbol and direct-dependency query using the existing schemas. Leave writes disabled.
7. Add bounded evidence replay before the C backend removes any check.
8. Use the snapshot service for lossless body edits, atomic conflict checks and crash recovery.

## Native platform design

docs/design/native/ proposes how to reach the GPU, display and windows of Linux and macOS from Erydan and how to emit machine code without a C compiler. Of it, the native backend exists for x86_64 Linux (ADR 019, ADR 021, ADR 022, ADR 023). The rest is neither implemented nor accepted and changes no backlog item until a maintainer makes the decisions listed there. Platform facts in it were checked against public documentation only: nothing was built or run for the rest.
