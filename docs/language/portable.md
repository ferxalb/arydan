# Portable modules

`erydan build FILE --backend wasm --target wasm32-core --out OUT` makes a WebAssembly module that asks its host for nothing: it has no imports, one memory of a fixed size and a few exports. Whoever can run a core module can use it. This is version 1 of its contract. A later version that is not compatible has another number in `ery.abi`.

The module computes and the host does the input and output. A program that uses streams, files, sockets or the clock is refused, with E509 at the place that does. It gets what it works on as arguments and gives back bytes.

## Exports

| Name | Is |
| --- | --- |
| `memory` | the memory. It cannot grow |
| `ery.abi` | constant `i32`, the version of this contract: 1 |
| `ery.trap` | constant `i32`, the address of the [trap record](#traps) |
| `ery.exchange`, `ery.exchange_size` | constants `i32`, where the memory for the host begins and how many bytes it has, at least 1,048,576 |
| `ery_main` | `main`, and its result as `i64` |
| `ery_NAME` | the public function NAME of the root module, unless it is generic |

| Erydan | WebAssembly |
| --- | --- |
| `u64`, `i64` | `i64` |
| `u8`, `i8`, `u16`, `i16`, `u32`, `i32` | `i32`. Of a narrower argument only the low bits count. A result is extended by its sign or with zeros |
| `bool` | `i32`. Of an argument only the lowest bit counts |
| `T[]`, `mut T[]` of integers | two `i32`: the address, and the number of elements |

An enum, a struct, an owned buffer and a slice of `bool` have no form here (E506). In JavaScript an `i64` is a signed BigInt, so a host reads a `u64` with `BigInt.asUintN(64, x)`.

## Memory

* **The host writes only in the exchange memory**, and only between calls. It decides where in it each buffer lies. The module never writes there but through a `mut` slice, and keeps no address after a call.
* A slice may begin at any address, also one that is not a multiple of its element. Numbers in memory have their lowest byte first.
* Every entry checks its slices before anything runs: at most 1,048,576 elements (E410), all of it inside the exchange memory, and no `mut` slice over another (E411). A slice of no elements may have any address.
* These checks protect the module from a mistake. The host can write all of the memory, so they do not protect the module from its host.
* Behind the exchange memory a module with `region` has the memory for the largest [budget](memory.md), about 8 MiB. It is the same for every call and never grows.

## Traps

A trap ends the call by the instruction `unreachable`. Before that the module writes four `u32` at `ery.trap`: the code, where it starts and ends in the source, and the module it is in, with 0 for the root. A module N of an import is N + 1. E410 and E411 have no place and are 0 to 0.

Every entry first sets the code to 0. So a call that ended with code 0 was stopped by the engine, for example for lack of stack. After any trap the next call begins anew. What a function wrote before its trap stays written.

## Requests and responses

A function that answers requests can have one form, for every host that carries them:

```erydan
pub fn handle(request: u8[], response: mut u8[]) -> u64
```

Both buffers are the caller's, before, during and after the call. The function writes at most `len(response)` bytes. The upper 32 bits of the result are the outcome and the lower 32 the bytes that were written:

| Outcome | Means |
| --- | --- |
| 0 | done, and the response is whole |
| 2 | the response did not fit. Nothing in it means anything |
| 4 | the request is not a frame of this version |
| 7 | the function failed for another reason |

A frame is 16 bytes and three parts behind them, without gaps. Every number has its lowest byte first.

| Offset | Bytes | Is |
| --- | --- | --- |
| 0 | 1 | version, 1 |
| 1 | 1 | 1 for a request, 2 for a response |
| 2 | 2 | the method: 1 GET, 2 HEAD, 3 POST, 4 PUT, 5 DELETE, 6 CONNECT, 7 OPTIONS, 8 TRACE, 9 PATCH, 0 any other. In a response the status |
| 4 | 4 | bytes of the target, 0 in a response |
| 8 | 4 | bytes of the headers |
| 12 | 4 | bytes of the body |

A header is the length of its name and of its value, two bytes each, then both. The frame is a layout of bytes in a program and no part of the compiler. [examples/portable](../../examples/portable) has it in `exchange.ery`, an application on it in `service.ery` and a host for JavaScript in `host.mjs`.

The same `handle` is a function of a [library for C](library.md), so a native server can call it with the same bytes:

```sh
build/erydan build examples/portable/service.ery --backend wasm --target wasm32-core --out service.wasm
build/erydan build examples/portable/service.ery --host --library --out libservice.a --header service.h
```

## What it does not do

* **No WASI and no component.** There is no import, no WIT and no `wasi:http`. The frame has the fields and the numbers of methods that an adapter to them would need, and the contract has room for it: an adapter lies outside a module, which stays as it is. None is written.
* **No streaming.** A request and its response are whole, and both fit in the exchange memory.
* **No owned buffers**: nothing with `own` or with a struct that owns.
* **No limit of time.** A module has no budget. A host that runs what it does not trust has to end it by its own means.
