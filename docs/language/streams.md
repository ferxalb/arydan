# Standard streams

`import std::io` gives a program its standard input, output and error. Together with [arguments and files](files.md) they are all of the host that is in reach: no descriptor, address or number of a system call has a form in the language.

```erydan
import std::io

fn main() {
    let done = io::write_all(b"Hello, world\n")
    if done.status != io::Status::Ok { return 1 }
    0
}
```

## The module

The library is written in Erydan ([source](../../compiler/std/io.ery)) and is part of the compiler, like the [other modules](modules.md#modules) of the library. An `import` of it stands among the others and binds the name `io`. A name behind `std::` that the library lacks is E234. A local module may still be called `std`, since only `std::` names the library, but one named `io` cannot be imported beside this one (E236).

```erydan
pub enum Status: u8 { Ok = 0, End = 1, Closed = 2, Failed = 3 }
pub struct Result { count: u64, status: Status }
```

| Function | Takes | Does |
| --- | --- | --- |
| `io::read(bytes)` | an exclusive loan of `u8` | one transfer from standard input to the start of the slice |
| `io::write(bytes)` | a view of `u8` | one transfer from the start of the slice to standard output |
| `io::write_err(bytes)` | a view of `u8` | the same to standard error |
| `io::write_all(bytes)` | a view of `u8` | `write` until all is written or one fails |

They take what any function takes: a name for all of its storage, a range, a byte literal.

## Results

A program sees a status and a count, never a number of the host's errors.

| Status | Means | `count` |
| --- | --- | --- |
| `Ok` | bytes moved | how many: at least 1 for a slice that is not empty, and perhaps fewer than its length |
| `End` | `read` only: the input is over | 0 |
| `Closed` | nobody reads the output any more | 0. For `write_all` what was written before |
| `Failed` | every other failure | as for `Closed` |

* **Partial transfers** are successes. `read` returns as soon as there is something, and `write` when a part was taken. `write_all` goes on after the part.
* **An empty slice** asks the host for nothing. The result is `Ok` with 0, also at the end of the input and on a closed stream.
* **An interrupted operation** is made again before the program sees anything.
* **A closed pipe** is the status `Closed`. The program is not ended by a signal.
* **A write that moves nothing** is `Failed`, so `write_all` ends. In the interpreter so is an answer larger than what was offered, which no `Host` may give. What such a host wrote into the slice stays there.
* After a failed `read` the elements are what they were. After a successful one the first `count` have changed and no others.
* Streams that would block and are set not to wait give `Failed`.

## Order

Each call makes its transfer once, where it stands in the order of evaluation, whether or not its result is used. Transfers are never left out, repeated, joined or exchanged, by any engine. There is no buffer behind them. What was written before a trap stays written, and what stands behind the trap is not asked for.

## Permission

Compiling, checking and inspecting never touch the streams. `inspect --schema 6` lists under `effects` which of `stderr`, `stdin` and `stdout` the program's `main` can reach.

A program that imports `std::io` runs in the interpreter only with permission. `run FILE --json` refuses it with E015 before it starts. `run FILE --app` gives permission and is an application, as below. A built program has the streams that its process has.

## Applications

`--app` makes a program whose streams belong to it alone:

```sh
erydan build hello.ery --native --app --out hello
erydan build hello.ery --backend c --app --out hello
erydan run hello.ery --app
```

| End | Status | Written by the runtime |
| --- | --- | --- |
| `main` returns 0 to 119 | that number | nothing |
| `main` returns more | 120 | nothing |
| a trap | 121 | `E401 start end` and a line end on standard error, with ` m1` for a module that is not the root |

A trap has status 121 even if standard error is closed. The interpreter ends with 121 and `E003` too when its budget is exhausted, which a program that reads much input does. A built program has no budget. What is wrong before the program starts, such as an error in the source, is reported as by every other command.

Without `--app` a built program keeps the protocol it always had: its result as a decimal line on standard output and status 0, or the trap there and status 1. A program that uses the streams may be built so too. The line then follows what the program wrote. A program may be an application without using the streams.

## Not provided

The environment, the time of day and processes. Closing, seeking or redirecting a stream. Waiting for one of several streams, as there is for [sockets](network.md#waiting). Text beyond bytes.
