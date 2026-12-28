# Installing Erydan

Release archives are relocatable and contain:

- `bin/erydan` and the `bin/ery` symlink
- `lib/erydan/libery_netx.a`
- `share/erydan/LICENSE`, `README.md`, selected `docs/`, `examples/`, and `editors/vscode/`
- `manifest.json`, `SHA256SUMS`, and `install.sh`

Users of packaged Erydan do not need CMake for ordinary projects.

## Install with `install.sh`

Verify an extracted archive before installing:

```sh
sh install.sh --verify-only
```

Install for the current user (`$HOME/.local` by default):

```sh
sh install.sh
```

Install to a custom prefix (spaces are supported):

```sh
sh install.sh --prefix "/opt/Erydan Preview"
```

Add `PREFIX/bin` to your shell `PATH` manually if needed. `install.sh` never edits shell profiles, runs telemetry, downloads remote code, or overwrites unrelated files.

## Upgrade, rollback, and uninstall

`install.sh` verifies every regular file against `SHA256SUMS`, stages the release beside the destination, records ownership in `share/erydan/.installed-manifest`, and swaps files into place with automatic rollback on failure or interruption. Unrelated files outside a previous Erydan manifest cause the installer to exit without modifying the prefix.

Remove an installed copy cleanly:

```sh
sh install.sh --uninstall --prefix "/opt/Erydan Preview"
```

## Build from source

With CMake 4.5+ and a C17 compiler:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel 2
cmake --install build-release --prefix /path/to/prefix
```

Package a relocatable release archive from a built tree:

```sh
cmake -Dbuild=build-release -Dout=dist -Dtarget=x86_64-macos -P tooling/package.cmake
```

## Destination system tools

| Target | Required on destination machine |
| --- | --- |
| `x86_64-macos` | Apple developer tools (`xcrun`, `ld`, macOS SDK) resolved at runtime; C compiler only for `--backend c` |
| `aarch64-macos` | Apple developer tools (`xcrun`, `ld`, macOS SDK) resolved at runtime; C compiler only for `--backend c` |
| `x86_64-linux` | System linker (`ld`) for native builds; C17 compiler (and optional OpenSSL) for `--backend c` and `std::netx` |
| `wasm32-core` | None |

## Troubleshooting

- `ery doctor` reports resolved `cc`, `ld`, macOS SDK availability, and supported backends.
- On macOS, `xcrun --sdk macosx --show-sdk-path` must succeed to link native binaries.
- On macOS versions before macOS 15, `app.listen_tls` fails closed because in-memory PKCS#12 import (`kSecImportToMemoryOnly`) is unavailable; login keychain persistence is never used.
- For explicit `--backend native`, Erydan never falls back silently to C. Use `--backend c` when a target lacks native support for a feature (such as `std::netx` on `x86_64-linux`).
