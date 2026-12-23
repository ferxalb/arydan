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

## Definite initialization

`let mut x: T` declares without a value. Every read must be preceded by an assignment on every path, decided from program structure alone:

* after `if`/`else`, a binding is initialized if it is initialized at the end of every branch that can fall through;
* an `if` without `else` adds nothing;
* a `while` body adds nothing to the code after the loop, because it may run zero times.

Condition values are never used to prune paths: `if true` is analyzed like any other condition.

## Control flow and returns

A condition must be `bool`. `while` evaluates its condition before every iteration. `return e` ends the current function with `e`. The final expression of a function body is equivalent to `return`. Every path must end in one of the two: control that reaches the closing brace is rejected. A `while` is assumed able to exit, even `while true`, so a result is required after it. A statement or expression that no path can reach is rejected.

## Arguments and calls

Arguments are evaluated left to right before the callee starts with fresh parameters and locals. A callee cannot read or change caller bindings.

## Termination and interpreter budget

Programs may fail to terminate. That is defined behavior and native code preserves it. The reference interpreter is bounded: it spends at most 10,000,000 units, one per EryIR instruction or terminator and one more per element zeroed, copied or allocated, then reports E003 at the span that needed the next unit. E003 is a limit of the tool, not a result of the program, and native executables have no such budget. Differential comparison applies only to runs within it.

## Compatibility with Foundation 1

Every accepted Foundation 1 program keeps its meaning, with one exception: `mut`, `if`, `else`, `while`, `return`, `true` and `false` are now reserved and can no longer be names. Some previously rejected sources, such as ones using `*`, are now valid.

**Provisional.** New named types have declaration identity. Transparent aliases expand to their referent. No implicit width changes. Signed minimum divided by minus one (including remainder), invalid conversions and shift counts outside [0,width) trap. Signed division truncates toward zero. Left shifts check representability. Right shifts sign-extend signed inputs. Wrapping requires explicit operations. No host undefined behavior or masked shift counts.

Further element types would give a fixed array its element type and length as identity. No observation of padding or uninitialized storage.

Recoverable errors travel as tagged results with explicit early propagation and cleanup. Traps end execution with no resumable continuation. Require decreases evidence for totality claims. No concurrency until a memory model, transfer rules and synchronization effects exist. Floating point, layout, unwinding and cross-thread destruction remain open.
