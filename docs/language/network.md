# Sockets, the clock and HTTP

| Module | Gives | Engines |
| --- | --- | --- |
| `std::net` | TCP over IPv4 for up to 64 sockets, which belong to bytes of a buffer, and a monotonic clock | all |
| [`std::netx`](#many-connections) | TCP over IPv4 and IPv6 for up to 4,096 sockets, names of hosts and TLS | interpreter, C backend, and native for macOS on x86_64 and arm64. `x86_64-linux` refuses it with E504 |
| [`std::http`](#http) | the text of HTTP/1.1. It does no transfers | all |
| [`std::web`](#web) | routes, parameters and answers in JSON over `std::http` | all |

As with [files](files.md), nothing else of the host has a form in the language. No operation of `std::net` waits unless it is given a time until when. Up to [HTTP](#http), this page is about `std::net`.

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

[examples/system/server.ery](../../examples/system/server.ery) is a server for up to 63 connections with one loop. All four modules are written in Erydan ([net](../../compiler/std/net.ery), [http](../../compiler/std/http.ery), [netx](../../compiler/std/netx.ery), [web](../../compiler/std/web.ery)).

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

### A request at once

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

### Answers

`http::respond(buffer, code, extra, body, head, close)` writes a whole answer with its `Content-Length`. `extra` are fields of the program, each with its line end, and are copied as they are, so nothing that a client sent may go there unchecked. With `head` the body is left out and its length stays. The codes 204 and 304 have neither, whatever `body` is. If the buffer is too short, the status is `Large` and nothing in the buffer is an answer.

`respond_json(buffer, code, body, head, close)` is the same with a `Content-Type` for JSON. For an answer that is made in parts there are:

| Function | Writes |
| --- | --- |
| `http::write_head(buffer, code, extra, length, close)` | the head of a body of `length` bytes, which the program sends itself |
| `http::write_chunked_head(buffer, code, extra, close)` | the head of a chunked body |
| `http::write_chunk(buffer, bytes)` | one chunk. No bytes give nothing, since an empty chunk is the end |
| `http::write_chunk_end(buffer)` | the end of a chunked body |

### A request in parts

Each call of `parse` reads from the start, so a head that comes byte by byte is read as often. The limit of 8,192 bytes bounds that. A `StreamParser` keeps its place and reads each byte once:

```erydan
import std::http

fn main() {
    let bytes = b"GET /users/7?full=1 HTTP/1.1\r\nHost: a\r\n\r\n"
    let mut p = http::parser_new()
    p = http::parse_step(p, bytes[..10])
    if p.status != http::Status::Partial { return 1 }
    p = http::parse_step(p, bytes)
    if p.status != http::Status::Ok { return 2 }
    let request = http::parsed_request(p)
    let path = http::path_of(request, bytes)
    if !http::route_match(bytes[path.start..path.end], b"/users/:id") { return 3 }
    0
}
```

Every call gets all bytes of the request so far, from its start. The rules and statuses are those of `parse`. `parse_step` refuses a transfer coding as `parse` does. `parse_stream_step` accepts `chunked` alone, and then `p.chunked` is true and the body starts at `head`.

`http::chunk_new(limit)` and `http::chunk_next(state, bytes)` read such a body. `bytes` is the body so far, from its start, and `limit` the most bytes of content:

| `status` | Means |
| --- | --- |
| `Data` | `data_start..data_end` is content. Call again with the state |
| `NeedMore` | receive more and call again |
| `Done` | the body ends at `cursor` |
| `Invalid`, `Large` | it is no chunked body, or it is over a limit. Fields after the last chunk are skipped, up to 8,192 bytes |

### Parts of a request

These give a `Span { start: u64, end: u64, ok: bool }`, with positions in the bytes that they were given:

| Function | Finds |
| --- | --- |
| `http::find_header(bytes, head, name)` | the value of the first field of that name, which is written in lower case |
| `http::path_of(request, bytes)`, `http::query_of(request, bytes)` | the target before `?`, and after it |
| `http::query_param(bytes, query, key)` | the value of a key in the span of a query |
| `http::route_param(path, pattern, index)` | the part of the path at the parameter with that number, from 0 |

`http::route_match(path, pattern)` says whether a path has the form of a pattern, in which `:name` stands for one part that is not empty.

Percent escapes are not decoded in any of them. `Expect` and HTTP/2 are not implemented.

## Web

`std::web` puts these together for a server. `web::context(request, bytes, id)` makes a `Context` from a request and a number for it, and the functions take that and the same bytes:

| Function | Does |
| --- | --- |
| `web::is_route(context, bytes, method, pattern)`, `web::path_is(context, bytes, pattern)` | asks for a route, with and without the method |
| `web::param(context, bytes, pattern, index)`, `web::query(context, bytes, key)`, `web::header(context, bytes, name)` | finds a part, as a `Span` in `bytes` |
| `web::is_json_content(context, bytes)` | whether the type of the body begins with `application/json` |
| `web::send_json(buffer, context, code, body)`, `web::send_text(…)` | writes an answer into the buffer |
| `web::send_error(buffer, context, code, message)` | writes `{"error":message,"status":code}`. `Large` if that is over 256 bytes |
| `web::send_allow(buffer, context, methods)` | writes a 405 with `Allow` |
| `web::send_parse_error(buffer, status)` | writes the answer to a request that `std::http` refused, and closes |

In spite of its name, `send_` sends nothing. It fills a buffer like `http::respond` and gives the same `Response`. All but the last add `X-Request-Id` with the number and `X-Content-Type-Options: nosniff`. `methods` is copied as it is, so nothing that a client sent may go there.


## Permission

`inspect --schema 8` lists `clock`, `connect` and `listen` where `main` can reach them.

| Command | A program that imports `std::net` or `std::netx` |
| --- | --- |
| `run FILE --json`, `run FILE --app` | refused, E017 |
| `run FILE --app --allow-net [-- arguments]` | runs |
| `build ...` without `--app --allow-net` | refused, E017 |
| `build ... --app --allow-net --out PATH` | builds |

The program is refused if it imports the module, whether or not it gets to a call. `--allow-net` stands after `--app`, once, before or after `--allow-files`. It lets a program listen at and connect to every address that its process may. `std::http` and `std::web` need no permission.

In the interpreter an operation costs one unit, and one more for each 8 bytes, or part of them, that are offered. Waiting costs no more than that. The [budget](semantics.md#termination-and-interpreter-budget) so ends a server after some requests, and built programs have none.

## Many connections

`std::netx` is for servers and clients that need more than `std::net` has. A socket is a number, its **handle**, and not a byte of a buffer. The program closes it with `netx::close`. A handle that was closed is `Missing` from then on, also when its place has another socket. The end of a program and a trap close every socket. [examples/backend/api.ery](../../examples/backend/api.ery) is a server over HTTP and HTTPS.

```sh
erydan run program.ery --app --allow-net
erydan build program.ery --backend c --app --allow-net --out program
```

| Function | Does |
| --- | --- |
| `netx::listen(host, port, flags)`, `netx::listen_tls(host, port)` | listens. `count` is the handle |
| `netx::connect(host, port, flags)`, `netx::connect_tls(host, port, insecure)` | begins a connection. `count` is the handle, and `connect_status` says how it goes |
| `netx::accept(listener, flags)` | the next connection. `count` is its handle |
| `netx::recv(handle, buffer)`, `netx::send(handle, bytes)` | moves what it can without waiting |
| `netx::close(handle)`, `netx::shutdown_write(handle)` | closes it, or only the direction out |
| `netx::watch(handle, mask)` | what a wait looks for: `watch_none()`, `watch_read()`, `watch_write()` or `watch_rw()` |
| `netx::wait(until, events)` | waits for all that are watched. `count` is how many events there are |
| `netx::event_handle(events, index)`, `netx::event_mask(events, index)` | which socket, and what: `ev_read()`, `ev_write()`, `ev_error()`, `ev_shutdown()`, `ev_cancel()` |
| `netx::connect_until`, `handshake_until`, `recv_until`, `send_all_until` | the same with a time until when, for a program with one connection at a time |
| `netx::resolve(host, buffer)` | writes the first address of a name as text. `count` is its length |
| `netx::port(handle)`, `is_ipv6(handle)`, `is_tls(handle)`, `pending_bytes(handle)` | asks about a socket |
| `netx::live_count()`, `netx::capacity()` | how many sockets there are, and the most there can be |
| `netx::now()`, `netx::deadline(milliseconds)` | the clock, as in `std::net` |

* **Hosts.** A host is an address or a name, as bytes. `b"::"`, or none for `listen`, means every address of the machine over IPv6 and IPv4. The flags `flag_ipv4()` and `flag_ipv6()` allow one of the two.
* **A name can have a deadline.** On macOS, `resolve`, `connect`, and `connect_until` use asynchronous `DNSServiceGetAddrInfo` with `kDNSServiceFlagsTimeout` and `kDNSServiceFlagsReturnIntermediates`, cooperative cancellation, and a 5 s default timeout when no caller deadline is set. `connect_until` passes its deadline via `set_connect_deadline` (`NETX_CTL` cmd 17). On Linux, `getaddrinfo` is used and deadlines are checked before and after lookup.
* **Events.** A new socket is watched for reading, and one that is connecting for writing. An event takes 8 bytes of the buffer, and one wait gives at most 128. `Again` from a wait means to wait again.
* **`Again` from a transfer** has in `count` what to watch for, where the socket knows it. With TLS a `recv` may have to write first.
* **The end.** After `enable_signals()` SIGINT and SIGTERM do not end the program. A wait gives `ev_shutdown()` instead, with the handle 0. `cancel_all()` wakes a wait with `ev_cancel()`, `cancel(handle)` makes every later transfer of that socket `Closed`, and `shutdown_requested()` asks without waiting.
* **Backpressure.** `set_high_water(handle, bytes)` (clamped to `[4096, 16777216]`) limits writes using `pending_bytes` (`SO_NWRITE` on macOS, `TIOCOUTQ` on Linux), returning `Again` with write-readiness (`2`) when queued bytes reach the limit. The system is asked only when what was written since the last answer could reach it, and before every write with TLS. The limit holds either way, preserving in-flight TLS record flushes, and setting `SO_SNDBUF` to align kernel readiness.

The statuses are those of `std::net` by name, with the same meaning. Their numbers differ, so compare them by name.

### TLS

TLS is that of the system. On macOS it is always there. On Linux it is only in programs built with the C backend, if OpenSSL was found when Erydan was configured, and never in the interpreter. Without it every operation of TLS is `Failed`, and a listener with TLS is `Invalid`.

* A client requires TLS 1.2, a certificate that the system trusts and the name of the host in it. `insecure`, or `flag_insecure()`, turns both checks off and is for tests only.
* `netx::tls_set_ca(certificate)` trusts one certificate, as PEM or DER, for the connections after it. `netx::tls_reset_ca()` goes back to the system's.
* `netx::tls_set_identity(bytes, password)` gives a server its certificate and key as PKCS#12. It comes before the listener, which is `Invalid` without it. From macOS 15 on, `kSecImportToMemoryOnly` keeps the key strictly in process memory. On older macOS versions where `kSecImportToMemoryOnly` is unavailable, `tls_set_identity` fails closed (`Failed`) rather than persisting private keys into the user's login keychain. On OpenSSL builds, the temporary password buffer is wiped with `OPENSSL_cleanse` after import.
* `netx::set_timeout_ms`, `netx::supervise`, `netx::worker_id`, `netx::set_stream_bits`, and `netx::stream_bits` map to `NETX_CTL` commands `18..22` for supervised workers and streaming framing state without changing EryIR or the native witness. The interpreter rejects `supervise` with `workers > 1` (`Failed`) so the driver never forks.
* After a connection is made or accepted, `netx::tls_handshake(handle)` goes on with the handshake until it is no longer `Again`. `netx::tls_shutdown(handle)` ends TLS before `close`.

All of these take bytes and read no file. What the checks are and who is trusted is in the [security model](../security-model.md#scalable-sockets-and-tls-stdnetx).

## Not provided

By no module: datagrams, other kinds of sockets, options of sockets, the address of the other side, the time of day and threads. `std::net` also has no names of hosts, no IPv6, no TLS and no closing of one direction, which `std::netx` has.
