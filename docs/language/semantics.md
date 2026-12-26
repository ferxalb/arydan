# Value and execution rules

**Implemented.** Scalar types are the integers `u8 u16 u32 u64 i8 i16 i32 i64` and `bool`. A file may declare [structs and enums](#declared-types). Element storage and read-only slices are specified in [memory](memory.md).

`uN` holds 0 through 2^N - 1. `iN` holds -2^(N-1) through 2^(N-1) - 1. Widths are exact and independent of pointer size and of C's promotion rules. There is no implicit conversion: the two operands of a binary operator have the same type, except that the count of a shift is always `u64`, and a value has the type of the place that receives it. So `1u8 << 1` is valid and `1u8 << 1u8` is E208. A number without a suffix takes the type that its use requires and is otherwise `u64`, see [below](#numbers-without-a-suffix). A literal that does not fit its type is rejected at check time (E203). Check and inspect never evaluate.

## Numbers without a suffix

`let a: u8 = 5`, `x[i] = 0`, `x < 48` with `x: u8`, `f(255)` for a parameter `u8` and `return -1` from a function `-> i32` need no suffix. A file is read in two steps, and the first one alone decides for every file that it accepts:

1. Every number without a suffix is a `u64`. If the file, or an instance of a generic function, checks that way, that is its meaning.
2. If that reading ends in E208, the same file or instance is read once more. Now each such number is an unknown of its own: any integer type, or any signed one after a `-`. Uses narrow it like any other [open type](#inference). One that no use decides is a `u64`.

There is no third reading, and no other error starts a second one. A diagnostic then comes from the second reading.

* **Nothing is converted.** Only a number written without a suffix can take a type. A suffix, an annotation, a parameter or an operator that has a type keeps it, and `1u8` never meets a `u16`.
* **It must fit.** A number that its type cannot hold is E203 at the number, with its `-`. Nothing is cut and nothing is made wider.
* **Results are not numbers.** `let a: u8 = 200 + 100` checks and traps with E401 when it runs. `cast(u8, 300)` traps with E407.
* **A name has one type.** After `let a = 1` in a file that needs the second reading, `let b: u8 = a` makes `a` a `u8`, and a later use as `u16` is E208.
* **A `-` needs a decision.** `let a = -5` that nothing else uses is E224 at the number, since `u64` is ruled out.
* A shift count, an index, a slice bound and a length are `u64` as before. `main` returns `u64`, and a `bool` is no number.

Two places need a type before the file ends, and a number that is still open becomes a `u64` there. An argument that decides an instance of a generic function is one: `same(9)` is the instance for `u64`, whatever becomes of its result, and `same(-5)` is E232. The declaration of a generic function is the other: it fixes the types of the earlier functions that its body may call. Write a suffix there, or put the generic function first.

## Operators

| Operators | Operands | Result | Trap |
| --- | --- | --- | --- |
| `+` `-` `*` | integer T, T | T | E401 if the exact result is outside T |
| `/` `%` | integer T, T | T | E402 if the right is zero. E401 for the minimum of a signed T and -1 |
| unary `-` | signed T | T | E401 for the minimum of T |
| `&` `\|` `^` | integer T, T | T | none |
| unary `~` | integer T | T | none |
| `<<` | integer T, u64 | T | E408 if the count is not below the width of T. E401 if the exact result is outside T |
| `>>` | integer T, u64 | T | E408 as above |
| `wrapping_add` `wrapping_sub` `wrapping_mul` | integer T, T | T | none: the exact result modulo 2^N, read as T |
| `==` `!=` | integer T, T or enum E, E | bool | none |
| `<` `<=` `>` `>=` | integer T, T | bool | none |
| `!` | bool | bool | none |
| `&&` `\|\|` | bool, bool | bool | none |

Signed division truncates toward zero and the remainder takes the sign of the dividend, so `-7i32 / 2i32` is -3 and `-7i32 % 2i32` is -1. The minimum of a signed type divided by -1 has no representable quotient, so both `/` and `%` trap on it.

`<<` multiplies by a power of two and checks the result like any multiplication: `64i8 << 1` traps and `-64i8 << 1` is -128. `>>` of a signed value copies the sign bit, which divides by a power of two rounding toward negative infinity. `>>` of an unsigned value fills with zeros. Counts are never masked.

`&`, `|`, `^` and `~` act on the two's complement form of a value in its own width.

Operators of one precedence level associate to the left. From loosest to tightest: `||`, `&&`, comparisons, `|`, `^`, `&`, `<<` `>>`, `+` `-`, `*` `/` `%`, unary operators, field access.

## Conversions

`cast(T, v)` converts and checks.

| From | To | Trap |
| --- | --- | --- |
| integer | integer | E407 if the value is outside the destination |
| enum E | the backing type of E | none |
| the backing type of E | enum E | E409 if no variant of E has the value |

No other conversion exists, including from or to `bool`.

## Declared types

`struct Name { field: T, ... }` declares fields of integer, `bool`, enum or earlier struct types and [owned buffers](memory.md#structs-that-own-buffers), written `own T[]`. `enum Name: uN { A = 1, ... }` declares named values of an unsigned backing type, each with its own discriminant. Both have nominal identity: two declarations with the same shape are different types. A declaration is visible after its closing brace.

A struct is constructed by `Name { field: value, ... }`, which names every field exactly once, in any order. The values are evaluated in the order written. `v.field` reads a field and may be chained. A struct without an owned buffer in it is a value: binding, assignment, argument and result make independent copies. One that has any is an owner and changes hands with `move`. `v.a.b = e` replaces one field of a `let mut` binding that is already initialized on every path. Structs have no equality. Their padding cannot be observed.

`Name::Variant` is a value of an enum. Every value of an enum type is one of its variants.

`sizeof(T)` and `alignof(T)` are `u64` constants of the program, described in [layout](memory.md#layout).

## Evaluation order and traps

Operands and call arguments are evaluated left to right, completely, before the operation is applied. This includes indexes and slice bounds. An element store evaluates the index, then the value, then checks the bound. A field store evaluates the value and cannot itself trap. `a && b` evaluates `a`, and evaluates `b` only if `a` is true. `a || b` evaluates `b` only if `a` is false. A part that is not evaluated cannot trap. Every binding initializer runs in textual order even when unused.

The first trap ends execution. It reports its code and the half-open byte span of the operator, or of the word `cast` for a conversion. No later work runs, including in callers. The observable behavior of a program is its transfers on the [standard streams](streams.md) in order, and then one `u64` result, one trap or non-termination.

## Bindings and scope

`let` introduces an immutable binding, visible after its initializer. `let mut` introduces a mutable one. Only `let mut` bindings may be assigned. Parameters are immutable. Each `{ }` block opens a lexical scope. A name is visible to the end of its block. No name may be declared while another binding of that name is visible (no shadowing). Sibling blocks may reuse a name. Values are copied.

## Inference

A parameter type, a result type and the type of an initialized `let` may be left out. Their types are decided at check time and are the same as if they had been written: same width, same traps, same execution. Nothing about them remains at run time. `main` without a result type returns `u64`.

Each missing parameter or result type starts as the set of types it could have: any integer type, `bool`, any declared struct or enum or, for a parameter only, a slice of integers or `bool`. Every use narrows the set:

* an operator, condition, index, length, initializer, assignment or annotation requires its operand type;
* `x[..]`, `x[i]`, `len(x)` and `x[i] = v` require a slice, whose element type is decided separately in the same way;
* `x.field` requires a struct, and `cast(T, x)` a type that converts to `T`;
* a `let mut` initializer and a result cannot be a slice;
* `move(x)` makes a parameter without a type an owner, whose element type is decided like that of a slice, unless a field read or a type written elsewhere shows that it is an owning struct;
* a parameter whose type is found to be an owning struct takes ownership, whatever its body does with it;
* returning an [owned buffer](memory.md#owned-buffers) makes the result one, and returning no value on any path makes it nothing;
* a call makes each argument and its parameter, and the call and the callee's result, one type.

A function has one signature in the whole file, shared by all its calls. `fn id(x) { x }` may serve `u8` or `bool`, not both. Uses are taken in source order and may come after the function, so a caller can decide the type of an earlier function. The first use that leaves no candidate is rejected with E208 at that use. When the file ends, a position with more than one candidate is rejected with E224 at its parameter name, or at the function name for a result. This includes a slice whose element type is open. There is no default type but that of a [number](#numbers-without-a-suffix): `x + 1` makes `x` a `u64` where nothing else decides it, but `x + y` leaves every integer type. So a parameter that its function never uses gets its type from a caller, and a function that is never called needs annotations or uses that decide its types.

A field is read from a known struct. If `x` in `x.field` is still undecided, the read decides it when exactly one struct declared so far has that field. With several the read is rejected with E224 at the `.`, even if a later use would have decided `x`. With none it is E219 at the field name.

An inferred slice parameter also has an inferred access: exclusive if the function stores through it or passes it to an exclusive parameter, otherwise shared. See [memory](memory.md#exclusive-loans). A parameter that takes ownership moves its argument, which is seen from the body alone and never from a caller. `erydan inspect FILE --json --schema 4` prints every signature as decided. Version 3 cannot state that a parameter or result is a struct that owns buffers and answers E013 for a file that has one.

## Definite initialization

`let mut x: T` declares without a value. Every read must be preceded by an assignment on every path, decided from program structure alone:

* after `if`/`else`, a binding is initialized if it is initialized at the end of every branch that can fall through;
* an `if` without `else` adds nothing;
* a `while` body adds nothing to the code after the loop, because it may run zero times.

A struct binding is initialized only as a whole. Condition values are never used to prune paths: `if true` is analyzed like any other condition.

## Control flow and returns

A condition must be `bool`. `while` evaluates its condition before every iteration. `return e` ends the current function with `e`. The final expression of a function body is equivalent to `return`. In a function that returns a value every path must end in one of the two: control that reaches the closing brace is rejected. A `while` is assumed able to exit, even `while true`, so such a function needs a result after it. A statement or expression that no path can reach is rejected.

## Functions that return nothing

A function without a result type returns nothing when no path of it returns a value: control reaches the closing brace, or `return` stands without an expression directly before a `}`. If any path returns a value every path must. The first path in the source decides: a later path without a value is E104 in a function that returns one, and a later value is E208 in a function that returns nothing. `main` always returns `u64`.

A call of such a function is a statement and only that: it has no value, so it cannot be bound, passed, compared or returned (E208). A call that has a result is never a statement, so no result is dropped unnoticed. `inspect` prints the result type as `()`, which the source cannot write.

## Arguments and calls

Arguments are evaluated left to right before the callee starts with fresh parameters and locals. A callee cannot read or change caller bindings. It can change the elements of storage lent to it exclusively, and only until it returns. An owner given to it, a buffer or a struct that has some, is its own from then on. Ranges of one storage may be lent to one call where they are [shown to be disjoint](memory.md#disjoint-ranges). The proof takes place at check time and changes neither the order nor the value of any argument.

## Termination and interpreter budget

Programs may fail to terminate. That is defined behavior and native code preserves it. The reference interpreter is bounded: it spends at most 10,000,000 units, one per EryIR instruction or terminator, one more per element zeroed, copied or allocated, including those of `own(n)`, one more for each 8 bytes or part of them that a transfer on a [standard stream](streams.md) or an operation on an [argument, a file](files.md) or a [socket](network.md) offers, a path included, whether or not they move, one more for each 8 bytes or part of them that a call of [`text::put`](text.md) writes, the same for each piece that [`http::respond`](network.md) puts into its buffer, nothing for a piece that does not fit, and one more per scalar member of a struct that is constructed, read out, replaced, loaded, stored, moved, passed or returned. A buffer in a struct counts as one member there. It then reports E003 at the span that needed the next unit. E003 is a limit of the tool, not a result of the program, and native executables have no such budget. Differential comparison applies only to runs within it.

## Compatibility

`text::put` came with version 0.11.0. A module that imports `std::text` could not have used that name before. Every program that does not use `std::http` keeps its meaning, result, traps, interpreter cost, inspection and emitted C, unless it imports `std::text`. Then, even if it never calls `text::put`, inspection has another digest and the added symbol, emitted C has the helper `ery_put` and the function itself, the numbers in the generated names after it are higher, those of the root function included, and machine code has the function too. Machine code no longer has a call of a function that takes no arguments and consists of a single instruction, which gives a constant. A function that does more keeps its calls, even if its result is always the same. `http::respond` costs less in the interpreter and writes no body for 204 and 304.

`import std::net` and `std::http` came with version 0.10.0. They were E234 before. Every program accepted before keeps its meaning, result, traps, interpreter cost, module numbers, inspection, emitted C and machine code.

`import std::args`, `std::fs` and `std::text` came with version 0.9.1. They were E234 before. Every program accepted before keeps its meaning, result, traps, interpreter cost, module numbers, inspection, emitted C and machine code.

`import std::io` came with version 0.9.0. Every program accepted before it keeps its meaning, result, traps, interpreter cost and emitted C. After `import std` a `::` was an error before. No name became reserved, and a module of the program may still be called `std`.

Numbers that take their type from their use, byte literals and storage lent by its name came with version 0.7.1. Every program accepted before it keeps its types, result, traps, interpreter cost and emitted C, because it is read as before and no second reading follows. The additions only accept sources that were rejected, with E208 for a number, E213 for a name of storage and E101 for the quote of a byte literal. A source that is still rejected may report another place or another code, since the second reading goes on where the first one stopped. No name became reserved.

Modules, `pub` and `generic` came with the Native Generic and Module Core. Every program of one file accepted before it keeps its meaning, result, traps, interpreter cost and emitted C. No name became reserved. The limits on atoms, instructions, blocks, slots and field values became limits of each function where they were limits of the file, and the bound on expanded calls rose from 100,000 to 4,194,304, so some sources rejected with E002 or E301 are now valid. A rejected source that writes `::` after a name that is neither a type nor an imported module now reports E234.

Every program accepted by an earlier version keeps its meaning, result, traps, interpreter cost and emitted C. Structs that own buffers and loans of disjoint ranges only accept sources that were rejected before, with E202 for the field and E223 for the loan. The same holds for functions that return nothing, statement calls and owned buffers, some of which now report a later error than the missing result. `own` and `move` are not reserved: a function of that name hides the builtin, and bindings and types may use them. Header types became optional, so a source that lacks one may be valid, or be rejected at a later point or with a different code than before. The other changes came with the Type & Data Core. No name became reserved. `& | ^ ~ . << >> ::` are new tokens and suffixed, hexadecimal and binary numbers are new literals, so some previously rejected sources are now valid and some are rejected with a different code or at a later byte. The message of E202 changed. A number written directly before a name is the one place where the new literals could change an accepted program, and the [number rule](grammar.md#numbers) keeps the earlier reading there.

**Provisional.** Transparent aliases expand to their referent. Recoverable errors travel as tagged results with explicit early propagation and cleanup. Traps end execution with no resumable continuation. Require decreases evidence for totality claims. No concurrency until a memory model, transfer rules and synchronization effects exist. Floating point, unwinding and cross-thread destruction remain open.
