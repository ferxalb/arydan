# Authority and effects

The external effects of a program are its transfers on the [standard streams](streams.md), `stdin`, `stdout` and `stderr`, and its use of [arguments and files](files.md): `arguments`, `read_file` and `create_file`. There are no others. A trap is observable control flow. Running the compiler to read a file uses host authority outside the program.

`inspect FILE --json --schema 7` lists the effects that `main` can reach through calls, whether or not a run gets there. A program that imports `std::io` and calls nothing of it has none. The interpreter asks its caller for permission to have any (E015, E016). A built program has the streams and arguments of its process. Files are asked for once more when it is built, with [`--allow-files`](files.md#permission).

Not implemented: functions declare an upper bound on effects such as allocation, filesystem reads or clock access. Compute the union of direct actions, callees and cleanup to a fixed point over recursive groups. Reject unknown effects and any excess over declarations. A declaration grants no access by itself. Require an unforgeable, explicitly passed capability restricted to the resource and operation. Hosts supply roots and may narrow rights. Prevent duplication of exclusive grants and escape outside a loan. Tests can supply deterministic substitutes, as they do for the streams.

FFI must be opt-in per package and symbol with an ABI, ownership, aliasing, callback, unwind and effect contract. Treat native implementations as trusted for every host privilege they can reach. Default deny. Dynamic dispatch summaries and revocation remain open.
