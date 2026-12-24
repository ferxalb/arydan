# Memory

**Implemented.** Elements are integers or `bool`. Storage is allocated only by the forms below. There are no pointers, references to scalars, garbage collection, reference counts or implicit allocation.

## Storage

| Kind | Made by | Length | Lives until |
| --- | --- | --- | --- |
| fixed array | `[a, b]`, `array(n)`, `array(T, n)`, `copy(x)`, `b"..."` | known at check time | the end of its block |
| buffer | `alloc(n)`, `alloc(T, n)` | computed at run time | its region exits |
| owned buffer | `own(n)`, `own(T, n)` | computed at run time | its owner is released, see [owned buffers](#owned-buffers) |
| slice | `x[low..high]`, `x` when `x` is a slice | computed at run time | the end of its block, and never longer than `x` |

The element type is `T` in `array(T, n)`, `alloc(T, n)` and `own(T, n)`, `u64` in `array(n)`, `alloc(n)` and `own(n)`, and the type of the first element in a literal, whose other elements must match it. `[]` holds `u64`. Every new array or buffer is zeroed, which is `false` for `bool`, then an array literal stores its elements in written order. Uninitialized elements therefore cannot be read. Each execution of a declaration yields fresh contents, so a declaration in a loop starts from zero again.

`copy(x)` makes an independent fixed array with the elements of the fixed array `x`. Buffers are not copied by the language. Write a loop into a second buffer.

### Byte literals

`let x = b"GET "` declares a fixed array that is the same in every respect as `let x = [71u8, 69u8, 84u8, 32u8]`: its elements count against the same [limits](grammar.md#limits), it lives until the end of its block and it can be read, sliced, measured, copied and lent for reading. It cannot be `let mut` (E240 at the name). `copy(x)` makes an array that can.

As an argument for a `u8[]` parameter, as in `starts_with(x, b"GET ")`, the literal makes such an array in place, in the order of the arguments, and lends all of it for reading. No name holds it and no value can, so nothing can reach it after the call. Lending it exclusively is E225. Each evaluation makes it again and counts as such in the interpreter's budget. It takes room in the frame of the function for as long as that runs and no allocation.

Anywhere else, as in `len(b"a")`, `b"a"[0]`, a result, a field or an assignment, a literal is refused, most often with E213.

Structs and enums cannot be elements. A struct field can hold an owned buffer and no other storage, see [structs that own buffers](#structs-that-own-buffers).

## Ownership

The binding that declares an array or buffer is its only owner and its only identity. An owner may be indexed, sliced, measured with `len` and copied if it is a fixed array. It cannot be used as a value: no second binding, assignment or result, and no argument (E213) except to [lend all of it](#lending-all-of-a-storage). The owner of an array or region buffer never changes. That of an [owned buffer](#owned-buffers) does, by `move`. No storage type can be written in a `let` annotation, and only `own T[]` in a result or field type. A struct that owns buffers is named like any other struct.

Element stores require `let mut` (E209). `let` storage is read-only.

## Slices

A named slice is a read-only window. It is bound only by an immutable `let` (E214), passed only to a slice parameter of its element type and never returned or assigned. Stores through it are rejected (E215). A function that receives a slice cannot keep it, because nothing it can write or return holds one.

While a named slice of some storage is in scope, stores to that storage are rejected (E216), whether or not the slice is used again and whether or not the ranges overlap. The freeze ends with the block that declares the slice. A slice made only for one expression or call, such as `sum(a[..])`, freezes nothing. Any number of slices may coexist, including two views of the same storage passed to one call.

## Lending all of a storage

An argument that is only a name, or only a path to a buffer such as `p.body`, stands for `x[..]` where the parameter is a slice or may still become one: `T[]`, `mut T[]`, or a parameter without a type. It is the same slice with the same rules, checks, cost and code. Whether it is lent shared or exclusively follows from the callee, as for `x[..]`.

```
fn fill(to: mut u8[], value: u8) {
    let mut i = 0
    while i < len(to) { to[i] = value  i = i + 1 }
}
fn main() {
    let mut a = array(u8, 4)
    fill(a, 7)
    cast(u64, a[3])
}
```

* It never moves. For a parameter that takes ownership the name stays E213, and `move(x)` is the only way to hand a buffer on.
* It never copies and allocates nothing.
* Only the whole argument counts. In `f((x))`, `f(x + 1)` or `let y = x` the name is E213 as before. An owning struct is never lent as a whole.
* A part is always written out: `x[..n]`, `x[a..b]`.

For a parameter without a type the call is evidence like `x[..]`: it makes the parameter a slice.

## Exclusive loans

A parameter declared `x: mut T[]`, or one without a type whose function writes through it, borrows its elements exclusively. The element type of the storage and of the parameter must be the same. The function may store to `x[i]`, read it, slice it and lend it on. The storage itself stays with its owner.

```
fn fill(xs, value) {
    let mut i = 0
    while i < len(xs) { xs[i] = value  i = i + 1 }
    i
}
fn main() {
    let mut a = [1, 2, 3]
    let n = fill(a[1..], 7)
    a[0] + a[2] + n
}
```

The caller lends with the slice it already writes for a shared parameter, `a[..]`, `a` for all of it or `a[low..high]`, or by naming its own exclusive parameter. The loan starts when the callee starts and ends when it returns. It is not a value: no binding, slot, element or result can hold one, so it cannot escape. No element is copied and nothing is allocated.

* **Writable.** The storage must be a `let mut` owner or an exclusive parameter (E225). An immutable owner, a named slice and a `T[]` parameter cannot be lent exclusively.
* **Exclusive.** During the call nothing else may reach the same elements (E223). No other argument of the call may, shared or exclusive, unless both are [disjoint ranges](#disjoint-ranges). No slice already evaluated as an argument of an enclosing call, as in `f(a[..], fill(a[..], 1))`, and no named slice in scope may reach the same storage at all.

An argument evaluated after the slice may still read the storage, as in `fill(a[..], a[0])`, because the loan has not started. Inside the callee an exclusive parameter follows the rules for an owner: a named slice of it blocks stores (E216).

A function called only for its writes needs no result: `fn clear(b) { b[0] = 0 }` returns nothing and `clear(a[..])` is a [statement](semantics.md#functions-that-return-nothing).

### Disjoint ranges

One call may be lent several ranges of the same storage if their bounds show that they cannot overlap:

```
fn swap(a, b) { let t = a[0]  a[0] = b[0]  b[0] = t }
fn main() {
    let mut a = [1, 2, 3, 4]
    let k = len(a) / 2
    swap(a[..k], a[k..])
    a[0] * 10 + a[2]
}
```

The ranges are slices written as arguments, `x[low..high]`, of one name or one buffer of a struct. One ends before the other begins if the low bound of the second is at least the high bound of the first for every value the variables could have. The compiler compares the bounds as sums:

* `+` and `-` are taken apart. They trap instead of wrapping, so the comparison is exact.
* A number up to 4,294,967,295 counts as itself, and an omitted low bound is 0.
* The same variable counts as the same value in both bounds. A `let mut` variable does so only while no assignment and no `if`, `while`, `&&` or `||` lies between the two reads. Give the value a name with `let` to use it further apart.
* Anything else, such as a product, a quotient, a call, `len(x)`, a field or an element, is an unknown number of its own each time it is written. It is never negative, so `a[..n]` and `a[n + f(x)..]` are disjoint. Name it to use it in both bounds.

What must remain is a sum in which nothing is subtracted. So `a[..n]` is disjoint from `a[n..]`, `a[n + 1..m]` and `a[n + n..]`, and `a[..n - 1]` from `a[n..]`, but not `a[..n]` from `a[1..]`, whatever `n` is. The order may also follow through a third range of the same call: with `a[..i]`, `a[i..j]` and `a[j..]` the first and last are disjoint. A bound may have at most 16 parts.

Nothing about the ranges is checked at run time beyond what every slice checks, no hidden test decides whether a call is valid, and the arguments are evaluated in the order written. A pair that is not shown to be disjoint is E223 at the first argument lent exclusively. A slice of a named slice, a whole parameter passed by its name and an argument of an enclosing call have no range to compare and stay rejected.

## Owned buffers

`own(n)` and `own(T, n)` allocate a zeroed buffer that belongs to no region. It has one owner at any time and can be handed on, so a function can build storage for its caller:

```
fn squares(n) {
    let mut b = own(n)
    let mut i = 0
    while i < n { b[i] = i * i  i = i + 1 }
    move(b)
}
fn total(b) {
    let mut t = 0
    let mut i = 0
    while i < len(b) { t = t + b[i]  i = i + 1 }
    t
}
fn main() {
    let a = squares(10)
    total(a[..])
}
```

An owned buffer is made by `own`, by a call to a function that returns one or by `move(x)`. Wherever it is made it must have a receiver: a `let` or `let mut` binding, an assignment to a `let mut` owner, an argument for a parameter that takes ownership, a field of a struct, or the result of the function. Anywhere else it is E208.

While a binding owns its buffer it is used like every other storage: indexed, stored to if it is `let mut`, sliced, measured and lent. Its bare name is still no value (E213), so nothing is copied or handed on silently.

### Moves

`move(x)` hands the whole buffer of `x` to its receiver. No element is copied and nothing is allocated. Afterwards `x` owns nothing and any use of it is E226, until a `let mut` owner is assigned again. A part of a buffer cannot be moved.

## Structs that own buffers

A field declared `own T[]` holds an owned buffer. A struct with such a field, or with a field that is such a struct, is an **owner** as a whole:

```
struct Packet { kind: u8, body: own u8[] }
fn packet(kind, size) {
    let mut p = Packet { kind: kind, body: own(u8, size) }
    p.body[0] = kind
    move(p)
}
fn grown(p: Packet, size) {
    let mut q = move(p)
    let mut k = 0
    let mut body = own(u8, size)
    while k < len(q.body) { body[k] = q.body[k]  k = k + 1 }
    q.body = move(body)
    move(q)
}
fn main() {
    let p = grown(packet(7u8, 3), 5)
    len(p.body) * 10 + cast(u64, p.body[0])
}
```

Structs without such a field stay values that are copied. Two owning structs are the same type only if they are the same declaration.

### Making one

A construction names every field, so an owner is always complete. The fields are evaluated in the order written. A field `own T[]` takes `own(T, n)`, `move(x)` or a call that returns such a buffer. A field that is an owning struct takes a construction, `move(x)` or a call. The bare name of an owner is E213, as everywhere. `let mut p: Packet` without a value is E221, because no path could release it.

If a later field traps, the buffers already made are released.

### Moving

`move(p)` hands on the whole struct with every buffer in it, under the rules for [moves](#moves) of a buffer: for a binding, an assignment, an argument, a field or a result. Numbers and addresses are copied. No element is and nothing is allocated. Afterwards every use of `p` or of a part of it is E226.

**A part of an owner cannot be moved.** `move(p.body)` is E229. There is therefore no owner with a hole in it, neither in the source nor at run time. To take a buffer out, move the struct into the function that needs it, or read what is needed through a slice.

A parameter `p: Packet` takes ownership. So does a parameter without a type whose uses decide that it is an owning struct, even if the body only reads `p.kind`. A caller passes `move(p)`. A struct is never lent as a whole: lend its buffers. Within the function the parameter may be read, its buffers stored to and lent, but none of its fields assigned (E209). `let mut q = move(p)` makes it changeable.

### Using the parts

| Form | Meaning |
| --- | --- |
| `p.kind` | a copy of a field that owns nothing, a struct included |
| `p.kind = e` | replaces such a field of a `let mut` binding |
| `p.body[i]`, `p.body[i] = e`, `len(p.body)`, `p.body[a..b]` | as for a buffer. A store needs `let mut` or a parameter |
| `f(p.body[..])` | lends the buffer for the call, shared or exclusively |
| `p.body = own(u8, 4)` | replaces a buffer or an owning struct |
| `f(p.body)` | the same as `f(p.body[..])` if the parameter is a slice |
| `p.body` anywhere else | E213, whether the field is a buffer or an owning struct |

Fields may be nested, as in `q.inner.body[0]`. A field can be read only from a name: `f().kind` would lose the rest of the struct and is E208.

**Every buffer of a struct is storage of its own.** Lending `p.left[..]` and `p.right[..]` exclusively to one call is accepted. A named slice of `p.left` blocks stores to `p.left`, and moving or replacing it, but neither for `p.right` nor for `p.kind`. It does block moving or replacing `p`.

### Replacing a field

`p.body = value` evaluates `value`, then releases the old buffer, or every buffer of an old struct, and then installs the new one. The other fields are untouched. The old buffer counts against the budget until the new one exists, and if `value` traps `p` still has it. Replacing a buffer that a named slice covers is E228. The value may not move `p` itself: `p.body = f(move(p))` is E226.

### Release

A struct is released wherever its buffer would be: at the end of its block, at `return`, at an assignment to the whole, at a join and in a function that took it and keeps it. The fields go in the reverse order of their declaration, and a nested struct releases its own before the field declared before it goes. The order of construction does not matter. Several owners go last declared first, each of them whole. No other code runs at a release, it cannot trap and it takes at most 16 steps for each struct.

### Cost

An owning struct takes no allocation of its own. Each of its buffers counts against the budget like any other: its elements and one allocation. A construction, a move and a replacement copy the scalars, addresses and lengths concerned, at most 256 bytes.

Only a binding that has an owner of its own can be moved. Fixed arrays, region buffers and slices cannot (E227), so region storage never leaves its region. A buffer cannot be moved while a named slice of it is in scope, or after a slice of it was evaluated as an argument of a call that has not started (E228).

Whether `x` owns its buffer is known at check time at every point. After an `if`, an owner still holds its buffer only if every branch that falls through kept it. A `while` body leaves every owner declared before the loop as it found it: one that is moved in the body must be assigned again before the body ends, or the move is E226, and one that owned nothing and is assigned in the body is released when the body ends. As with initialization, conditions are never used to prune paths.

### Taking and giving

A parameter takes ownership when it is declared `x: own T[]`, or when it has no type and the body moves it. The caller passes an owned buffer, which is `move(a)`, `own(n)` or a call. Inside the function the parameter is an owner that may be stored to and lent. It cannot be assigned. A function that takes a buffer only to end its life needs the declared form, because nothing in its body says so:

```
fn finish(b: own u8[]) { }
```

A function returns an owned buffer when its result is declared `-> own T[]` or, without a result type, when it returns one. Its caller owns it from then on. Every path must return one.

### Assignment

`x = value` on a `let mut` owner evaluates `value` first. Then the buffer that `x` still holds, if any, is released, and `x` owns the new one. The old one therefore counts against the budget while the new one is made, and `x = grow(move(x))` works. The element type of a binding never changes, but its length may. Replacing a buffer that a named slice of `x` covers is E228.

### Release

A buffer is released exactly once, at a place that is fixed at check time:

* at the end of the block that declares its owner, if the owner still holds it;
* at `return`, after the result has been evaluated, for every owner in scope;
* at an assignment that replaces it;
* at the end of a branch, if another branch that meets it has moved the same owner;
* when a function that took it ends without handing it on.

Owners of one block are released in reverse order of declaration. A `return` releases all owners of the function, last declared first, before it closes its regions. Release is not observable except through the budget. A trap releases everything and ends the program.

A binding owns its buffer and nothing else does. There is no reference count, no collector and no flag that records at run time whether a buffer was moved.

## Regions

`region { ... }` owns the buffers allocated directly inside it, including those allocated by its nested `if` and `while` blocks. `alloc` always uses the innermost enclosing region of the same function and is rejected outside one (E217). There are no region names or handles, so nothing can allocate into an outer region, move a region buffer or pass a region to a callee.

Leaving the block releases every buffer of the region. `return` inside regions evaluates its result, releases the open regions from the inside out, then returns. Regions therefore always close in reverse order of opening. A trap ends the program.

A buffer's name is visible only inside the block that declares it, which lies inside its region, and slices are bound after their storage in the same or an inner block. So no name can reach released storage.

Allocations made by a loop inside one region accumulate until the region exits. Put a `region` inside the loop to release them each iteration.

## Access checks

| Operation | Requirement | Trap and span |
| --- | --- | --- |
| `x[i]`, `x[i] = v` | `i < len(x)` | E403 at `[` |
| `x[a..b]` | `a <= b && b <= len(x)` | E404 at `..` |
| `alloc(n)`, `own(n)` | fits the budget | E405 at `alloc` or `own` |
| `alloc(n)`, `own(n)` | the host supplies memory | E406 at `alloc` or `own` |

Indexes, bounds and lengths are `u64` and count elements. An omitted low bound is 0 and an omitted high bound is the length. In `x[i]` and `x[a..b]` the operands are evaluated left to right and then checked. In `x[i] = v`, `i` is evaluated, then `v`, then the bound is checked and the store happens, so a trap in `v` is reported ahead of a bad `i`.

## Layout

| Type | Size in bytes | Alignment |
| --- | --- | --- |
| `u8` `i8` `bool` | 1 | 1 |
| `u16` `i16` | 2 | 2 |
| `u32` `i32` | 4 | 4 |
| `u64` `i64` | 8 | 8 |
| enum | that of its backing type | the same |
| `own T[]` as a field | 16 | 8 |
| struct | see below | the largest of its fields |

A struct places its fields in declaration order, each at the next multiple of its alignment, and rounds its size up to a multiple of its own alignment. `bool` is one byte holding 0 or 1. Every host computes the same numbers: they come from these rules, not from a C compiler. Emitted C asserts at compile time that its structs agree with them.

Elements of an array or buffer are packed at the size of their type.

A buffer in a struct takes 16 bytes on every host, whatever the size of an address there. A struct of at most 256 bytes therefore holds at most 16 buffers, nested ones included.

Layout is not a serialization format or an ABI. Byte order, padding contents and the representation of a value are not observable, so binary formats are decoded by reading bytes and combining them with explicit shifts.

## Budgets

A program may hold at most 1,048,576 live buffer elements and 4,096 live allocations at once, counting empty buffers. Region buffers and owned buffers share both limits. Exceeding either is E405. This limit counts elements whatever their type and is part of program meaning: the interpreter and native code enforce it identically. E406 is different. It reports that the host could not supply memory within the budget, and whether it happens depends on the host.

## Not provided

Named mutable slices, loans that outlast a call, returning arrays, slices or region buffers, moving part of a buffer or of a struct, exchanging two fields, lending a struct as a whole, owners in buffers, slices or arrays in structs, code that runs when a buffer is released, region names or handles, lifetime parameters, arrays of structs or enums, packed layouts, reinterpreting memory, raw pointers, and growing a buffer.
