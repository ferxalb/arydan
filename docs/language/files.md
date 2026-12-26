# Arguments and files

`import std::args` gives a program the words it was started with, and `import std::fs` whole files of the directory it runs in. As with the [standard streams](streams.md), nothing else of the host has a form in the language.

```erydan
import std::args
import std::fs
import std::io

fn main() {
    if args::count() != 1 { return 2 }
    let mut name = array(u8, 255)
    let named = args::get(0, name)
    if named.status != args::Status::Ok { return 3 }
    let mut bytes = own(u8, 65536)
    let got = fs::read_file(name[..named.count], bytes)
    if got.status != fs::Status::Ok { return 4 }
    let done = io::write_all(bytes[..got.count])
    if done.status != io::Status::Ok { return 1 }
    0
}
```

```sh
erydan run program.ery --app --allow-files -- notes
erydan build program.ery --native --app --allow-files --out program && ./program notes
```

Both modules are written in Erydan ([args](../../compiler/std/args.ery), [fs](../../compiler/std/fs.ery)). Each has a `Status` and a `pub struct Result { count: u64, status: Status }`.

## Arguments

| Function | Gives |
| --- | --- |
| `args::count()` | how many arguments there are, without the name of the program |
| `args::get(index, buffer)` | the bytes of one, from 0 on, at the start of an exclusive slice of `u8` |

| Status | Means | `count` |
| --- | --- | --- |
| `Ok` | the whole argument was copied | its bytes, 0 for an empty one |
| `Missing` | there is no argument with this index | 0 |
| `Small` | the buffer is too short. Nothing was copied | how many bytes the argument has |
| `Large` | the argument has more than 65,536 bytes. Nothing was copied | 0 |

An argument is bytes and need not be text. It is never cut. Bytes of the buffer after `count` stay what they were.

## Files

| Function | Does |
| --- | --- |
| `fs::read_file(path, buffer)` | reads a regular file from its start into an exclusive slice of `u8` |
| `fs::create_file(path, data)` | makes a file that was not there and writes these bytes to it |

| Status | Means | `count` |
| --- | --- | --- |
| `Ok` | the whole file was read, or written | its bytes |
| `Missing` | there is no such entry | 0 |
| `Small` | `read_file` only: the file goes on after the buffer | the length of the buffer, which has the first bytes |
| `Invalid` | the path is not one name. The host was not asked | 0 |
| `Exists` | `create_file` only: something has that name. It is as it was | 0 |
| `Refused` | the entry is a symbolic link, a directory, a pipe, a device or a socket | 0 |
| `Failed` | anything else, such as a missing right, a full disk or an error of a transfer | the bytes that moved before |
| `Unclosed` | every byte moved, and then closing the file failed | those bytes |

* **A path is one name** in the working directory of the process: 1 to 255 bytes, none of them 0 or `/`, and neither `.` nor `..`. Every other byte is allowed, a backslash included. The host may refuse a name on its own account.
* **An exact fit is `Ok`.** `read_file` finds out whether the file ends there by asking for one more byte, which goes nowhere. An empty buffer tells an empty file from one that is not.
* **Partial transfers and interruptions** are continued. The program sees only the end.
* **After `Failed`** `create_file` leaves the file with the `count` bytes that it has. Nothing removes it.
* **`Unclosed`** after `create_file` means that the system may have lost what it took. After `read_file` the bytes are good.
* If several things go wrong, the first is reported.
* A new file may be read and written by whoever the process's mask leaves that right (`0666` without it). The bytes are not forced to the disk.
* The path and the buffer of `read_file` must be separate, as for any call with an exclusive slice (E223). The path and the data of `create_file` may be the same.
* A file that others change while it is read gives the bytes that each transfer found.

No file is open before a call or after it. The buffer is all that a call may use, so a program states the largest file it takes.

## Order

Calls take place where they stand, once each, in one order with transfers on streams and with traps. What was done before a trap stays done. A result that nothing uses does not make its call go away.

## Permission

Checking, inspecting and compiling never look at an argument of the program or a file for it. `inspect --schema 7` lists `arguments`, `create_file` and `read_file` where `main` can reach them.

| Command | Arguments | Files |
| --- | --- | --- |
| `run FILE --json` | refused, E016 | refused, E016 |
| `run FILE --app [-- arguments]` | given | refused, E016 |
| `run FILE --app --allow-files [-- arguments]` | given | given |
| `build ... --out PATH` | those of the process | refused, E016 |
| `build ... --app --out PATH` | those of the process | refused, E016 |
| `build ... --app --allow-files --out PATH` | those of the process | those of its working directory |

A program is refused if it imports the module, whether or not it gets to a call. `--allow-files` stands after `--app` in `run` and nowhere without it, before or after [`--allow-net`](network.md#permission). Everything after `--` is the program's, whatever it looks like. An application that uses arguments or files is not ended by the signal for a file that has reached its limit. The write fails instead.

In the interpreter a call costs one unit for each 8 bytes, or part of them, of the buffer and of the path, whether or not they are used, before anything is asked of the host. A large buffer that is offered often uses up the [budget](semantics.md#termination-and-interpreter-budget).

## Not provided

Open files, positions, appending, replacing, renaming and removing. Directories and their entries, other directories than the current one, links, rights and times. The name of the program, the environment and other processes. For networks and the clock see [sockets](network.md).
