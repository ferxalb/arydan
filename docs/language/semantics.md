# Value and execution rules

**Implemented.** Two primitive types, plus `u64` element storage and read-only slices of it, specified in [memory](memory.md). `u64` holds 0 through 18446744073709551615, independent of pointer size. `bool` holds `true` or `false`. No conversion, implicit or explicit, exists between them. Decimal literals must fit `u64` at check time. Check and inspect never evaluate.

## Operators

| Operators | Operands | Result | Trap |
| --- | --- | --- | --- |
| `+` | u64, u64 | u64 | E401 if the sum exceeds the maximum |
| `-` | u64, u64 | u64 | E401 if the left is less than the right |
| `*` | u64, u64 | u64 | E401 if the product exceeds the maximum |
| `/` | u64, u64 | u64, truncated | E402 if the right is zero |
| `%` | u64, u64 | u64 | E402 if the right is zero |
| `==` `!=` `<` `<=` `>` `>=` | u64, u64 | bool | none |
| `!` | bool | bool | none |
| `&&` `\|\|` | bool, bool | bool | none |

Equality is defined on integers only. Operators of one precedence level associate to the left.

## Evaluation order and traps

Operands and call arguments are evaluated left to right, completely, before the operation is applied. This includes indexes and slice bounds. An element store evaluates the index, then the value, then checks the bound. `a && b` evaluates `a`, and evaluates `b` only if `a` is true. `a || b` evaluates `b` only if `a` is false. A part that is not evaluated cannot trap. Every binding initializer runs in textual order even when unused.

The first trap ends execution. It reports its code and the half-open byte span of the operator. No later work runs, including in callers. The observable behavior of a program is one `u64` result, one trap or non-termination.

## Bindings and scope

`let` introduces an immutable binding, visible after its initializer. `let mut` introduces a mutable one. Only `let mut` bindings may be assigned. Parameters are immutable. Each `{ }` block opens a lexical scope. A name is visible to the end of its block. No name may be declared while another binding of that name is visible (no shadowing). Sibling blocks may reuse a name. Values are copied.

## Inference

A parameter type, a result type and the type of an initialized `let` may be left out. Their types are decided at check time and are the same as if they had been written: same width, same traps, same execution. Nothing about them remains at run time. `main` without a result type returns `u64`.

Each missing parameter or result type starts as the set of types it could have: `u64`, `bool` or, for a parameter only, a slice `u64[]`. Every use narrows the set:

* an operator, condition, index, length, initializer, assignment or annotation requires its operand type;
* `x[..]`, `x[i]`, `len(x)` and `x[i] = v` require a slice;
* a `let mut` initializer and a result cannot be a slice;
* a call makes each argument and its parameter, and the call and the callee's result, one type.

A function has one signature in the whole file, shared by all its calls. `fn id(x) { x }` may serve `u64` or `bool`, not both. Uses are taken in source order and may come after the function, so a caller can decide the type of an earlier function. The first use that leaves no candidate is rejected with E208 at that use. When the file ends, a position with more than one candidate is rejected with E219 at its parameter name, or at the function name for a result. There is no default type, so a function that is never called needs annotations or uses that decide its types.

An inferred slice parameter also has an inferred access: exclusive if the function stores through it or passes it to an exclusive parameter, otherwise shared. See [memory](memory.md#exclusive-loans). `erydan inspect FILE --json --schema 2` prints every signature as decided.

## Definite initialization

`let mut x: T` declares without a value. Every read must be preceded by an assignment on every path, decided from program structure alone:

* after `if`/`else`, a binding is initialized if it is initialized at the end of every branch that can fall through;
* an `if` without `else` adds nothing;
* a `while` body adds nothing to the code after the loop, because it may run zero times.

Condition values are never used to prune paths: `if true` is analyzed like any other condition.

## Control flow and returns

A condition must be `bool`. `while` evaluates its condition before every iteration. `return e` ends the current function with `e`. The final expression of a function body is equivalent to `return`. Every path must end in one of the two: control that reaches the closing brace is rejected. A `while` is assumed able to exit, even `while true`, so a result is required after it. A statement or expression that no path can reach is rejected.

## Arguments and calls

Arguments are evaluated left to right before the callee starts with fresh parameters and locals. A callee cannot read or change caller bindings. It can change the elements of storage lent to it exclusively, and only until it returns.

## Termination and interpreter budget

Programs may fail to terminate. That is defined behavior and native code preserves it. The reference interpreter is bounded: it spends at most 10,000,000 units, one per EryIR instruction or terminator and one more per element zeroed, copied or allocated, then reports E003 at the span that needed the next unit. E003 is a limit of the tool, not a result of the program, and native executables have no such budget. Differential comparison applies only to runs within it.

## Compatibility

Every program accepted by 0.2 keeps its meaning, its diagnostics at run time and its emitted C. Some sources that 0.2 rejected are now valid, and a source with a missing annotation may be rejected at a later point or with a different code than before.

Every accepted Foundation 1 program keeps its meaning, with one exception: `mut`, `if`, `else`, `while`, `return`, `true` and `false` are now reserved and can no longer be names. Some previously rejected sources, such as ones using `*`, are now valid.

**Provisional.** New named types have declaration identity. Transparent aliases expand to their referent. No implicit width changes. Signed minimum divided by minus one (including remainder), invalid conversions and shift counts outside [0,width) trap. Signed division truncates toward zero. Left shifts check representability. Right shifts sign-extend signed inputs. Wrapping requires explicit operations. No host undefined behavior or masked shift counts.

Further element types would give a fixed array its element type and length as identity. No observation of padding or uninitialized storage.

Recoverable errors travel as tagged results with explicit early propagation and cleanup. Traps end execution with no resumable continuation. Require decreases evidence for totality claims. No concurrency until a memory model, transfer rules and synchronization effects exist. Floating point, layout, unwinding and cross-thread destruction remain open.
