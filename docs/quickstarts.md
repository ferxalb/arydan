# Quickstarts

Each example runs with `ery` from a packaged install or `build-release/erydan`.

## CLI project

```sh
ery new hello
cd hello
ery check
ery test
ery build --release --backend native --json
ery run
```

Switch backends explicitly without changing optimization profile:

```sh
ery build --release --backend c
ery build --debug
```

## HTTP service (single or supervised workers)

```sh
ery run examples/edition/concurrent_api.ery --allow-net
```

The example configures `app.workers(2)`, `app.connections(1024)`, and `app.timeout(5000)`. Handler traps isolate to the failing worker process and trigger bounded restarts with backoff; `SIGTERM` stops accepting new connections and drains in-flight requests up to the configured timeout.

## HTTPS service

Pass PKCS#12 identity bytes in memory under `--allow-net --allow-files`:

```sh
ery run server.ery --allow-net --allow-files
```

On macOS, in-memory key import requires macOS 15 or newer (`kSecImportToMemoryOnly`). Older macOS versions refuse `listen_tls` without writing keys to the login keychain. On Linux, TLS requires an `erydan` that was built with OpenSSL.

## Typed JSON models

```sh
ery run examples/edition/json_models.ery
```

Demonstrates nested structs, `List[Text]`, `List[Item]`, `Text?` with explicit `missing` vs `is_null` vs `present`, `json.decode`, `json.diagnose`, and round-trip `json.encode`.

## Bounded streaming upload and download

```sh
ery run examples/edition/storage.ery --allow-net
```

Exposes `PUT /objects/:name` (bounded `Content-Length` and chunked uploads with incremental FNV-1a hashing), `GET /objects/:name` (sized streaming download), and `GET /chunked` (chunked streaming download) using constant-size 4 KiB buffers.

## WebAssembly module

```sh
ery new pure
cp examples/edition/pure.ery pure/src/main.ery
cd pure
ery build --wasm
```

Produces `build/wasm/pure.wasm` with no imports (`wasm32-core`).

## Native library for C

```sh
erydan build examples/library/parts.ery --backend native --target x86_64-macos \
  --library --out libparts.a --header parts.h
```

See [Library](language/library.md) for ABI and memory rules.
