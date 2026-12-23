# Memory

**Implemented.** Elements are integers or `bool`. There are no pointers, references to scalars, garbage collection, reference counts or implicit allocation.

## Storage

| Kind | Made by | Length | Lives until |
| --- | --- | --- | --- |
| fixed array | `[a, b]`, `array(n)`, `array(T, n)`, `copy(x)` | known at check time | the end of its block |
| buffer | `alloc(n)`, `alloc(T, n)` | computed at run time | its region exits |
| slice | `x[low..high]`, `x` when `x` is a slice | computed at run time | the end of its block, and never longer than `x` |

The element type is `T` in `array(T, n)` and `alloc(T, n)`, `u64` in `array(n)` and `alloc(n)`, and the type of the first element in a literal, whose other elements must match it. `[]` holds `u64`. Every new array or buffer is zeroed, which is `false` for `bool`, then an array literal stores its elements in written order. Uninitialized elements therefore cannot be read. Each execution of a declaration yields fresh contents, so a declaration in a loop starts from zero again.

`copy(x)` makes an independent fixed array with the elements of the fixed array `x`. Buffers are not copied by the language. Write a loop into a second buffer.

Structs and enums cannot be elements, and no struct field can hold storage.

## Ownership

The binding that declares an array or buffer is its only owner and its only identity. An owner may be indexed, sliced, measured with `len` and copied if it is a fixed array. It cannot be used as a value: no second binding, assignment, argument or result (E213). No storage type can be written in a `let` annotation or a result type.

Element stores require `let mut` (E209). `let` storage is read-only.

## Slices

A slice is a read-only window. It is bound only by an immutable `let` (E214), passed only to a `T[]` parameter of its element type and never returned or assigned. Stores through a slice are rejected (E215). A function that receives a slice cannot keep it, because nothing it can write or return holds one.

While a named slice of some storage is in scope, stores to that storage are rejected (E216), whether or not the slice is used again and whether or not the ranges overlap. The freeze ends with the block that declares the slice. A slice made only for one expression or call, such as `sum(a[..])`, freezes nothing. Any number of slices may coexist, including two views of the same storage passed to one call.

## Regions

`region { ... }` owns the buffers allocated directly inside it, including those allocated by its nested `if` and `while` blocks. `alloc` always uses the innermost enclosing region of the same function and is rejected outside one (E217). There are no region names or handles, so nothing can allocate into an outer region, move a buffer between regions or pass a region to a callee.

Leaving the block releases every buffer of the region. `return` inside regions evaluates its result, releases the open regions from the inside out, then returns. Regions therefore always close in reverse order of opening. A trap ends the program.

A buffer's name is visible only inside the block that declares it, which lies inside its region, and slices are bound after their storage in the same or an inner block. So no name can reach released storage.

Allocations made by a loop inside one region accumulate until the region exits. Put a `region` inside the loop to release them each iteration.

## Access checks

| Operation | Requirement | Trap and span |
| --- | --- | --- |
| `x[i]`, `x[i] = v` | `i < len(x)` | E403 at `[` |
| `x[a..b]` | `a <= b && b <= len(x)` | E404 at `..` |
| `alloc(n)` | fits the budget | E405 at `alloc` |
| `alloc(n)` | the host supplies memory | E406 at `alloc` |

Indexes, bounds and lengths are `u64` and count elements. An omitted low bound is 0 and an omitted high bound is the length. In `x[i]` and `x[a..b]` the operands are evaluated left to right and then checked. In `x[i] = v`, `i` is evaluated, then `v`, then the bound is checked and the store happens, so a trap in `v` is reported ahead of a bad `i`.

## Layout

| Type | Size in bytes | Alignment |
| --- | --- | --- |
| `u8` `i8` `bool` | 1 | 1 |
| `u16` `i16` | 2 | 2 |
| `u32` `i32` | 4 | 4 |
| `u64` `i64` | 8 | 8 |
| enum | that of its backing type | the same |
| struct | see below | the largest of its fields |

A struct places its fields in declaration order, each at the next multiple of its alignment, and rounds its size up to a multiple of its own alignment. `bool` is one byte holding 0 or 1. Every host computes the same numbers: they come from these rules, not from a C compiler. Emitted C asserts at compile time that its structs agree with them.

Elements of an array or buffer are packed at the size of their type.

Layout is not a serialization format or an ABI. Byte order, padding contents and the representation of a value are not observable, so binary formats are decoded by reading bytes and combining them with explicit shifts.

## Budgets

A program may hold at most 1,048,576 live buffer elements and 4,096 live allocations at once, counting empty buffers. Exceeding either is E405. This limit counts elements whatever their type and is part of program meaning: the interpreter and native code enforce it identically. E406 is different. It reports that the host could not supply memory within the budget, and whether it happens depends on the host.

## Not provided

Mutable slices, returning or storing storage, moving ownership, region names or handles, lifetime parameters, arrays of structs or enums, storage inside structs, packed layouts, reinterpreting memory, raw pointers, and growing a buffer.
