# ADR 028 · Accepted for Native Performance Core

Writes the executable of a native program without a linker. Contracts: [native backend](../internals/native.md#without-a-linker). Extends [ADR 019](019-native-backend.md).

## Context

An object of Erydan has one section of code, no data and no name from outside. All that a linker does with it is to put the code at an address and to fill in the distances of its calls. For that a build started a process, wrote and read files, and needed a tool that a host may not have for the target.

## Decision

* **An option, not the default.** `--no-linker` asks for it. Without it a build is what it was, with the same tool and the same bytes. Objects and libraries for C are not changed.
* **The writer uses the text and links that the object is made of**, once every function was accepted. It has 176 bytes of headers: one segment that is read and run, and one that says that the stack does not run. The headers have a page of the file for themselves and are not mapped, and the last page of code is filled with `int3`. No sections, symbols, notes, dates or data.
* **The check knows one file.** The object is checked against the text as always. The file is then compared with the object by the check that a linker's file has to pass, and in addition every field, every byte that is not used and the size have to be the one value that they can have. So each change of a single bit is refused.
* **The object is still made**, since it is what the check compares with, and its digest stays in the record.
* **Any host that has files can make one**, as for libraries. It runs on the target only.

## Consequences

* The record of such a build is [version 7](../../schemas/build.v7.json), with the size and digest of the file beside those of the object. As no linker decides about the layout, the file is the same from every host.
* A debugger or profiler has no names to show. Who needs them uses the linker.
* The file has a multiple of 4,096 bytes, at least 8,192.
