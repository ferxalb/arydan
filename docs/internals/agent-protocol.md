# Semantic services v1

[JSON schemas](../../schemas/) use draft 2020-12 and closed objects. Dispatch by kind and integer version. Reject unknown fields, duplicate keys, unsupported versions and invalid UTF-8. Validate semantic ranges separately, including u64 decimal ≤ 18446744073709551615 and span order within the actual file. Future adapters limit requests to 128 KiB and nesting depth 16 before allocation. Never silently truncate a query result.

Implemented check, inspect, run and diagnostic responses cover a single file or a root module and its local imports. Inspect v1 gives the resolved entry identity, identifier span, result type, atom count and external effects without a revision. Diagnostics include an empty repairs list; errors reported in an imported module use [diagnostic v2](../../schemas/diagnostic.v2.json) with a `module` field, while single-file and root diagnostics remain [v1](../../schemas/diagnostic.v1.json). A suggestion will be an untrusted proposal requiring independent approval and checks.

Inspect has six versions. Version 1 is what `inspect FILE --json` prints and has not changed. `inspect FILE --json --schema 2` prints [version 2](../../schemas/inspect.v2.json): every function in source order with its symbol, name span, parameters and result. Each parameter has its type, whether that type was inferred and its access: `copy` for a scalar, struct or enum, `shared` for a read-only slice, `exclusive` for a slice the function may write until it returns. A struct or enum is given by its declared name. Types are as decided, never as guessed, so a file with an undecided type yields a diagnostic instead.

`inspect FILE --json --schema 3` prints [version 3](../../schemas/inspect.v3.json). It has the form of version 2 and two additions: the access `move`, for a parameter that takes ownership of an owned buffer, and the results `T[]`, for a function that returns one, and `()`, for a function that returns nothing. Version 2 cannot state these signatures, so asking for it on such a file returns E013 and exit status 2.

`inspect FILE --json --schema 4` prints [version 4](../../schemas/inspect.v4.json), adding `returns.owned` and `move` on structs that own buffers. Version 3 cannot state an owning struct, so asking for it returns E013.

`inspect FILE --json --schema 5` prints [version 5](../../schemas/inspect.v5.json), adding `modules` in dependency order (each with `id`, `name`, `imports` and `sha256:` byte revision), per-function `module`, `name`, `public` and `specialized`, and module-qualified names for declared types. Multi-module programs and programs with generic specializations require version 5; asking for versions 2 to 4 returns E013. An unknown version is an invocation error (E012).

`inspect FILE --json --schema 6` prints [version 6](../../schemas/inspect.v6.json). It has the form of version 5. `effects` lists the [standard streams](../language/streams.md) that `main` can reach, a subset of `stderr`, `stdin` and `stdout` in that order, and a module of the library is named `std::io`. The versions before it cannot state a program that imports the library and return E013 for one, version 1 included.

`inspect FILE --json --schema 7` prints [version 7](../../schemas/inspect.v7.json). It has the form of version 6, and `effects` may also list `arguments`, `create_file` and `read_file`, before the streams. The versions before it return E013 for a program that imports `std::args` or `std::fs`. One that imports no other module of the library than `std::text` or `std::io` needs version 6.

`run FILE --json` answers a program that uses the streams with E015 and exit status 2, since its output would mix with the record, and one that uses arguments or files with E016. `run FILE --app` runs it and prints no JSON after the start, with [arguments](../language/files.md#permission) after `--`. `build --app --json` prints the [third form of the build record](../../schemas/build.v3.json), for either backend. With `--allow-files` it prints the [fourth](../../schemas/build.v4.json), which adds `permissions`.

A diagnostic in a module of the library has [version 3](../../schemas/diagnostic.v3.json), whose `module` is a name such as `std::text`.

## Future snapshot transactions

1. CLI, LSP and MCP bind to the same workspace service and authorized revision. A query selects a symbol, direct dependencies or reverse edges. Return symbols sorted by identity with declaration span, dependencies and SHA-256 of exact bytes between body braces. Reject absent or ambiguous targets and oversized responses.
2. Validate the edit schema and writer authority. Require the current baseRevision, one to sixteen replaceBody operations, unique resolved targets and matching expected body digests. Check all targets against the same snapshot. Reject overlaps and generated or read-only locations.
3. Parse each replacement as a complete expression, bounded to 4,096 characters and the general file budget. Render only inside the selected braces. Reparse staged source, compare the changed AST regions against the request and rerun all affected deterministic checks and required verification profiles. Reject scope expansion, conflicts or any failure.
4. Under a writer lock recheck revision and actual source bytes, including external changes. Publish the entire staged source snapshot by atomic compare-and-swap of the active revision pointer. Persist and sync staging before switching. Readers observe only complete snapshots. Refuse multi-file writes on adapters without atomic snapshot support. A failed transaction discards staging, leaves the old revision unchanged and publishes no indexes. Crash recovery follows the durable pointer.
5. Report the committed revision and refreshed observations. Undo submits a new guarded transaction. Agents never grant authority, waive checks or certify their own work.

Source bytes remain authoritative. EryIR, indexes, repairs, validation evidence and receipts are derived. No service, transaction engine or model SDK runs today.
