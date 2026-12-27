# Text

`import std::text` compares, searches and joins slices of bytes and turns numbers into decimal digits and back. The module is ordinary Erydan ([source](../../compiler/std/text.ery)), but for the operation behind `put`. It has no effect, needs no permission and brings no type for strings: text is `u8[]`, as from a byte literal. None of its functions can trap.

## Comparing and searching

| Function | Gives |
| --- | --- |
| `text::equals(a, b)` | whether both have the same bytes |
| `text::starts_with(bytes, prefix)` | whether the first bytes are these. An empty prefix is one of everything |
| `text::ends_with(bytes, suffix)` | the same of the last bytes |
| `text::equals_ascii_ci(a, b)`, `text::starts_with_ascii_ci(bytes, prefix)` | the same with `A` to `Z` equal to `a` to `z`. No other byte changes |
| `text::find_byte(bytes, byte, from)` | `Found { index: u64, ok: bool }`, the first such byte at `from` or after it |
| `text::count_byte(bytes, byte, from)` | the number of occurrences of `byte` at `from` or after it |
| `text::find_bytes(bytes, part, from)` | the same for several bytes. No bytes at all are found at `from`, or at the end if that comes first |
| `text::contains(bytes, part)` | whether they are there |
| `text::split_once(bytes, byte)` | `find_byte` from 0. What stands before and after `index` is `bytes[..index]` and `bytes[index + 1..]` |
| `text::trim_ascii(bytes)` | `Range { start: u64, end: u64 }`, the bytes without space, tab, CR and LF at both ends |

Without a match `ok` is false and `index` is the length of the bytes. Results are positions and never slices, since a function returns no slice.

## Numbers

| Function | Gives |
| --- | --- |
| `text::parse_u64(digits)` | `Number { value: u64, status: Status }` |
| `text::parse_u16(digits)` | the same, with `Overflow` over 65535. `value` is still a `u64` |
| `text::parse_i64(digits)` | `SignedNumber { value: i64, status: Status }`, with one `-` in front allowed |
| `text::format_u64(value, buffer)`, `text::format_i64(value, buffer)` | `Digits { count: u64, status: Status }`, with the digits at the start of the buffer |

| Status | Means |
| --- | --- |
| `Ok` | `value` is the number, or `count` bytes were written |
| `Invalid` | parsing only: no digits at all, or a byte that is not `0` to `9`. `value` is 0 |
| `Overflow` | parsing only: all are digits and the number does not fit. `value` is 0 |
| `Small` | formatting only: the buffer is too short. It is as it was, and `count` is how many bytes there are |

Parsing takes the whole slice: no `+`, space, separator or other base. Zeros in front are allowed. A byte that is no digit makes it `Invalid` even after a number that is too large. Formatting writes no zeros in front and needs at most 20 bytes, sign included.

## Writing

| Function | Gives |
| --- | --- |
| `text::put(buffer, at, bytes)` | whether `bytes` fit into the buffer from `at` on. If so they are there, and if not the buffer is as it was |
| `text::append(buffer, at, bytes)` | the position after them, or `len(buffer) + 1` if they do not fit |
| `text::append_byte(buffer, at, byte)`, `text::append_u64(buffer, at, value)`, `text::append_i64(buffer, at, value)` | the same for one byte and for the digits of a number |

A position over the end does not fit, so a chain of appends needs one check at its end:

```erydan
import std::io
import std::text

fn main() {
    let mut line = array(u8, 32)
    let mut at = text::append(line, 0, b"answer=")
    at = text::append_u64(line, at, 42)
    at = text::append_byte(line, at, '\n')
    if at > len(line) { return 1 }
    let done = io::write_all(line[..at])
    if done.status != io::Status::Ok { return 2 }
    0
}
```

`put` takes every `at`: one past the end does not fit, and nothing fits at the end but no bytes. The buffer is exclusive, so `bytes` may come from the same storage only as a range [shown to be disjoint](memory.md#disjoint-ranges), as in `text::put(a[..n], 0, a[n..])`. It is the way to copy many bytes: native code moves 16 at a time where a loop moves one and checks two indexes. On x86_64, `equals`, `starts_with`, `find_byte` and `count_byte` likewise lower to verified SSE2 sequences, and `find_byte` and `count_byte` use AVX2 from 8192 bytes where the processor and the system have it.
