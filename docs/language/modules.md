# Modules and generic functions

## Modules

A module is one file. The root is the file named to the compiler. Every other module `name` is the file `name.ery` in the root's directory. There are no subdirectories and no search path. `import std::io` names a module of the library, which is no file. There are nine, all written in Erydan: [`io`](streams.md), [`args` and `fs`](files.md), [`text`](text.md), [`net`, `http`, `netx` and `web`](network.md) and [`json`](json.md).

```erydan
import shapes

fn main() {
    let box = shapes::Box { w: 6u32, h: 7u32 }
    shapes::area(box)
}
```

```erydan
pub struct Box { w: u32, h: u32 }
pub fn area(b: Box) { cast(u64, b.w * b.h) }
```

* `import name` lines stand before every other item. Each makes `name` usable as a qualifier in that module only. Imports are not passed on.
* A function, struct or enum is private to its module unless `pub` precedes it. `main` needs no `pub` and stands in the root only.
* An item of another module is written `name::item`: in a call, a construction, a variant (`name::Enum::V`) and wherever a type is expected. There is no unqualified import.
* The signature of a `pub` function and the fields of a `pub` struct name no private type.
* Imports form no cycle. A module is read once, after everything it imports, so within a program as within a file a name is used only after its declaration.
* Two types of the same name in two modules are two types. A type reached through two import paths is one.
* Modules of the library come before every module that is a file, wherever their imports stand, in the order `io`, `args`, `fs`, `text`, `net`, `http`, `json`, `netx`, `web`. Only those that some module imports are there, so `std::io` has number 0 in EryIR, inspection and traps wherever it is used. Each counts towards the limits, once however many modules import it. In inspection its name is `std::io`. `web` imports `http`, `json` and `text`, which are then there too, and the others import nothing. A program still names what it uses in imports of its own. No error of a source is reported in one. The interpreter's budget can end in one (E003), which [diagnostic v3](../../schemas/diagnostic.v3.json) states.
* `root` cannot be imported. It names the root module in inspection.
* The types of a function without annotations are decided by its own module alone. A caller in another module never changes them.

The order of modules is fixed by the import lines: after those of the library, depth first from the root, imports in written order. It determines the module numbers in EryIR, in inspection and in native trap output. Nothing else about the files, such as their dates or the order a directory lists them, has any effect.

### Files

Only the driver reads files. A module's file must be a regular file whose directory entry is spelled exactly as the import, with no other entry that differs from it only in case, and must not be a link. No file is two modules, the root included. Anything else is E014. The root itself may be a link, and modules are then read from the directory of the path given. The check is of the files as they are read: whoever can write the directory chooses the sources.

## Generic functions

```erydan
generic fn add(a, b) { a + b }

fn main() {
    let narrow = add(2u8, 3u8)
    add(40, 2) + cast(u64, narrow)
}
```

`generic` before `fn` makes a function whose parameters without a type are decided by each call, where an ordinary function has one signature. A generic function needs at least one such parameter and is not `main`.

* Each call decides the types of its arguments for those parameters. They must be decided where the call stands, without looking further on (E232). A [number without a suffix](semantics.md#numbers-without-a-suffix) that nothing before the call has decided is `u64`, and one with a `-` is not decided. Within the body such numbers take their types for each instance apart.
* The generic and these types, with the element type of a slice or buffer, make one **instance**, an ordinary function. Calls with the same types share it, from any module. The body is read for each instance, with the parameters' types known, and everything else about it is inferred as usual. Widths, checks, ownership, moves, loans and release are those of the concrete types.
* Parameters with a written type keep it and are not part of the identity. Access, meaning shared, exclusive or moved, follows from the body as for any parameter without a type.
* A generic body sees what stands before the generic in its module. It may call an earlier ordinary function of the module only if that function's types are all decided where the generic is declared (E232).
* Only earlier names are in reach, so no instance can call itself, directly or through others.
* A generic that nothing calls is checked no further than its braces. Its errors appear with the first call that reads it, at their place in the generic.
* A generic of another module may not expose a private type of that module (E233).

There is no dispatch at run time, no boxing, no erased type and no hidden copy: an instance is indistinguishable in EryIR from a function written by hand.

## Limits

A program has at most 128 modules, 8,192 functions including instances, 1,024 generic functions and 1,024 instances, and instances nest at most 32 deep. At most 64 functions are active at once. The limits of [one file](grammar.md#limits) hold for each module, and those of one function for each function and instance. All limits are in include/erydan/ery.h.
