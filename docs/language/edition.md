# The 2026 edition

Erydan has two spellings of one language. **Classic** is the one with `fn`, braces and `let`. **The 2026 edition** has `def` and `end`, assignment without a keyword, text and interpolation. Both are read by the same parser, have the same types, owners and traps, and end in the same validated EryIR. A program can hold modules of both.

```erydan
def add(a, b)
    a + b
end

values = [10, 20, 30]
total = 0

for value in values
    total = add(total, value)
end

print("Total: {total}")
```

## Which edition a file has

| Where | Decides |
| --- | --- |
| a project | `edition` in [ery.toml](../projects.md#erytoml), and `classic` under `[editions]` for modules of the other one |
| a file by itself | `--edition 2026` or `--edition classic`, and without them how the file begins |

A file is Classic if it is empty or begins with `import`, `fn`, `generic`, a `pub` before one of these, or a `struct` or `enum` with a brace. Anything else is of the 2026 edition. The commands for tools, those with `--json` or `--backend`, take a file as Classic unless `--edition 2026` or `--edition auto` is given, so what they answered before is unchanged. `ery run FILE` also needs `--edition classic` for a Classic file. No word of the new edition is reserved in Classic.

## Grammar

What is not named here is as in the [core grammar](grammar.md). NL is the end of a line. Inside of parentheses and brackets, after an operator or a comma and before a line that begins with `.`, a line goes on and there is no NL. A comment runs from `#` to the end of its line.

```ebnf
file      = { use }, { item | statement }, EOF ;
use       = "use", [ "std", "." ], id, NL ;
item      = [ "pub" ], ( function | struct | enum ) | constant | test ;
function  = "def", id, "(", [ param, { ",", param } ], ")", [ "->", ( type | owned ) ], NL, body, "end" ;
param     = id, [ ":", ( type | [ "mut" ], sequence | owned ) ] ;
struct    = "struct", id, NL, { id, ":", ( type | owned | "Text" ), NL }, "end" ;
enum      = "enum", id, [ ":", unsigned ], NL, { id, [ "=", number ], NL }, "end" ;
constant  = "const", id, "=", expr, NL ;
test      = "test", text, NL, body, "end" ;
sequence  = "Text" | "Bytes" | type, "[", "]" ;
owned     = "own", sequence ;
type      = [ id, "." ], id ;
body      = { statement }, [ expr ] ;
statement = [ "const" ], id, [ ":", type ], "=", value, NL
          | id, ":", type, NL
          | place, ( "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^=" | "<<=" | ">>=" ), expr, NL
          | "if", expr, NL, body, { "else", "if", expr, NL, body }, [ "else", NL, body ], "end"
          | "while", expr, NL, body, "end"
          | "for", id, "in", ( expr, "..", expr | expr ), NL, body, "end"
          | "region", NL, body, "end"
          | "return", [ expr ], NL
          | "assert", expr, NL
          | call, NL ;
value     = "try", call, [ "else", expr ] | expr ;
place     = id, { ".", id | "[", expr, "]" } ;
```

Operators are those of Classic, with `and`, `or` and `not` for `&&`, `||` and `!`. `not` binds weaker than a comparison, so `not a == b` is the opposite of `a == b`.

## Names

* **`x = value`** binds a name the first time and replaces its value after that. The type never changes (E208). A name bound inside of a block ends with it.
* **`const x = value`** binds it for good (E209). Outside of functions, a constant is a number or Bool and belongs to its module. Another module gets it by a function.
* **`x: Byte = 5`** states a type. `x: Byte` alone leaves the value open, and a use before every path has set it is E210.
* **`x += 1`** reads its place once. The subscripts in it are evaluated once, before the value.
* **Parameters** keep the value they came with. `mut Bytes` lets a function change the elements that it was lent.
* **A value that nobody uses** is E241. `_ = value` drops it on purpose.

## Values

| Name | Is |
| --- | --- |
| `Int`, `UInt`, `Byte` | `i64`, `u64`, `u8`. The exact names, `i8` to `u64`, are there too |
| `Bool` | `true` or `false` |
| `Bytes` | a sequence of `Byte`, whatever they are |
| `Text` | a sequence of `Byte` that is always valid UTF-8 |

A literal has the type that its use gives it, and `UInt` if none does, or `Int` if it is negative. One that does not fit is E203 when the program is checked. There is no silent conversion: `Byte(x)` converts and stops the program with E407 if the value does not fit. Arithmetic is checked in every type.

`[1, 2, 3]` is an array, `bytes[137, 80, 78, 71]` one of `Byte`. `own(Byte, n)` makes a buffer with an owner. A function that is lent a sequence takes the name of an array or buffer, with no `[..]` behind it. `a[1..3]`, `a[..n]` and `a[n..]` are parts.

## Results

The last expression of a function is its result. In an `if` with an `else`, it is the last one of the branch that ran. `return` ends a function before that. Types of parameters and results may be left out where a use decides them. A `pub` function that nothing in its program calls has to state them.

## Loops

`for x in items` takes every element of a sequence. `for i in a..b` counts from `a` to the number before `b`. Both bounds are evaluated once, and a range whose end is not after its start is empty. While a loop goes over a sequence, the sequence can be neither changed through its owner nor given away.

## Text

```erydan
def greeting(name: Text)
    "Hello, {name}!"
end

def main()
    name = "José"
    line = greeting(name)
    print(line)
    print("{name.len} bytes, {name.count()} characters")
    if line.starts_with("Hello") and not line.contains("x")
        print("{line.find(",").index}")
    end
end
```

* **A literal** stands on one line. Escapes are `\n \t \r \0 \\ \" \{ \} \x41` with a value under 80, and `\u{e9}`.
* **`{expression}`** inserts a number, a Bool or text. Pieces are evaluated from left to right. Anything else is E243.
* **Text with a hole in it is a new buffer** with one owner, made once in its final size, and released at a fixed place like [every owner](memory.md#owned-buffers). Its size counts against the memory budget of the program (E405). A literal without holes takes no memory at run time. There is no garbage collector.
* **`move(text)`** gives an owner away and `copy(text)` makes a second one. A name whose text was given away cannot be used (E226).
* **`Text(bytes)`** checks that bytes are UTF-8, stops the program with E407 if not, and copies them. `text.bytes()` lends the bytes of a text. A `Text` can be lent wherever `Bytes` are wanted and never the other way (E242), and its bytes cannot be stored to.

| On text and bytes | Gives |
| --- | --- |
| `s.len` | the number of bytes |
| `s.count()` | the number of Unicode characters of a text. Only for `Text` |
| `s.count('a')` | how often a byte is there |
| `s.contains(x)`, `s.find(x)` | whether and where a byte or a sequence is. `find` has the fields `ok` and `index` |
| `s.starts_with(t)`, `s.ends_with(t)`, `s.is_empty()` | a Bool |
| `s == t`, `s != t` | whether all bytes are the same. Only for `Text` |

These use the [operations on many bytes](text.md) and not a loop of their own. Characters are code points, so what a reader takes for one letter can be more than one.

`print(text)` writes a line to standard output and `print_error(text)` to standard error.

## Structs

```erydan
struct Point
    x: Int
    y: Int
end

struct User
    name: Text
    age: Byte
end

def norm(p: Point)
    p.x * p.x + p.y * p.y
end

def main()
    p = Point(x: 3, y: -4)
    p.x += 1
    user = User(name: "Ada", age: 36)
    print("{user.name}: {p.norm()}")
end
```

A value is made with the names of its fields, all of them. `p.norm()` is `norm(p)` when `p` has no such field. A field of the type `Text` owns its text, so a struct with one is [an owner](memory.md#structs-that-own-buffers): it is moved and not copied. Arguments of a function may have names too, `area(height: 2, width: 3)`. They are evaluated in the order in which they are written.

A variant of an enum without a number has one more than the variant before, starting at 0. An enum without a type is held in a `Byte`.

## Results that may fail

A function that can fail returns a struct with `ok: Bool`, or with a `status` whose variant `Ok` means success, as the modules of the library do.

```erydan
struct Digit
    ok: Bool
    value: UInt
end

def digit(c: Byte) -> Digit
    if c < '0' or c > '9'
        return Digit(ok: false, value: 0)
    end
    Digit(ok: true, value: UInt(c - '0'))
end

def pair(text: Text) -> Digit
    if text.len != 2
        return Digit(ok: false, value: 0)
    end
    tens = try digit(text[0])
    ones = try digit(text[1])
    Digit(ok: true, value: tens * 10 + ones)
end

def main()
    number = try pair("42") else 0
    print("{number}")
end
```

`x = try call()` takes the `value` of a success and returns the whole result of a failure from the function around it, which must have the same type. `x = try call() else other` goes on with another value, which is evaluated only then. `try` stands before the whole value of a statement (E244).

## Modules

`use names` reads `names.ery` beside the entry, and `names.function()` calls it. Only what is `pub` can be reached. `io`, `args`, `fs`, `text`, `net`, `http`, `json`, `netx` and `web` are modules of the [library](../../README.md#standard-library) and not files. `use web` is the one for [whole applications](web.md). `use std.web` names the smaller module under it, which Classic knows as `std::web`.

## Scripts

Statements outside of functions are the program. They run from top to bottom as a function `main` that is made of them, so a file has either such statements or a `main` of its own (E207), and only the entry can have them. Functions do not see the names that a script binds.

## From Classic to 2026

Nothing has to be changed. A Classic file stays one until somebody rewrites it, and `ery fmt` never does. To move a project over, list its modules under `classic` and take them off one by one.

| Classic | 2026 |
| --- | --- |
| `fn f(a: u64) -> u64 { a }` | `def f(a: UInt) -> UInt`, `a`, `end` |
| `generic fn id(a) { a }` | no form. Keep it in a Classic module, which can be called from both |
| `let x = 1`, `let mut x = 1` | `const x = 1`, `x = 1` |
| `import m`, `m::f()`, `import std::json` | `use m`, `m.f()`, `use json` |
| `b"abc"`, `b[..]` | `"abc"`, `b` |
| `cast(u8, x)`, `Color::Red` | `Byte(x)`, `Color.Red` |
| `P { x: 1 }` | `P(x: 1)` |
| `// note` | `# note` |
| `a && !b` | `a and not b` |

`ery check` shows what is left after a file was changed.
