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

Add `PREFIX/bin` to your shell `PATH` manually if needed. `install.sh` never edits shell profiles, runs telemetry, downloads anything, or overwrites unrelated files.

## Updates

```sh
ery update --check    # is there a newer release?
ery update            # install it
```

| Command | Does |
| --- | --- |
| `ery update` | installs the newest release in the place of this one |
| `ery update --check` | says which release that is and changes nothing |
| `ery update --version V` | installs that release. The version that is installed already is installed again, which repairs it |
| `ery update --version V --allow-downgrade` | the same for an older one |
| `ery update --from DIR` | takes the files from a directory instead of the network, with any of the above |
| `--json` | gives one [record](cli.md#json) instead of lines, or a diagnostic |

`ery update` runs only when it is given. No other command looks for a release. It uses the `curl` of the system at `/usr/bin/curl`, over https and without its configuration files or the proxy of the environment. Where that does not get through, fetch `erydan-release.txt`, `erydan-release.txt.minisig` and the archive for the host by another way and name their directory with `--from`. They are checked in the same way.

What happens, in this order:

1. The index of the release and its [minisign](internals/artifact-format.md#release-index) signature are fetched. A key that is part of the installed compiler has to have signed it. `ery doctor` names those keys.
2. The archive for this host is fetched and has to have the size and the SHA-256 that were signed.
3. It is unpacked in a private directory in the prefix, and the new compiler has to start on this host and say its version.
4. Its `install.sh` replaces the files, the compiler last.

Until step 4 nothing of the installation has changed, and an interruption with Ctrl-C ends the command. During steps 3 and 4 it is ignored. The status is 0 if there was nothing to do, a newer release was found or it was installed, 1 if not and 2 for a wrong command line.

| | |
| --- | --- |
| E024 | this compiler cannot replace itself: it was built without a key, was not installed by `install.sh`, belongs to another user, or another update is running |
| E025 | the release cannot be fetched, or does not exist |
| E026 | the release is not signed by a key of this compiler, or is not what was signed |
| E027 | the release has nothing for this host, or is older and `--allow-downgrade` is missing |
| E028 | the release does not run here or could not be installed. What had been replaced was put back |

**When a key is replaced**, the last release that the old key signs has a compiler that knows both. Who skipped it installs that one first with `--version`.

## The first install

No compiler is there yet to check the first archive. Each one has a signature of its own for that, `ARCHIVE.minisig`, and the public key is in tooling/release.pub of the repository:

```sh
minisign -V -p release.pub -m erydan-VERSION-TARGET.tar.gz
```

Releases for macOS are not notarized by Apple. A browser marks what it fetches, and macOS refuses to run a program with that mark. `curl` sets none. Remove it from an archive that you have verified, before you unpack it, with `xattr -d com.apple.quarantine ARCHIVE`.

## What install.sh does

`install.sh` verifies every regular file against `SHA256SUMS`, stages the release beside the destination, records ownership in `share/erydan/.installed-manifest` and replaces each file by a rename, the compiler last. Files of the older release that the new one does not have are removed. A file that no Erydan manifest names is never replaced, and stops the installer before anything changes.

After a failure, or an interruption by a signal, everything is put back. An installer that was killed cannot do that. The compiler in the prefix still runs then, and installing again completes it. Directories `.erydan-stage-*` and `.erydan-backup-*` that it left can be removed.

## Uninstall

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

A compiler that was built and not installed by `install.sh` does not update itself. Package a relocatable release archive from a built tree, whose version is that of its compiler:

```sh
cmake -Dbuild=build-release -Dout=dist -Dtarget=x86_64-macos -P tooling/package.cmake
```

[DEVELOPMENT.md](../DEVELOPMENT.md#publishing-a-release) says how releases are signed.

## Destination system tools

| Target | Required on destination machine |
| --- | --- |
| `x86_64-macos` | Apple developer tools (`xcrun`, `ld`, macOS SDK) resolved at runtime; C compiler only for `--backend c` |
| `aarch64-macos` | Apple developer tools (`xcrun`, `ld`, macOS SDK) resolved at runtime; C compiler only for `--backend c` |
| `x86_64-linux` | System linker (`ld`) for native builds. A native program with `std::netx` is also linked with the C library and, where the compiler was built with OpenSSL, with that, so the files for developers of both are needed (`libc.so`, `libssl.so`). C17 compiler for `--backend c` |
| `wasm32-core` | None |

## Troubleshooting

- `ery doctor` reports resolved `cc`, `ld`, macOS SDK availability, and supported backends.
- On macOS, `xcrun --sdk macosx --show-sdk-path` must succeed to link native binaries.
- On Linux, a native build of a server that ends with E501 while `ery doctor` finds the linker and the network runtime lacks the files for developers of the C library or of OpenSSL.
- On macOS versions before macOS 15, `app.listen_tls` fails closed because in-memory PKCS#12 import (`kSecImportToMemoryOnly`) is unavailable; login keychain persistence is never used.
- For explicit `--backend native`, Erydan never falls back silently to C. Use `--backend c` where a target has no native backend (such as `aarch64-linux`).
