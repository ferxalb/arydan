# Sockets, the clock and HTTP

`import std::net` gives a program TCP over IPv4 and a monotonic clock, and `import std::http` the text of HTTP/1.1. As with [files](files.md), nothing else of the host has a form in the language. No operation waits unless it is given a time until when.

```erydan
import std::http
import std::net

fn main() {
    let until = net::deadline(5000)
    let mut listener = net::socket()
    let mut peer = net::socket()
    let bound = net::listen(listener, net::address(127, 0, 0, 1), 8080u16)
    if bound.status != net::Status::Ok { return 1 }
    let came = net::accept_until(listener, peer, until)
    if came.status != net::Status::Ok { return 2 }
    let mut input = own(u8, http::head_limit())
    let got = net::receive_until(peer, input, until)
    if got.status != net::Status::Ok { return 3 }
    let request = http::parse(input[..got.count])
    let mut out = array(u8, 512)
    let made = http::respond(out, http::code_of(request.status), b"", b"hello\n", false, true)
    let sent = net::send_until(peer, out[..made.count], until)
    if sent.status != net::Status::Ok { return 4 }
    0
}
```

```sh
erydan run program.ery --app --allow-net
erydan build program.ery --native --app --allow-net --out program
```

[examples/system/server.ery](../../examples/system/server.ery) is a server for up to 63 connections with one loop. Both modules are written in Erydan ([net](../../compiler/std/net.ery), [http](../../compiler/std/http.ery)).

## Sockets belong to bytes

There is no type for a socket and no number of one. A socket belongs to one byte of a buffer of `u8`, its **cell**, and is named by a slice whose first byte that is. The buffer comes from `own` or `alloc` and has at most 1,024 bytes. `net::socket()` makes one with one byte, and one buffer of 64 bytes can hold 64.

* **Its life is that of the buffer.** Releasing the buffer closes all its sockets, wherever the language releases it: at the end of its owner or its region, or when it is replaced. `move` hands the buffer over with them. The end of a program and a trap close every socket.
* **Nothing else names it.** A copy of the byte is a byte. The value of the byte is the program's own, and only `net::wait` looks at it.
* **Making and closing need an exclusive slice, transferring needs any.** So whoever has a shared slice can use a socket and cannot replace it.
* A program has at most 64 sockets at once, listeners included.

| Function | Does |
| --- | --- |
| `net::socket()` | a new owned buffer of one byte |
| `net::address(a, b, c, d)` | the address `a.b.c.d` as a `u32` |
| `net::listen(socket, address, port)` | listens there. Port 0 lets the host choose. `count` is the port |
| `net::connect(socket, address, port)` | begins a connection. `Again` means that it is on its way: wait for room to send, and call it again with the same cell to ask how it ended |
| `net::accept(listener, socket)` | the next connection, into another cell |
| `net::receive(socket, buffer)` | the bytes that are there, at most the buffer |
| `net::send(socket, bytes)` | as many as the host takes, from the start |
| `net::close(socket)` | closes it. The cell is free again |
| `net::readable(socket, until)`, `net::writable(socket, until)` | waits for one socket |
| `net::wait(sockets, until)` | waits for several, see [below](#waiting) |
| `net::now()`, `net::deadline(milliseconds)` | the clock in nanoseconds, and a time that far ahead, at most the largest `u64` |
| `connect_until`, `accept_until`, `receive_until` | the same with a time until when, and wait where the others say `Again` |
| `net::send_until(socket, bytes, until)` | sends all of the bytes, or as many as it can until then |

All but the first two and the clock give a `net::Result { count: u64, status: Status }`:

| Status | Means |
| --- | --- |
| `Ok` | it is done. `count` is the port or how many bytes moved, and otherwise 0 |
| `End` | `receive` only: the other side sends no more |
| `Again` | nothing can be done now without waiting |
| `Closed` | the other side is gone, or the connection was reset |
| `Expired` | the time passed first, or the host gave up on a connection |
| `Refused` | nobody listens there |
| `InUse` | the address has another socket |
| `Exhausted` | no room for one more socket, among the 64 or in the host, or no memory for a wait |
| `Missing` | the cell has no socket. For `wait`: no byte asks |
| `Busy` | the cell has one already |
| `Invalid` | the slice is empty, or its buffer cannot hold sockets |
| `Failed` | anything else, such as a missing right |

Every one of them is a value that the program goes on with. None is a trap, no number of the host's error is visible, and a lost connection sends no signal. An empty slice to send or receive moves nothing and is `Ok`.

`Exhausted` leaves the listener as it was, and the connection that was not taken still waits in the host's queue. On macOS it can be lost if another process takes the last file of the whole system in that very moment. So a server that gets it should accept nothing for a moment, as server.ery does, and not turn in its loop. `Exhausted` from `net::wait` means that the host has no memory to wait for that many. No byte says anything then, so server.ery pauses in a wait for one socket, asks each for what it wants without waiting, and goes on.

## Waiting

`net::wait(sockets, until)` takes an exclusive slice in which each byte with a socket says what it waits for: bit 0, the value 1, for something to receive or accept, and bit 1, the value 2, for room to send. Bytes without a socket and bytes with neither bit are left alone.

With `Ok` and `Expired`, each byte that asked holds those of its bits for which there is an answer, so 0 where there is none, and `count` is how many are not 0. After an error or the end of a connection a byte has all its bits, and the next transfer says which. With any other status nothing was written. Time does not run backwards, and a time that has passed only looks.

One wait costs one system call, however many sockets ask. Nothing allocates.

## HTTP

`std::http` reads and writes bytes and does no transfers.

`http::parse(bytes)` looks at the bytes received so far and gives a `Request`:

| Status | Means | Answer |
| --- | --- | --- |
| `Ok` | the whole head is there | |
| `Partial` | it is not, and what is there is no error yet. Receive more and parse again | |
| `Invalid` | it is no request | 400 |
| `Large` | the head is over 8,192 bytes or has over 64 fields | 431 |
| `Coding` | the body has a transfer coding, which is not implemented | 501 |
| `Version` | the major version is not 1, or the minor one is over 1 | 505 |

With `Ok`, `target..target_end` is the target in the bytes, `head` the length of the head, `body` that of the body after it, `close` whether the connection ends after the answer, and `method` one of the names of `http::Method` or `Other`. `code_of` gives the code in the last column.

It is strict, so that two readers of one connection cannot disagree about where a request ends:

* lines end with CR LF and nothing else, and a field has no blank before its colon and no folded line;
* exactly one `Host` in HTTP/1.1, and at most one in 1.0;
* at most one `Content-Length`, of 1 to 18 digits, and never beside a `Transfer-Encoding`;
* no byte of a control character in a value, and only bytes of a token in a method and a name;
* a target begins with `/`, or is `*` for `OPTIONS`. The absolute form is `Invalid`.

`http::respond(buffer, code, extra, body, head, close)` writes a whole answer with its `Content-Length`. `extra` are fields of the program, each with its line end, and are copied as they are, so nothing that a client sent may go there unchecked. With `head` the body is left out and its length stays. The codes 204 and 304 have neither, whatever `body` is. If the buffer is too short, the status is `Large` and nothing in the buffer is an answer.

Each call of `parse` reads from the start, so a head that comes byte by byte is read as often. The limit of 8,192 bytes bounds that. A chunked body, `Expect`, percent escapes, HTTP/2 and TLS are not implemented.

## Permission

`inspect --schema 8` lists `clock`, `connect` and `listen` where `main` can reach them.

| Command | A program that imports `std::net` |
| --- | --- |
| `run FILE --json`, `run FILE --app` | refused, E017 |
| `run FILE --app --allow-net [-- arguments]` | runs |
| `build ...` without `--app --allow-net` | refused, E017 |
| `build ... --app --allow-net --out PATH` | builds |

The program is refused if it imports the module, whether or not it gets to a call. `--allow-net` stands after `--app`, once, before or after `--allow-files`. It lets a program listen at and connect to every address that its process may. `std::http` needs no permission.

In the interpreter an operation costs one unit, and one more for each 8 bytes, or part of them, that are offered. Waiting costs no more than that. The [budget](semantics.md#termination-and-interpreter-budget) so ends a server after some requests, and built programs have none.

## Not provided

Names of hosts, IPv6, datagrams, other kinds of sockets, options of sockets, closing one direction, the address of the other side, TLS, the time of day and threads.
