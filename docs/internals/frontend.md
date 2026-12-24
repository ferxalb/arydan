# Frontend

Read at most 65,537 bytes to detect oversize files. Reject invalid UTF-8 before parsing. The parser requests one token at a time. Byte offsets are zero-based and half-open in the original file including CRLF. EOF has an empty span at source length. A non-ASCII unsupported character spans its full UTF-8 encoding. Errors without a source location use [0,0).

A streaming parser resolves, infers and checks types, checks initialization and reachability, and lowers to blocks in source order. A type declaration is checked and laid out where it is read, so a use can only follow it. First detected error wins after the file size and UTF-8 preflight. Inspect counts all atoms in the file. Semantic errors may precede later syntax errors in multiply-invalid files.

| Stable codes | Meaning |
| --- | --- |
| E001 / E002 / E003 | byte limit, structural limit, interpreter fuel budget |
| E010 / E011 / E012 | file access, encoding or invocation |
| E101 / E102 | unsupported character or unexpected token |
| E103 / E104 / E105 | expected identifier, expression or sum continuation/close |
| E201 / E202 / E203 | missing main, unknown type name or wrong result of main, literal outside its type |
| E004 | allocation failure |
| E204–E207 | unknown local, unknown callee, arity, duplicate |
| E208 / E209 | type mismatch, assignment, element store or field store to an immutable binding |
| E210 / E212 | binding possibly uninitialized, unreachable code |
| E301 / E401 | invalid IR or expanded budget, arithmetic trap (unrepresentable result) |
| E402 | division or remainder by zero |
| E213 / E214 | owning storage used as a value or made outside a `let`, mutable slice binding |
| E215 / E216 | store through a slice, store while a slice of the storage is in scope |
| E217 | `alloc` outside a region |
| E403 / E404 | index out of bounds, slice range out of bounds |
| E405 / E406 | region memory budget exhausted, host allocation failure |
| E501 / E502 | build failure, unsupported native driver |
| E218 | malformed integer literal |
| E219 / E220 | unknown field or variant, construction without a field |
| E221 | unsupported type declaration or use: empty, recursive, a storage field, a signed or `bool` backing type, a struct or enum element |
| E222 | duplicate discriminant |
| E223 / E225 | exclusive loan of storage that something else can reach, exclusive loan of storage that is not writable |
| E224 | type that no use decides |
| E407 / E408 / E409 | value not representable in the type, shift count out of range, invalid enum discriminant |

E207 also covers a duplicate type, field or variant name. E104 covers a path that reaches the closing brace without a result, and a discriminant that is not a number. E211 is unassigned.

E208 points at the operator or builtin name for a wrong operand, at the `.` of a field read of something that is no struct, and at the first token of the expression for a wrong condition, initializer, assigned value, argument, field value or result. E219 points at the unknown name and E220 at the struct name of the construction. E218 spans the number up to its first wrong character. E209, E210, E213, E215 and E216 point at the name, or at the token that starts a misplaced storage initializer. E214 points at the binding name and E217 at `alloc`. E212 points at the first unreachable token. E223 and E225 point at the first token of the argument lent exclusively, the first such argument if there are several. E224 points at the `.` of a field read that fits several structs. Otherwise it points at the parameter name, or at the function name for a result, and is reported after the whole file has been read.

Codes identify categories. Messages may improve. Emit only the first error. Future multiple diagnostics sort by logical path, start, end, code and message.

## Inference

compiler/semantic/infer.c holds the solver. A term is an EryIR type or a variable. Every parameter without a type has two variables, for its type and for the element type it has if it is a slice, and every result without a type has one. They are numbered by function and position, so there are at most 1,088 in a fixed table of two bytes each and signatures need no storage of their own.

A variable holds a set of candidate types and constraints only narrow it. The set has one bit for each primitive type, one for slices, one for all structs and one for enums of each backing type, so an operator, a conversion or a builtin is one intersection. A single primitive bit decides the variable. Structs and enums are nominal, so their bits never do: such a variable is decided by meeting a value, an annotation or a field. Unification joins two variables and keeps the earlier one as representative, so the outcome does not depend on anything but the source order. When two types that may be slices are joined, so are their elements.

A field read needs its struct at once, because the type of the read follows from it. If the type is still open, the struct is the only one declared so far that has the field. Several give E224 and none E219. The search is bounded by the 256 fields of a file and an open variable is decided by it only once.

The parser adds constraints as it lowers, so there is no second walk over the source, no retained tree and no allocation. Instructions, slots and element bytes of undecided type are written as 0. After the last function one pass over the program copies the decided types from the table into parameters, results and slots, and forward through the instructions that depend on them. The scalar members of structs are then counted again, because the running count could not include open ones. A file with every type written skips both. The cost of a constraint is a few table steps and their number is bounded by the instruction limit.

Access is not a type and is not unified. A function's body, read once, shows which parameters it stores through or lends on, and its callees are already complete. At a call the frontend turns the slice made for an exclusive parameter into a BORROW and checks it against the other arguments, the finished arguments of enclosing calls and the named slices in scope.

EryIR carries only decided types. The validator knows nothing of variables and rejects type 0.

A later polymorphic design would keep a function's undecided variables as its scheme when its body ends and give each call fresh copies. `call` in compiler/frontend/expr.c is the one place where a call obtains a callee's terms. Neither exists today.
