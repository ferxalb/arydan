# ADR 033 · Accepted

Erydan has a second spelling, the [2026 edition](../language/edition.md), and commands for [projects](../projects.md). Both editions are read by one parser and end in the same EryIR.

## Context

Classic asks a newcomer for braces, `let`, `cast` and byte literals before the first program prints a line. Existing sources and their contracts must keep their meaning.

## Decision

* **One frontend.** The edition is a property of a module that the lexer and parser ask for. There is no translation to Classic and no second compiler. What the edition adds is lowered to operations that EryIR had already, so the validator, the interpreter, the backends and the witness did not change.
* **The edition is stated or seen, never guessed inside of a file.** A project states it. A file by itself shows it with its first words, which no Classic file can begin with. The commands for tools stay with Classic.
* **Text is an owned buffer.** Interpolation measures its pieces, makes one buffer of that size and fills it. A literal is static bytes. Neither needs a new kind of value at run time. That text is UTF-8 is a fact of the frontend alone. To the validator it is bytes, whose memory safety does not depend on it.
* **Routes and models are read by the compiler.** A handler is called directly and a model becomes reads of its fields. This costs routes that are made at run time, and needs neither reflection nor pointers to functions.
* **The project tools are Erydan where they decide and C where they touch the host.** The reader of ery.toml and the formatter are parts written in Erydan. Files, processes and the wording of errors are C.
* **The formatter is not trusted.** The driver compares the tokens before and after by itself.
* **Builds are named by the digest of everything they depend on.** Times of files say nothing. The program is always checked again, so a kept result never stands in for the validator.

## Consequences

* An application in one language can still be read by a tool that knows only Classic, module by module.
* `Text` that is made at run time cannot be in a WebAssembly module until its emitter has owned buffers.
* A trap in a handler ends the server, since traps are not values.
* Names of the library are taken in the new edition: a file `json.ery` cannot be reached there.
