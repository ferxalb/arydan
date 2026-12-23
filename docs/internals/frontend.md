# Frontend

Read at most 65,537 bytes to detect oversize files. Reject invalid UTF-8 before parsing. The parser requests one token at a time. Byte offsets are zero-based and half-open in the original file including CRLF. EOF has an empty span at source length. A non-ASCII unsupported character spans its full UTF-8 encoding. Errors without a source location use [0,0).

A streaming parser resolves, infers and checks types, checks initialization and reachability, and lowers to blocks in source order. First detected error wins after the file size and UTF-8 preflight. Inspect counts all atoms in the file. Semantic errors may precede later syntax errors in multiply-invalid files.

| Stable codes | Meaning |
| --- | --- |
| E001 / E002 / E003 | byte limit, structural limit, interpreter fuel budget |
| E010 / E011 / E012 | file access, encoding or invocation |
| E101 / E102 | unsupported character or unexpected token |
| E103 / E104 / E105 | expected identifier, expression or sum continuation/close |
| E201 / E202 / E203 | missing main, wrong result or out-of-range literal |
| E004 | allocation failure |
| E204–E207 | unknown local, unknown callee, arity, duplicate |
| E208 / E209 | type mismatch, assignment or element store to an immutable binding |
| E210 / E212 | binding possibly uninitialized, unreachable code |
| E301 / E401 | invalid IR or expanded budget, arithmetic trap (unrepresentable result) |
| E402 | division or remainder by zero |
| E213 / E214 | owning storage used as a value or made outside a `let`, mutable slice binding |
| E215 / E216 | store through a slice, store while a slice of the storage is in scope |
| E217 | `alloc` outside a region |
| E218 / E220 | exclusive loan of storage that something else can reach, exclusive loan of storage that is not writable |
| E219 | type that no use decides |
| E403 / E404 | index out of bounds, slice range out of bounds |
| E405 / E406 | region memory budget exhausted, host allocation failure |
| E501 / E502 | build failure, unsupported native driver |

E202 also covers an unknown type name and a `main` that does not return `u64`. E104 covers a path that reaches the closing brace without a result. E211 is unassigned.

E208 points at the operator for a wrong operand, and at the first token of the expression for a wrong condition, initializer, assigned value, argument or result. E209, E210, E213, E215 and E216 point at the name, or at the token that starts a misplaced storage initializer. E214 points at the binding name and E217 at `alloc`. E218 and E220 point at the first token of the argument lent exclusively, the first such argument if there are several. E219 points at the parameter name, or at the function name for a result, and is reported after the whole file has been read. E212 points at the first unreachable token.

Codes identify categories. Messages may improve. Emit only the first error. Future multiple diagnostics sort by logical path, start, end, code and message.

## Inference

compiler/semantic/infer.c holds the solver. A term is an EryIR type or a variable. Every parameter and result without a type has one variable, numbered by function and position, so there are at most 576 in a fixed table and signatures need no storage of their own. A variable holds a set of candidate types and constraints only narrow it. Unification joins two variables and keeps the earlier one as representative, so the outcome does not depend on anything but the source order.

The parser adds constraints as it lowers, so there is no second walk over the source, no retained tree and no allocation. Instructions and slots of undecided type are written with type 0. After the last function one pass over the program copies the decided types from the table into parameters, results, slots, LOAD and CALL. A file with every type written skips it. The cost of a constraint is a few table steps and their number is bounded by the instruction limit.

Access is not a type and is not unified. A function's body, read once, shows which parameters it stores through or lends on, and its callees are already complete. At a call the frontend turns the slice made for an exclusive parameter into a BORROW and checks it against the other arguments, the finished arguments of enclosing calls and the named slices in scope.

EryIR carries only decided types. The validator knows nothing of variables and rejects type 0.

A later polymorphic design would keep a function's undecided variables as its scheme when its body ends and give each call fresh copies. `expected` in compiler/frontend/expr.c is the one place where a call obtains a callee's terms. Neither exists today.
