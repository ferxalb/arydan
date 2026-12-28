# Core grammar

This is Classic. [The 2026 edition](edition.md) has a grammar of its own for the same language.

```ebnf
file      = { import }, item, { item }, EOF ;
import    = "import", ( id | "std", "::", id ) ;
item      = [ "pub" ], ( struct | enum | [ "generic" ], function ) ;
struct    = "struct", id, "{", field, { ",", field }, [ "," ], "}" ;
field     = id, ":", ( type | owned ) ;
enum      = "enum", id, ":", unsigned, "{", variant, { ",", variant }, [ "," ], "}" ;
variant   = id, "=", number ;
function  = "fn", id, "(", [ param, { ",", param } ], ")", [ "->", ( type | owned ) ], body ;
param     = id, [ ":", ( type | [ "mut" ], primitive, "[", "]" | owned ) ] ;
owned     = "own", primitive, "[", "]" ;
type      = primitive | [ id, "::" ], id ;
primitive = integer | "bool" ;
integer   = unsigned | "i8" | "i16" | "i32" | "i64" ;
unsigned  = "u8" | "u16" | "u32" | "u64" ;
body      = "{", { statement }, [ expr | buffer ], "}" ;
block     = "{", { statement }, "}" ;
statement = let | assign | store | member | call | if | while | return | region ;
call      = [ id, "::" ], id, "(", [ arg, { ",", arg } ], ")" ;
arg       = expr | buffer | bytes ;
region    = "region", block ;
let       = "let", [ "mut" ], id, "=", ( storage | buffer )
          | "let", id, [ ":", type ], "=", expr
          | "let", "mut", id, ":", type, [ "=", expr ]
          | "let", "mut", id, "=", expr ;
storage   = "[", [ expr, { ",", expr } ], "]"
          | "array", "(", [ primitive, "," ], number, ")"
          | "copy", "(", id, ")"
          | bytes
          | "alloc", "(", [ primitive, "," ], expr, ")" ;
buffer    = "own", "(", [ primitive, "," ], expr, ")" | "move", "(", id, ")" | call | make ;
make      = [ id, "::" ], id, "{", id, ":", arg, { ",", id, ":", arg }, [ "," ], "}" ;
assign    = id, "=", ( expr | buffer ) ;
store     = place, "[", expr, "]", "=", expr ;
member    = id, ".", id, { ".", id }, "=", ( expr | buffer ) ;
place     = id, { ".", id } ;
if        = "if", expr, block, [ "else", ( if | block ) ] ;
while     = "while", expr, block ;
return    = "return", [ expr | buffer ] ;
expr      = and, { "||", and } ;
and       = compare, { "&&", compare } ;
compare   = bitor, [ ( "==" | "!=" | "<" | "<=" | ">" | ">=" ), bitor ] ;
bitor     = bitxor, { "|", bitxor } ;
bitxor    = bitand, { "^", bitand } ;
bitand    = shift, { "&", shift } ;
shift     = sum, { ( "<<" | ">>" ), sum } ;
sum       = product, { ( "+" | "-" ), product } ;
product   = unary, { ( "*" | "/" | "%" ), unary } ;
unary     = ( "!" | "~" | "-" ), unary | "-", number | postfix ;
postfix   = primary, { ".", id } ;
primary   = number | char | "true" | "false" | "(", expr, ")"
          | "len", "(", place, [ access ], ")"
          | [ id, "::" ], id, "{", [ id, ":", expr, { ",", id, ":", expr }, [ "," ] ], "}"
          | [ id, "::" ], id, "::", id
          | "cast", "(", type, ",", expr, ")"
          | ( "sizeof" | "alignof" ), "(", type, ")"
          | ( "wrapping_add" | "wrapping_sub" | "wrapping_mul" ), "(", expr, ",", expr, ")"
          | call | place, [ access ] ;
access    = "[", expr, "]"
          | "[", [ expr ], "..", [ expr ], "]" ;
number    = ( digit, { digit } | "0x", hex, { hex } | "0b", bit, { bit } ), [ integer ] ;
bytes     = 'b"', { character | escape }, '"' ;
character = " " .. "~", but neither '"' nor "\" ;
escape    = "\x", hex, hex | '\"' | "\\" | "\n" | "\r" | "\t" | "\0" ;
char      = "'", ( " " .. "~", but neither "'" nor "\" | "\x", hex, hex | "\'" | "\\" | "\n" | "\r" | "\t" | "\0" | "\"" ), "'" ;
id        = (letter | "_"), { letter | digit | "_" } ;
```

Maximal ASCII tokens in UTF-8. Reserved words: `fn let mut if else while return true false region alloc array len copy`. Space, tab, LF, CR and form feed separate tokens. No comments or semicolons. Line breaks have no special meaning.

## Words that are not reserved

* `struct`, `enum`, `pub` and `generic` mean something only where an item may start, and `import` only at the head of a file.
* `std` means the library only after `import` and before `::`. `import std` alone names the module of the file `std.ery`.
* The primitive type names are types only where a type is expected. In `array(T, n)`, `alloc(T, n)` and `own(T, n)` a type name is an element type only when a comma follows it.
* `cast`, `sizeof`, `alignof`, `own`, `move` and the `wrapping_` names are builtins only when no earlier function has that name.
* In a parameter, result or field type `own` is part of the type only when another word follows it. A type may still be named `own`.
* A declared type name cannot also name a function, parameter or binding.

## Numbers

Leading zeros are decimal. `0x` and `0b` select hexadecimal and binary, followed by at least one digit of that base. A suffix names the type and must end the token: `255u8`. Without a suffix a number takes its type from [how it is used](semantics.md#numbers-without-a-suffix). A `0x` or `0b` number followed by a letter or digit that is no part of it is E218. A decimal number followed by a letter that starts no suffix ends before the letter.

A decimal number followed at once by a name in use ends before that name. This applies when the whole word after the leading digits (`u8` in `1u8`, `x10` in `0x10`) is a binding in scope, the binding whose `let` is being read, or an earlier function. So `let u8=2 let x=1u8` binds 1 and then reads `u8`, as it did before numbers had prefixes and suffixes. The word is otherwise part of the literal where it can be. While such a name is in scope, a literal spelled with it is not available: rename the binding, or write another spelling of the number such as `0x010`.

A `-` written before a number is part of the literal, so `-128i8` is valid. It requires a signed type, by a suffix or by its use.

## Character literals

`'A'` is the number of one byte, here 65, and takes its type as a [number without a suffix](semantics.md#numbers-without-a-suffix) does: a `u8` beside a `u8`, and a `u64` where nothing decides. It has the characters and escapes of a byte literal, and `\'` for a `'`, which cannot stand alone. A byte literal takes a `'` as it is and refuses `\'`. A literal that is empty, has more than one byte or does not end on its line is E239, and a character outside ASCII is E101.

## Byte literals

`b"..."` spells the bytes of a fixed array of `u8`. A character from space to `~` stands for its own ASCII code, except `"` and `\`. The escapes are `\xHH` with exactly two hexadecimal digits of either case for any byte, `\"`, `\\`, `\n` (10), `\r` (13), `\t` (9) and `\0` (0). Nothing is added, so there is no terminator, and nothing is changed: `b"\x00"` has one element and `b""` none.

`b` and the quote stand together. A name `b` before anything else is a name. A literal ends on the line where it starts. A line end or the end of the file before the closing quote is E239 over the literal so far. Any other escape is E239 from its `\` up to and including the first character that does not belong. Any other character, such as a tab, a control character or one outside ASCII, is E101 over that character. Write it as bytes. A file that is not UTF-8 is E011 as a whole, inside a literal too.

It stands only after `=` in a `let` without `mut`, and as a whole argument where the parameter is a slice. [Memory](memory.md#byte-literals) says what it means.

## Statements

A statement ends where its expression cannot continue. A `call` statement ends at its `)`. An identifier followed by `(` is always a call and one followed by `[` is always an access. `-` after an expression is subtraction. So a tail expression that starts with `(` or `-` must not follow an expression it could continue. An identifier followed by `=` starts an assignment. A tail expression is allowed only as the last item of a function body, never in a `block`. Comparisons do not associate: `a < b < c` is rejected.

`storage` appears only as a `let` initializer, and `bytes` as an argument too. A `buffer` is an [owned buffer](memory.md#owned-buffers) or a [struct that owns some](memory.md#structs-that-own-buffers) and appears only where the rules above name it: a call is one when its function returns one, and a construction when its struct has such a field. A `place` with a dot that is followed by an access, or stands in `len`, names a buffer in a struct. An argument that is a `place` and nothing else may [stand for all of its storage](memory.md#lending-all-of-a-storage). A `call` is a statement when its function returns nothing, and only then. A `return` without an expression stands directly before the `}` that ends its block, in a function that returns nothing.

`len` applies to a name or to an access that is a slice.

A parameter type and a result type may be left out. [Inference](semantics.md#inference) then decides them. `let mut x` without an initializer still needs its type. There is no spelling for the result type of a function that returns nothing: leave it out.

Require exactly one nullary `main` returning `u64`. Functions are unique and calls resolve only to earlier functions of matching arity and parameter types. A type is declared before its first use. Function and value namespaces are separate. There is no recursion, of calls or of types.

These rules hold for each file of a program. [Modules and generic functions](modules.md) says what crosses them.

## Limits

Per file: 65,536 bytes, 64 functions and generic functions together, and 2,048 distinct names. Per function or instance: 1,024 atoms (literals, names, calls, `len`, field reads storage initializers and byte literals, including nested ones), 1,024 field values in struct constructions, 3,072 EryIR instructions, 1,024 blocks and 4,096 slots. Per program: 65,536 distinct names, 1,048,576 instructions, 524,288 blocks, 262,144 slots, 64 `region` blocks and 4,096 fixed array elements summed over every array, copy and byte literal. An element of an array or byte literal takes three instructions, so one function holds at most 1,023 of them. A slot holds one `let mut` binding or one `&&`/`||` result. Allow eight arguments per call and eight parameters per function. At most 32 nested levels of expressions (arguments, parentheses, indexes, unary operators) and, separately, 32 nested levels of blocks (`else if` and `region` add one). The IR validator also bounds the loop-free expansion of calls, to 4,194,304 instructions, and the functions active at once, to 64.

Types per program: 64 declarations, 256 struct fields and 256 enum variants. A struct has 1 to 32 fields, at most 256 bytes and at most 8 levels of structs, counting itself. A buffer in it takes 16 bytes, so it has at most 16 of them. The scalar members and buffers of every struct-valued instruction and slot in the program sum to at most 16,384.

Exceeding a limit rejects the file.
