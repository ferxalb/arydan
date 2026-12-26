# Text

`import std::text` compares slices of bytes and turns numbers into decimal digits and back. The module is ordinary Erydan ([source](../../compiler/std/text.ery)), but for the operation behind `put`. It has no effect, needs no permission and brings no type for strings: text is `u8[]`, as from a byte literal.

| Function | Gives |
| --- | --- |
| `text::equals(a, b)` | whether both have the same bytes |
| `text::starts_with(bytes, prefix)` | whether the first bytes are these. An empty prefix is one of everything |
| `text::ends_with(bytes, suffix)` | the same of the last bytes |
| `text::parse_u64(digits)` | `Number { value: u64, status: Status }` |
| `text::format_u64(value, buffer)` | `Digits { count: u64, status: Status }`, with the digits at the start of the buffer |
| `text::put(buffer, at, bytes)` | whether `bytes` fit into the buffer from `at` on. If so they are there, and if not the buffer is as it was |

| Status | Means |
| --- | --- |
| `Ok` | `value` is the number, or `count` digits were written |
| `Invalid` | `parse_u64` only: no bytes at all, or one that is not `0` to `9`. `value` is 0 |
| `Overflow` | `parse_u64` only: all are digits and the number is more than 18446744073709551615. `value` is 0 |
| `Small` | `format_u64` only: the buffer is too short. It is as it was, and `count` is how many digits there are |

`parse_u64` takes the whole slice: no sign, space, separator or other base. Zeros in front are allowed. A byte that is no digit makes it `Invalid` even after a number that is too large. `format_u64` writes no zeros in front and needs at most 20 bytes. `put` takes every `at`: one past the end does not fit, and nothing fits at the end but no bytes. The buffer is exclusive, so `bytes` may come from the same storage only as a range [shown to be disjoint](memory.md#disjoint-ranges), as in `text::put(a[..n], 0, a[n..])`. It is the way to copy many bytes: native code moves 16 at a time where a loop moves one and checks two indexes. None of these functions can trap.
