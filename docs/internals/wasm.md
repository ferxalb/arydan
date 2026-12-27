# WebAssembly

compiler/backend/wasm makes a module for `wasm32-core`. The decision is [ADR 032](../adr/032-portable-modules.md), and what a host sees is in [portable modules](../language/portable.md).

## Stages

| Where | Does | In |
| --- | --- | --- |
| lower.c | writes a function of EryIR as a table of numbers. Structs become their scalars, slices an address and a length | C |
| emit.c | chooses the functions that `main` or an export reaches, holds the memory, asks for each part and joins them | C |
| wasm_module.ery, wasm_function.ery, wasm_flow.ery, wasm_code.ery, wasm_bytes.ery | sections and entries, one function, its nesting, each operation, numbers | Erydan |
| wasm_check.ery, wasm_body.ery, wasm_read.ery | the check of the finished bytes | Erydan |
| check.c | the memory of the check, and what each export has to be | C |

The files in Erydan are in tooling/erydan and become [parts](../adr/031-erydan-in-erydan.md). A trap in one ends the compiler with status 121 and publishes nothing.

## Code

* A scalar is an `i64` with the value that the interpreter has, extended by its sign or with zeros. A slice is an `i32` and an `i64`. Each register and slot is a local.
* An address is an `i32`. A bound is checked in 64 bits before an address is computed from it.
* A check stands before its operation, in the order of EryIR. Division by zero, an overflow and a shift that is too long never reach the engine.
* A function with a struct as its result leaves it in memory that all functions share, and the caller takes it at once.

## Memory

| From | Holds |
| --- | --- |
| 0 | nothing |
| 16 | the trap record, 16 bytes |
| 32 | the top of the buffers of regions, their number and the elements in use, 16 bytes |
| 48 | results that are structs, what each open region found, arrays, literals |
| the next multiple of 16 | the exchange memory, 1 MiB |
| behind it | buffers of regions, if the program has any |

## Operations

Supported: parameters, constants and arithmetic of every width with its traps, wrapping and bitwise operations, shifts, comparisons, conversions with those to an enum, `load` and `store`, calls, arrays, `copy`, `len`, `index`, `set`, slices and loans, the bulk operations on bytes, sizes and alignments, structs that own nothing, regions and `alloc`.

Refused with E509: owned buffers and structs that have them, streams, arguments, files, sockets and the clock, and a program whose code or memory passes the limits in wasm.h. A function that nothing reaches is not looked at.

## The check

It takes the bytes, the name and types of each export and where the exchange memory has to be, and nothing else of the emitter. It requires: the sections that a module has here, in order and to the last byte; a memory whose least and most are equal and hold the exchange memory; the four constants with their values; data only below the exchange memory and not over the record; names of exports that are unique, and each public function with its types; bodies whose every instruction is known and typed; and calls only to functions before the caller, so the stack is bounded.

It refuses valid modules that Erydan would never make. It says nothing about what the code computes.
