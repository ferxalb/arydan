# Foundation 1 grammar

```ebnf
file = function, { function }, EOF ;
function = "fn", id, "(", [ param, { ",", param } ], ")", "->", "u64",
           "{", { "let", id, "=", sum }, sum, "}" ;
param = id, ":", "u64" ;
sum = atom, { "+", atom } ;
atom = decimal | id, [ "(", [ sum, { ",", sum } ], ")" ] ;
decimal = digit, { digit } ;
id = (letter | "_"), { letter | digit | "_" } ;
```

Maximal ASCII tokens in UTF-8. Reserve fn and let. Space, tab, LF, CR and form feed separate tokens. Leading zeros are decimal. No comments, semicolons or grouping. A binding ends where its sum cannot continue. A following identifier and opening parenthesis always form a call. Line breaks have no special meaning.

Require exactly one nullary main. Functions are unique and calls resolve only to earlier functions of matching arity. Parameters and locals share one function scope without shadowing. A binding becomes visible after its initializer. Function and value namespaces are separate. All values are u64. No conversions or other operators are accepted.

Per file limits are 65,536 bytes, 64 functions, 2,048 distinct names, 1,024 atoms (including calls and nested atoms), 3,072 instructions. Allow eight arguments per call and eight parameters per function, with at most 32 nested argument-expression levels. Expanded work is bounded by the IR validator.
