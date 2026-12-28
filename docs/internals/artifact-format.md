# Receipt design (future)

The [receipt](../../schemas/receipt.v1.json) identifies the exact final artifact bytes by SHA-256 and binds target, profile, source manifest, toolchain manifest, settings and validation report. External evidence is addressed by digest. Serialize structured inputs as UTF-8 RFC 8785 canonical JSON. Encode large integers as decimal strings, digests as lowercase hex and collections in semantic-key order where order is immaterial. Reject duplicate keys, path aliases and incompatible schema versions.

Source manifest rows contain normalized workspace-relative slash paths and digests of raw file bytes, including lockfiles and dependency sources. Reject absolute paths and traversal. Toolchain rows include compiler, backend, assembler, linker, runtime and checker versions and binary digests. Settings include language version, target descriptor, features, optimization pipeline, budgets and approved assumptions. Exclude timestamps and host paths. Validation evidence must name the same inputs and relevant output byte ranges without hashing the receipt itself.

Verification recomputes digests and policy coverage. A matching hash provides integrity relative to a known value. Authenticated provenance additionally needs a trusted signer and policy over canonical receipt bytes. Formal claims independently require checked evidence. No signature or receipt generation exists.

# Release index

`erydan-release.txt` is what a release signs. It is ASCII, at most 4,096 bytes, and every line ends with one line feed:

```text
erydan-release 1
version 0.19.0
released 2026-12-28
archive x86_64-macos 1234567 SHA256
```

The first line is the version of the form. `version` is three decimal numbers below 100,000 without leading zeros. From one to 16 lines `archive` follow, each with a target that no other has, the bytes of the archive, from 1 to 268,435,456, and its SHA-256 as 64 lower case digits. The archive is `erydan-VERSION-TARGET.tar.gz`. No other line, space or spelling is accepted, so a later form needs another first line.

`erydan-release.txt.minisig` is its signature by minisign, of the kind that signs the BLAKE2b of a file (`ED`). The kind that signs the file itself (`Ed`) is refused. The trusted comment is checked and has no meaning.

A release with the tag `vVERSION` has both files and the archives. The newest one is found where the hosting puts the latest release. An archive is always fetched by the version in the index, so a release that is published in between cannot mix with it. tooling/release.cmake makes the index and driver/release.c reads it.
