# Frontend

Read at most 65,537 bytes to detect oversize files. Reject invalid UTF-8 before parsing. The parser requests one token at a time. Byte offsets are zero-based and half-open in the original file including CRLF. EOF has an empty span at source length. A non-ASCII unsupported character spans its full UTF-8 encoding. Errors without a source location use [0,0).

A streaming parser resolves, infers and checks types, checks initialization and reachability, and lowers to blocks in source order. A type declaration is checked and laid out where it is read, so a use can only follow it. First detected error wins after the file size and UTF-8 preflight. Inspect counts all atoms in the file. Semantic errors may precede later syntax errors in multiply-invalid files.

| Stable codes | Meaning |
| --- | --- |
| E001 / E002 / E003 | byte limit, structural limit, interpreter fuel budget |
| E010 / E011 / E012 | file access, encoding or invocation |
| E013 | a signature, or a program with a module of the library, that the requested inspection version cannot state |
| E101 / E102 | unsupported character or unexpected token |
| E103 / E104 / E105 | expected identifier, expression or sum continuation/close |
| E201 / E202 / E203 | missing main, unknown type name or wrong result of main, literal outside its type |
| E004 | allocation failure |
| E204–E207 | unknown local, unknown callee, arity, duplicate |
| E208 / E209 | type mismatch, assignment, element store or field store to an immutable binding or to a field of a parameter |
| E210 / E212 | binding possibly uninitialized, unreachable code |
| E301 / E401 | invalid IR or expanded budget, arithmetic trap (unrepresentable result) |
| E402 | division or remainder by zero |
| E213 / E214 | owning storage or a struct that owns some used as a value, storage made outside a `let`, mutable slice binding |
| E215 / E216 | store through a slice, store while a slice of the storage is in scope |
| E217 | `alloc` outside a region |
| E403 / E404 | index out of bounds, slice range out of bounds |
| E405 / E406 | buffer memory budget exhausted, by region or owned buffers, host allocation failure |
| E014 | a module's file is missing, is not an ordinary file of its own or is spelled differently |
| E015 | the program uses the standard streams and is run without permission for them |
| E016 | the program has an operation on arguments or files and is run without permission for it, or has one on files and is built without. The message says which |
| E017 | the program has an operation on sockets or the clock and is run or built without permission for the network |
| E018 / E019 | a manifest that is missing or says something it cannot, a new project where something is in the way |
| E020 | `build` was not made by Erydan, is a link or cannot be used |
| E021 / E022 | an `assert` of a test that does not hold, a test that took too long, trapped or ended early |
| E023 | a file that the formatter leaves as it is, since its layout would not be the same program or cannot be written |
| E024 / E025 | a compiler that cannot replace itself, a release that cannot be fetched or does not exist |
| E026 / E027 | a release that no key of this compiler signed or that is not what was signed, one that has nothing for this host or is older without `--allow-downgrade` |
| E028 | a release that does not run on this host or could not be installed |
| E241 | a value of the 2026 edition that nothing uses |
| E242 / E243 | bytes where `Text` is wanted or a store into one, a value that has no text in an interpolation |
| E244 | `try` on a result without `ok` or `status`, in a function that cannot return it, or inside of an expression |
| E245 / E246 | a route, hook or server that cannot be read when the program is compiled, a struct that cannot be a model of JSON |
| E247 | a named argument that no parameter has |
| E501 / E502 | build failure or existing destination, unsupported native driver |
| E503 | target that is unknown, not implemented or without a linker on this host |
| E504 | program outside the profile of the native backend, or too large for it |
| E505 | native code, object or executable refused by its independent check. An error of the compiler and not of the program |
| E506 | a library or WebAssembly module has a public function whose parameters or result have no form there |
| E507 | a library has an operation on its host |
| E508 | a library has no function to export |
| E509 | program outside the profile of WebAssembly modules, or too large for it |
| E510 | WebAssembly module refused by its independent check. An error of the compiler and not of the program |
| E218 | malformed integer literal |
| E239 | malformed escape in a byte or character literal, one that is not closed on its line, or a character literal without exactly one byte |
| E240 | byte literal bound by `let mut` |
| E219 / E220 | unknown field or variant, construction without a field |
| E221 | unsupported type declaration or use: empty, recursive, a storage field other than `own T[]`, a signed or `bool` backing type, a struct or enum element, an owning struct declared without a value |
| E222 | duplicate discriminant |
| E223 / E225 | exclusive loan of storage that something else can reach or is not shown not to, exclusive loan of storage that is not writable |
| E224 | type that no use decides |
| E226 | use of an owner, or of any part of it, that owns nothing: moved on this path, on a branch before a join or by the previous iteration |
| E227 | `move` of storage without an owner of its own: a fixed array, a region buffer or a slice |
| E228 | move or replacement of a buffer that a named slice or an argument already evaluated can reach |
| E229 | `move` of a part of an owner |
| E230 | `main` outside the root module |
| E231 | item private to its module |
| E232 | a type needed for an instance is not decided: an argument of a generic function, or a function that a generic body calls |
| E233 | private type in a public signature, field or instance |
| E234 | unknown module, or a qualifier that names no imported module |
| E235 | import cycle |
| E236 | duplicate import, or a module name that cannot be one |
| E237 | generic declaration that is not supported: `main`, or no parameter without a type |
| E238 | a source that no import reaches, only through the library interface |
| E407 / E408 / E409 | value not representable in the type, shift count out of range, invalid enum discriminant |
| E410 | a slice from C or a host with more than 1,048,576 elements. Only a call into a [library](../language/library.md) or a [WebAssembly module](../language/portable.md) gives it |
| E411 | a slice from the host of a WebAssembly module that is not inside the exchange memory, or a `mut` one that lies over another |

E205 also covers a name that a module does not have, and E202 such a type. E207 also covers a duplicate type, field or variant name. E104 covers a path that reaches the closing brace without a result in a function that returns one elsewhere or by its declaration, and a discriminant that is not a number. E211 is unassigned.

E208 points at the operator or builtin name for a wrong operand, at the `.` of a field read of something that is no struct, and at the first token of the expression for a wrong condition, initializer, assigned value, argument, field value or result. E219 points at the unknown name and E220 at the struct name of the construction. E218 spans the number up to its first wrong character. E239 spans an escape in the same way, or a literal without its closing quote up to the end of the line. E203 for a number spans it with its `-`. E209, E210, E213, E215 and E216 point at the name, or at the token that starts a misplaced storage initializer. E214 and E240 point at the binding name and E217 at `alloc`. E212 points at the first unreachable token. E226 to E229 point at the name, which is the first word of a path such as `p.body`, and E226 at the word `move` when the next iteration would move the buffer again. A call that returns nothing where a value is needed is E208 at the call. A field read from an owner that no binding holds is E208 at the `.`. E013 spans the name of the first function concerned, has exit status 2 because the request is what cannot be met, and occurs with `--schema 2` to `--schema 4` for a signature or module that those cannot state, and with every version below 6 for a program that uses the standard streams. Its message names the version that can state the signature. E223 and E225 point at the first token of the argument lent exclusively, the first such argument if there are several. E224 points at the `.` of a field read that fits several structs. Otherwise it points at the parameter name, at the function name for a result, or at a number with a `-` that no use decides, and is reported after the whole file has been read.

Codes identify categories. Messages may improve. Emit only the first error. Future multiple diagnostics sort by logical path, start, end, code and message.

## Inference

compiler/semantic/infer.c holds the solver. A term is an EryIR type or a variable. Every parameter without a type has two variables, for its type and for the element type it has if it is a slice, and every result without a type has two, for its type and for the element type it has if it is an owned buffer. They are numbered by function and position, so there are at most 1,152 in a fixed table of four bytes each and signatures need no storage of their own.

A variable holds a set of candidate types and constraints only narrow it. The set has one bit for each primitive type, one for slices, one for structs that own nothing, one for those that own something, one for owned buffers and one for enums of each backing type, so an operator, a conversion or a builtin is one intersection. A single primitive bit decides the variable. Structs and enums are nominal, so their bits never do: such a variable is decided by meeting a value, an annotation or a field. Unification joins two variables and keeps the earlier one as representative, so the outcome does not depend on anything but the source order. When two types that may be slices are joined, so are their elements.

A field read needs its struct at once, because the type of the read follows from it. If the type is still open, the struct is the only one declared so far that has the field. Several give E224 and none E219. The search is bounded by the 256 fields of a file and an open variable is decided by it only once.

The parser adds constraints as it lowers, so there is no second walk over the source, no retained tree and no allocation. Instructions, slots and element bytes of undecided type are written as 0. After the last function one pass over the program copies the decided types from the table into parameters, results and slots, and forward through the instructions that depend on them. The scalar members of structs are then counted again, because the running count could not include open ones. A file with every type written skips both. The cost of a constraint is a few table steps and their number is bounded by the instruction limit.

Access is not a type and is not unified. A function's body, read once, shows which parameters it stores through or lends on, and its callees are already complete. At a call the frontend turns the slice made for an exclusive parameter into a BORROW and checks it against the other arguments, the finished arguments of enclosing calls and the named slices in scope.

compiler/frontend/apart.c decides whether two slices of one storage made for the same call are [separate](../language/memory.md#disjoint-ranges). It takes the bounds apart as the instructions just emitted compute them. The validator [repeats the decision](ir.md#separation) with an implementation of its own, and both accept the same calls. A difference would show as E301.

EryIR carries only decided types. The validator knows nothing of variables and rejects type 0.

### Numbers in context

A unit is a module, or one instance of a generic function. It is first read with every number without a suffix as a `u64`. `Parser.plain` records that there was one. If the reading fails with E208 and there was, `Parser.mismatch` is set, and `program` or `specialize` reads the unit again with `Parser.contextual`. That parser never sets the mark, so there is no third reading.

`Mark` in program.h is the state of the program that a reading may have changed: the counts of every table of EryIR, of the items of the module, of generics and instances, and of fixed elements. `rewind_to` goes back to one. A module goes back to its start. An instance goes back to the start of its own function and keeps the instances made for it, which stand before it. Interned names stay, since the same source names the same things.

In a contextual reading each number is a variable after those of the signatures. The parser of a unit is allocated with the cells for them, one for every two bytes of the module or for the 1,024 atoms of an instance, and with a list of the instructions that hold the numbers. In the other reading there are none. A variable of a number starts with all integer types and a flag that it prefers `u64`, or after a `-` with the signed ones. When variables join, the representative keeps the flag of either.

`preferred` settles a class by its flag. That happens to the arguments that decide an instance, to earlier signatures when a generic function is declared, and to all numbers when the unit has been read. All preferences come before any check, so their order does not matter. Then each number is compared with the range of its type, E203, and one without a type is E224 there, unless a parameter or result represents its class and is reported itself. Only then are the types written forward through the instructions.

### Storage that is lent by its name

`argument` in call.c asks whether the parameter is a slice or may be one, and whether the argument is a name or a path of fields and nothing else, which it reads from the bytes without taking a token. If so `Parser.whole` lets that name stand for its storage, and access.c emits the CONSTANT, LEN and SLICE of `x[..]`, all at the name. Any other name of storage is E213 as before. From there on nothing differs from a slice that is written out.

storage.c lowers a byte literal to the instructions of an array literal, with the span of the literal for the array and its stores and that of each character for its number. As an argument it is followed by the same three instructions, and its slice is not marked as one that can be lent exclusively.

Opt-in polymorphism uses bounded static monomorphization: `generic fn` declarations are skipped until called, then re-parsed per canonical concrete argument key with `instance_body` in compiler/frontend/function.c ([modules and generic functions](../language/modules.md#generic-functions)). Ordinary functions retain one monomorphic signature per module.

## Owners and functions that return nothing

compiler/frontend/owner.c holds the rules of [owned buffers](../language/memory.md#owned-buffers) and of [structs that own them](../language/memory.md#structs-that-own-buffers). A struct has one position like a buffer, because it is owned as a whole. Each owner in scope has a position in declaration order, and one bit set in the parser says which of them hold a buffer at the current point. A branch saves a copy of the set and a join compares two, as initialization already does. Where one side of a join kept more, the parser emits the missing DROP at the end of that side, so both sides agree when the validator compares them. Scope ends and `return` emit a DROP for each bit from the last position down. The end of a loop body checks the set against the one at loop entry. Nothing here allocates.

Whether a parameter without a type takes ownership is known only when its body reaches `move(x)`, or decides its type to be an owning struct, after code may have been lowered that treats it as a slice or a plain value. The function is then read again from its header with that parameter marked. A parameter is marked once, so a function is read at most 9 times, and only functions with such a parameter are read more than once. If the reading ends in an error and a parameter was found to be an owner, the error is dropped and the function read again, since the error may follow from the wrong assumption. Instructions, blocks and counts return to where the function began. Constraints stay, because the second reading adds the same ones. A file without `move` and without an owning struct never takes this path.

The result kind of a function without a result type starts open. The first `return` or the closing brace decides whether it is a value, an owned buffer or nothing, and each later one must agree.
