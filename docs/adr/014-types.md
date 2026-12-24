# ADR 014 · Accepted for the Type & Data Core

Extends ADR 004 and ADR 013. Semantics are in [semantics](../language/semantics.md) and [memory](../language/memory.md).

**Exact widths, no conversions.** Operands have one type. Every change of width or signedness is written as `cast` and checked. C's promotions never decide a result.

**Checked by default.** Wrapping is a named operation, so overflow that a program relies on is visible where it happens. Shift counts are `u64` and are never masked.

**Unsuffixed numbers stay `u64`.** Since [ADR 020](020-context.md) that is the first reading and no longer the only one. No existing program changes meaning, and [inference](015-inference.md) never has to guess the type of a number.

**A name in use ends a number.** Earlier programs could write a name directly after a number, and `5u64(3)` or `0x1` would silently read differently as a literal. The lexer therefore asks whether the word is a visible binding or function before it reads a prefix or suffix. The word could not be accepted there otherwise, so this keeps every earlier program and costs a lookup only when a letter follows the digits. Breaking earlier sources is acceptable when it buys speed or a simpler language. Here it would buy neither: plain numbers pay nothing.

**No new reserved words.** Type names and `struct` and `enum` are recognized by position, builtins by not being declared functions.

**Declare before use.** A type refers only to earlier types. Recursive layouts cannot be written, the validator checks the same order, and layout needs one pass.

**Layout is defined by the language.** Natural alignment in declaration order gives one answer on every host. `sizeof` and `alignof` are stable constants. There is no reordering, packing or reinterpretation, and therefore no ABI or wire format promise.

**Structs are values.** Construction names every field, so no field is ever read before it is written and no per-field initialization state exists. In the interpreter a struct is its scalar members, one word each. In emitted C it is a C struct with the asserted layout.

**Structs hold no storage.** Ownership stays a property of one binding. Arrays of structs would need element addresses or whole-element copies and are not part of this core.

**Elements have their own width.** A `u8` buffer of n elements takes n bytes in both engines. The budget still counts elements, so whether a program traps does not depend on element width.

**Compact IR.** A type is one byte and an instruction stays 32 bytes. The one new byte per instruction names the element, operand or source type that the result type does not. Construction operands live in a bounded pool. No layout fact is stored, so none can be forged.

**Unsigned arithmetic in both engines.** Signed values are held sign-extended and every operation is computed with unsigned arithmetic, so no C undefined or implementation-defined behavior is reached. Compiler overflow intrinsics are not used.
