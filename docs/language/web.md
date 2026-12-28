# Web applications

`use web` is for a server in the [2026 edition](edition.md). It stands on `std::http`, `std::json` and [`std::netx`](network.md#many-connections), and is written in Erydan.

```erydan
use web

struct User
    ok: Bool
    name: Text
    age: Byte
end

def home(req)
    web.text("Hello, Erydan!")
end

def show(req)
    id = req.param("id")
    web.json(id: id, page: req.query("page"))
end

def create(req)
    user = req.json(User)
    if not user.ok
        return web.error(422, "not a user")
    end
    web.json(201, name: user.name, age: user.age)
end

def guard(req)
    if req.has_header("Authorization") or req.method() == "GET"
        return web.next()
    end
    web.error(401, "who are you?")
end

def stamp(res)
    res.header("X-Served-By", "erydan")
end

def main()
    app = web.server()
    app.before(guard)
    app.after(stamp)
    app.get("/", home)
    app.get("/users/:id", show)
    app.post("/users", create)
    app.listen(8080)
end
```

It needs [permission for the network](network.md#permission): `ery run server.ery --allow-net`, or `network = true` in the project. [examples/edition/api.ery](../../examples/edition/api.ery) is a longer one.

## Routes

`get`, `post`, `put`, `delete` and `patch` take a pattern and a handler. A pattern is a literal, `:name` stands for one part of the path that is not empty, and there are at most 48 routes. The first one that fits is taken. **Routes are read when the program is compiled**: a pattern that cannot be one, a handler that does not exist and a route after `listen` are E245, and a request leads to a direct call of its handler. There is no table of handlers at run time.

A path that no route has is answered with 404, a method that its routes do not have with 405 and `Allow`. HEAD is answered like GET without a body.

| Hook | Gets | Gives |
| --- | --- | --- |
| `app.before(f)` | the request | `web.next()` to go on, or a response instead of the handler's |
| `app.after(f)` | the response | the response that is sent |
| `app.missing(f)` | the request that has no route | a response in place of 404 |

## Requests

| | Gives |
| --- | --- |
| `req.method()`, `req.path()` | text |
| `req.param("id")` | the part of the path, decoded |
| `req.query("q")`, `req.header("Accept")` | text, empty if it is not there. `has_query` and `has_header` tell |
| `req.body()`, `req.is_text()`, `req.text()` | the bytes, whether they are UTF-8, and the bytes as text |
| `req.json(Model)` | the body as a struct |
| `req.json_diagnose(Model)` | diagnostic struct (`ok`, `code`, `index`, `path`) describing the first failure |
| `json.decode(Model, bytes)`, `json.diagnose(Model, bytes)`, `json.encode(value)` | decode, diagnose, or serialize a typed model |

A model is a struct with `ok: Bool` whose fields may be numbers, `Bool`, `Text`, nested model structs, optional/nullable fields (`T?`), or bounded typed lists (`List[T]` or `List[T, N]`). Optional fields expose `present`, `is_null`, `missing`, and `value`, explicitly distinguishing absent keys from `null`. Lists expose `.len` and `.get(index)`. Objects are validated strictly at compile-time-generated call sites: valid UTF-8, valid JSON escapes, depth at most 16, input/output at most 65,536 bytes, at most 64 keys per object, and deterministic rejection of duplicate decoded keys (including escaped forms). `json.encode(value)` omits `missing` optional fields and emits `null` for `is_null` fields so decode/encode round trips preserve state. `json.diagnose` returns error codes (`1` invalid JSON, `2` invalid UTF-8, `3` invalid escape, `4` duplicate key, `7` type mismatch, `9` limit exceeded, `10` depth exceeded) with field path and array index.

## Responses

| | Answers with |
| --- | --- |
| `web.text(t)`, `web.html(t)`, `web.bytes(b)` | 200 and this content |
| `web.json(name: value, ...)` | 200 and an object. With a number first, that status. Text is escaped |
| `web.status(204)` | a status without content |
| `web.error(422, "why")` | a status and `{"error":"why"}` |
| `web.redirect("/login")` | 303 to another place |
| `res.header(name, value)` | the response with one more field. A line break in it stops the program (E407) |

Requests and responses are values, so a handler can be tested without a server:

```erydan
use web

def hello(req: web.Request)
    web.text("Hello, {req.param("name")}!")
end

test "says hello"
    req = web.request_for("/hello/:name", "GET", "/hello/Ada", "")
    res = hello(move(req))
    assert res.code == 200
    assert res.content() == "Hello, Ada!"
end
```

`web.request(method, target, body)` is the same without a pattern. Neither needs the network, so the same functions can stand behind another host.

## The server

| | |
| --- | --- |
| `web.server()` | listens on this host only |
| `web.public_server()` | listens on every interface |
| `web.server_with(public, connections, input, output)` | with limits of its own |
| `app.workers(n)` | opts in to bounded POSIX process supervision (`1` default, max `64`) |
| `app.connections(n)` | sets the global connection target across workers (active buffer pool is bounded per worker) |
| `app.timeout(ms)` | sets idle/drain timeout in milliseconds (drain clamped to `[1000, 10000]`) |
| `app.max_body(bytes)` | sets the maximum request body size for streaming routes (default 16 MiB) |
| `app.get_stream(p, f)`, `app.post_stream(p, f)`, `app.put_stream(p, f)` | registers a streaming handler `def f(req, stream)` |
| `app.listen(port)` | serves until SIGINT or SIGTERM |
| `app.listen_tls(port, identity, password)` | the same over TLS, with a PKCS #12 identity as [`std::netx`](network.md#many-connections) takes it |

## Streaming requests and responses

Streaming handlers receive `(req, stream)` without buffering the entire body or response in memory. Reuse a caller-owned bounded buffer (for example 4 KiB) with `stream.read(buf)`, which returns `{ count, status }` (`0` Ok, `1` Done, `2` TooLarge, `3` Invalid, `4` Expired, `5` Closed) for both `Content-Length` and chunked request bodies. Responses stream via `stream.begin_sized(code, content_type, length)` or `stream.begin(code, content_type)` (chunked), `stream.write(chunk)`, and `stream.finish()`. `stream.is_chunked()` and `stream.total_bytes()` report framing and transferred byte count. `web.stream_from(bytes, max_body)` constructs an in-memory stream for tests. See [examples/edition/storage.ery](../../examples/edition/storage.ery).

## Single-worker and supervised concurrency

Without other limits there are 48 connections (default `workers = 1`), each with 8,192 bytes for a request and 8,192 for a response. Connection limits configured via `app.connections(n)` represent the global target divided across workers (`ceil(n / workers)` up to 1,024 per worker); each worker allocates a decoupled active-buffer pool bounded to stay within Erydan's per-process heap limit (`HEAP_CELLS`). A request that is too long is 413 or 431, a malformed one 400, and a response that is too long 500. A client that sends or reads nothing for the timeout loses its place.

With `app.workers(n)` where `n > 1`, a POSIX pre-fork supervisor binds the listener once and forks `n` independent worker processes before initializing TLS (`Security.framework`/`CoreFoundation`) or event loops (`kqueue`/`epoll`). Each worker owns independent `std::netx` state, memory, event loop, and TLS context, and monitors a non-blocking control pipe so workers exit automatically if the supervisor dies unexpectedly. Application state is **process-local** and never shared between workers. A handler trap kills only that worker process, never the entire supervised service: the supervisor logs the worker exit status/signal, applies exponential backoff (`100 ms` to `2,000 ms`), and restarts up to 5 times per 10-second window before stopping with a non-zero status to prevent restart loops. **In-flight requests on a crashing worker do not survive worker death.** On `SIGINT` or `SIGTERM`, the supervisor stops accepting new connections, signals workers over their control pipes and `SIGTERM`, waits up to the bounded drain deadline, kills stragglers, reaps all children, and exits cleanly with status 0. `std::netx` is not available for native code on `x86_64-linux`, where these programs must be built with `--backend c`.
