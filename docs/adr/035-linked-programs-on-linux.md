# ADR 035 · Accepted

A native program with `std::netx` for Linux x86-64 is loaded with the C library and, if it has TLS, with OpenSSL. What is made and checked is in [native code](../internals/native.md#stdnetx-on-linux).

## Context

Native code for Linux enters the kernel itself, and its files have no interpreter and no libraries. `std::netx` is C in `libery_netx.a`: an event loop, names of hosts, TLS and a supervisor of processes. It stands on the C library and OpenSSL. Until now such a program was refused on Linux with E504, so the web server of Edition 2026 had only the C backend there.

## Decision

* **The C library is loaded, and only for these programs.** Every other native program stays as it was, byte for byte, without a loader.
* **The library is prepared by its own documented way.** The process starts in code of Erydan that calls `__libc_start_main`, which calls the start of the runtime. Calling into a C library that did not prepare itself is undefined, and the start files of a C compiler would be code that nothing here knows.
* **The runtime is the same one.** It enters the kernel itself as before and ends the process by `exit_group`. Only the instruction that finds the arguments differs, because they are in another place. No second implementation of memory, traps and streams has to be held to the contracts.
* **The linked file is checked like that of macOS.** The libraries are a fixed list without a path. Each relocation, jump and symbol that leads code or data out of the program has to be one that is expected, and the code of the object has to be in the file unchanged. The code of the archive is not compared, and the driver vouches for it, as on macOS.
* **`--dynamic` has the same check.** A library for Linux needs nothing outside of itself. It exports the functions of the header and nothing else, and has no relocation, so nothing runs when it is loaded.
* **No fallback.** If the check refuses the file, no program is written.

## Consequences

* These programs trust the loader, the C library and OpenSSL of the host they run on, and need versions that are not older than those they were linked with.
* `--no-linker` stays refused for them, since there is an archive to link.
* ARM64 on Linux has no native backend and uses the C backend for all of this.
