# Core grammar

```ebnf
file      = function, { function }, EOF ;
function  = "fn", id, "(", [ param, { ",", param } ], ")", [ "->", type ], body ;
param     = id, [ ":", ( type | [ "mut" ], "u64", "[", "]" ) ] ;
type      = "u64" | "bool" ;
body      = "{", { statement }, [ expr ], "}" ;
block     = "{", { statement }, "}" ;
statement = let | assign | store | if | while | return | region ;
region    = "region", block ;
let       = "let", [ "mut" ], id, "=", storage
          | "let", id, [ ":", type ], "=", expr
          | "let", "mut", id, ":", type, [ "=", expr ]
          | "let", "mut", id, "=", expr ;
storage   = "[", [ expr, { ",", expr } ], "]"
          | "array", "(", decimal, ")"
          | "copy", "(", id, ")"
          | "alloc", "(", expr, ")" ;
assign    = id, "=", expr ;
store     = id, "[", expr, "]", "=", expr ;
if        = "if", expr, block, [ "else", ( if | block ) ] ;
while     = "while", expr, block ;
return    = "return", expr ;
expr      = and, { "||", and } ;
and       = compare, { "&&", compare } ;
compare   = sum, [ ( "==" | "!=" | "<" | "<=" | ">" | ">=" ), sum ] ;
sum       = product, { ( "+" | "-" ), product } ;
product   = unary, { ( "*" | "/" | "%" ), unary } ;
unary     = "!", unary | primary ;
primary   = decimal | "true" | "false" | "(", expr, ")"
          | "len", "(", id, [ access ], ")"
          | id, [ "(", [ expr, { ",", expr } ], ")" | access ] ;
access    = "[", expr, "]"
          | "[", [ expr ], "..", [ expr ], "]" ;
decimal   = digit, { digit } ;
id        = (letter | "_"), { letter | digit | "_" } ;
```

Maximal ASCII tokens in UTF-8. Reserved words: `fn let mut if else while return true false region alloc array len copy`. `u64` and `bool` are type names only in type position. Space, tab, LF, CR and form feed separate tokens. Leading zeros are decimal. No comments or semicolons. Line breaks have no special meaning.

A statement ends where its expression cannot continue. An identifier followed by `(` is always a call, and one followed by `[` is always an access, so a tail expression that starts with `(` must not follow an expression ending in an identifier. An identifier followed by `=` starts an assignment. A tail expression is allowed only as the last item of a function body, never in a `block`. Comparisons do not associate: `a < b < c` is rejected.

`storage` appears only as a `let` initializer. `len` applies to a name or to an access that is a slice.

A parameter type and a result type may be left out. [Inference](semantics.md#inference) then decides them. `let mut x` without an initializer still needs its type.

Require exactly one nullary `main` returning `u64`. Functions are unique and calls resolve only to earlier functions of matching arity and parameter types. Function and value namespaces are separate. There is no recursion.

## Limits

Per file: 65,536 bytes, 64 functions, 2,048 distinct names, 1,024 atoms (literals, names, calls, `len` and storage initializers, including nested ones), 3,072 EryIR instructions, 1,024 blocks, 4,096 slots, 64 `region` blocks and 4,096 fixed array elements summed over every array and copy. A slot holds one `let mut` scalar binding or one `&&`/`||` result. Allow eight arguments per call and eight parameters per function. At most 32 nested levels of expressions (arguments, parentheses, indexes, `!`) and, separately, 32 nested levels of blocks (`else if` and `region` add one). The IR validator also bounds the loop-free expansion of calls. Exceeding a limit rejects the file.
