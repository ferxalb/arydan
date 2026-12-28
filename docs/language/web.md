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

A model is a struct with `ok: Bool` whose other fields are numbers, `Bool` or `Text` (E246). `ok` is true if the body is one JSON object that has every field once, with a value that the type of the field holds, and nothing else. What it reads is decided when the program is compiled. `json.decode(Model, bytes)` of `use json` does the same for other bytes. **Nested objects, arrays and values that may be missing have no model yet.** `std::json` reads them by hand.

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
| `app.listen(port)` | serves until SIGINT or SIGTERM |
| `app.listen_tls(port, identity, password)` | the same over TLS, with a PKCS #12 identity as [`std::netx`](network.md#many-connections) takes it |

Without other limits there are 48 connections, each with 8,192 bytes for a request and 8,192 for a response. All of that memory is taken once, before the first connection. A request that is too long is 413 or 431, a malformed one 400, and a response that is too long 500. A client that sends or reads nothing for five seconds loses its place. More clients than places wait for one. After a signal no connection is accepted, requests that have begun are answered, and the program ends with status 0.

**One request is answered at a time, and a trap in a handler ends the server**, as it ends every program. Check what a client sends before you compute with it, and let a supervisor start the program again. Bodies are not streamed. `std::netx` is not there for native code on Linux, where these programs are built with `--release`, by way of C.
