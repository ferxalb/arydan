# JSON

`import std::json` reads and writes JSON in slices of bytes. The module is ordinary Erydan ([source](../../compiler/std/json.ery)). It has no effect, needs no permission, allocates nothing and builds no tree: reading gives positions in the source, and writing fills a buffer of the caller.

```erydan
import std::json

fn main() {
    let source = b"{\"name\":\"Ada\",\"age\":36}"
    if json::validate(source) != json::Status::Ok { return 1 }
    let open = json::begin_object(source, 0)
    let mut at = open.next
    let mut first = true
    let mut age = 0
    while true {
        let field = json::next_field(source, at, first, 1)
        if field.status == json::Status::Done { return age }
        if field.status != json::Status::Ok { return 2 }
        if json::key_equals(source, field, b"age") {
            let n = json::expect_u64(source, field.val_start)
            if n.status != json::Status::Ok { return 3 }
            age = n.value
        }
        at = field.next
        first = field.first
    }
    4
}
```

## Reading

| Function | Gives |
| --- | --- |
| `json::validate(source)` | a `Status`: `Ok` if the source is one value and nothing but blanks after it |
| `json::read_value(source, from, depth)` | a `Token` for the value there. An object or array is read to its end |
| `json::begin_object(source, from)`, `json::begin_array(source, from)` | a `Token` whose `next` is where the first member is |
| `json::next_field(source, at, first, depth)` | a `Field`, or `Done` at the closing brace |
| `json::next_item(source, at, first, depth)` | an `Item`, or `Done` at the closing bracket |
| `json::key_equals(source, field, name)` | whether the key has these bytes, as they are written in the source |
| `json::expect_u64`, `expect_i64`, `expect_bool`, each `(source, from)` | the value there, `Type` if it is of another kind |
| `json::decode_string(source, start, end, buffer)` | `StrVal`, with the text of a string in the buffer and its length in `count` |

`first` is true for the first call after `begin_` and then what the last result has. `depth` is how many objects and arrays are open around it. `start` and `end` are the value, for a string without its quotes. `next` is where to read on.

| Status | Means |
| --- | --- |
| `Ok`, `Done` | it is there, or there are no more members |
| `Invalid`, `Truncated` | it is no JSON, or the source ends too early |
| `Depth` | more than 32 objects and arrays in each other |
| `Overflow` | an integer that the type cannot hold, a negative one for `u64` included |
| `Type` | a value of another kind, or something else where a key must be, as after a comma too many. `validate` gives it too |
| `Small` | the buffer is too short |

Reading follows the grammar of RFC 8259: no comma at the end, no comment, no zero in front, no control character in a string, `\u` escapes of surrogates only in pairs, and strict UTF-8 byte validation inside strings (rejecting overlong encodings, lone surrogates, invalid continuations, and code points above U+10FFFF). Two things are left to callers of low-level `std::json` (while typed models in `std::model` enforce both strictly):

* **A key may come twice.** Each comes as a field of its own. Typed models reject duplicate decoded keys (at most 64 keys per object, depth at most 16, input/output at most 65,536 bytes).
* **Keys are compared as written.** A key with an escape is not equal to its plain form. Decode it first where that matters; typed models always decode keys before matching or duplicate checking.

Numbers with a fraction or an exponent are valid and have no conversion, since the language has no such type. `expect_u64` and `expect_i64` refuse them with `Type`.

## Writing

A `Writer { at: u64, count: u64, ok: bool }` says how far the buffer is filled. Each function takes one and returns the next, and commas come by themselves. If something does not fit, `ok` is false from then on, so one check at the end is enough.

```erydan
import std::io
import std::json

fn main() {
    let mut out = array(u8, 64)
    let mut w = json::writer_new()
    w = json::begin_obj(out, w)
    w = json::field_string(out, w, b"name", b"Ada")
    w = json::field_u64(out, w, b"age", 36)
    w = json::end_obj(out, w)
    if !w.ok { return 1 }
    let done = io::write_all(out[..w.at])
    if done.status != io::Status::Ok { return 2 }
    0
}
```

| Functions, after `buffer, writer` | Write |
| --- | --- |
| `begin_obj`, `end_obj`, `begin_arr`, `end_arr` | a brace or bracket |
| `write_key(…, key)` | a key and its colon. The value comes next |
| `write_string`, `write_u64`, `write_i64`, `write_bool`, each `(…, value)`, and `write_null` | a value |
| `field_string`, `field_u64`, `field_i64`, `field_bool`, each `(…, key, value)`, and `field_null(…, key)` | both |

Quotes, backslashes and control characters are escaped and every other byte is written as it is. The writer does not check that what is opened is closed.
