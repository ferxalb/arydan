# Threat model

Treat source bytes, agent requests, caches, dependencies and future proof files as hostile. Today the trusted base includes the C compiler and standard library, OS, Erydan stages and CLI adapter. The interpreter executes loops under a fixed budget that also charges for zeroed and copied elements and for copied struct members. Native executables have no time budget and may run forever, so whoever runs one must enforce a deadline and resource limits. The root's path comes from a trusted caller. [Modules](#modules) are named by the source. Opening a FIFO or a slow mount can block before regular-file checks. Symlinks follow host rules. Do not expose the CLI as a filesystem service. Byte, term, instruction, block, slot, region, array, nesting, module, function and instance limits bound compiler work after input acquisition, without sandboxing the process.

## Modules

An `import` is hostile input that names a file. Only the driver opens it, and only as `name.ery` in the directory of the root, where `name` is an identifier: there is no separator, dot or parent directory to escape with. It opens relative to a descriptor of that directory without following a link, without blocking, accepts only a regular file whose entry is spelled exactly so with no other that differs only in case, and refuses a file that is already a source, identified by device and file number. At most 128 sources of at most 65,536 bytes are read. These checks read the directory and then open the file, so someone who can write the directory during a build can change which bytes are compiled, though not to a file outside it. Whoever can write it chooses the program in any case. The directory of the root is itself reached as the host resolves the path given.

The compiler library takes sources in memory and opens nothing. Instances are bounded in number and depth, and the validator bounds the functions active at once, which bounds the native stack depth that generated code can reach, though not the size of its frames.

Across modules the validator proves from EryIR alone that a call goes to a public function of an imported module and that imports form no cycle. These are rules of the language and not of memory safety: the callee is checked like any other function.

## Memory

The validator checks types, targets, reachability, definition-before-use, region balance, storage lifetime, the exclusivity of loans and the owner of every owned buffer, alone or in a struct, on every path, so EryIR that passes cannot use released or moved storage or a forged handle, release a buffer twice, lose one, let region storage leave its region, write through a read-only window, or give a callee an exclusive slice that overlaps another of its arguments or has elements of another type. Each large table records its room, the validator refuses a count beyond it, and every consumer must stay below the validated counts. It does not prove index or slice bounds. Those are checked at run time by the interpreter and by the emitted C, before any address is formed.

The type table is part of the hostile input of the validator: kinds, member ranges, field types, discriminants and names are checked, layout is recomputed rather than read, a field may refer only to an earlier declaration, and struct operands are read from a pool whose every index is checked. Arithmetic, shift counts, conversions and enum values are checked at run time. Padding is never read by any operation, so uninitialized bytes of a C struct cannot reach a result.

A running program holds at most 1,048,576 buffer elements (at most 8 MiB of elements) in at most 4,096 allocations, region buffers and owned buffers together, plus at most 4,096 fixed array elements and the struct values of its functions on the stack. A struct takes at most 8 bytes per scalar member and 16 per buffer, and a program has at most 16,384 such members across all struct registers and slots, so those values total at most 256 KiB. These bound the language's own storage. They do not bound process memory, stack limits imposed by the host, or time.

Ownership is decided twice. The parser follows moves in the source and emits every release as an instruction. The validator does not see the parser's conclusions: it recomputes from EryIR alone which registers own a buffer at each point and rejects any difference between two paths, a second release, a lost buffer and a use after a move. An error in the parser is therefore a rejected program (E301) and not a double free. The two engines do not decide lifetimes. They keep their own record of what is owned, which only a trap reads, to release it. That record is part of the trusted base: a fault in it could release a wrong pointer at a trap.

**Structs that own buffers** are whole or gone. No instruction takes one buffer out of a struct, so a register either owns all of them or none, and one bit describes it. The validator computes from the field table which types own something, where each buffer lies and what an instruction may do with it. The program carries no flag, count or table that claims any of this. An instruction that would copy such a struct, read an owning member out, build one from an owner that is already spent or name a buffer that the struct does not have is rejected.

**Loans of one storage** in one call are accepted only with a proof that they are disjoint, which rests on the instructions that compute the bounds and on nothing else ([rules](internals/ir.md#separation)). EryIR has no field in which a frontend could assert it. The proof uses that checked addition and subtraction trap instead of wrapping, so the wrapping operations are never taken apart. It is limited to 16 parts for each bound and eight arguments, so hostile input cannot make it expensive. It does not replace the bounds checks: a slice whose bounds are out of order or outside its storage traps before the call. If the rule accepted one overlap, two exclusive slices would alias in native code, which today costs correctness and not memory safety, since the emitted C carries no `restrict`.

Releasing a buffer does not clear it. The next allocation is zeroed by its maker, so a program never reads old elements, but they may remain in process memory until then. Do not rely on release to erase secrets.

Memory safety of a native program rests on the emitter and on the C compiler. Sanitized tests sample it. Nothing proves it. There is no leak detector on every host: release is checked by counting in tests.

## Inference

Inference reads hostile source. Its table is fixed for each module, it allocates nothing and does not recurse, and each constraint costs a few table steps, so its work is bounded by the module limits and the number of instances. A function with parameters without a type that turn out to be owners is read again, at most once for each of them, so at most nine times. An undecided or contradictory type is a diagnostic. The solver is not trusted for safety: it only fills in types that the validator then checks as if they had been written. An error in it could still assign a type or access the source did not imply, which the validator cannot see. Inspection versions 2 to 5 and diagnostics print identifiers from the sources and names of modules. They are ASCII letters, digits and underscores, so they need no escaping. Version 5 adds the SHA-256 of each source. It identifies the bytes compiled and is no signature.

## Hosts

Future hosts should preopen authorized roots, prevent symlink escapes, cap open files and run untrusted compilation in an isolated process. Initial proposed worker ceilings are 256 MiB memory, 5 CPU seconds, 10 wall seconds and 1 MiB output per request. Kill the process tree on timeout. Budget solver work separately per obligation and cap aggregate requests. Fail closed on resource failure.

Run native artifacts only in disposable isolated workers with no credentials, no network, read-only inputs, private scratch space, restricted syscalls and explicit capabilities. Never load untrusted native code into the compiler. Backend, linker, loader, ABI, hardware and FFI remain trusted wherever independent validation does not cover them. Verification additionally trusts the semantics, translation to obligations and proof checker. AI output is always untrusted. No telemetry, background downloads or provider integrations.

Only trusted callers may supply paths, working directories, build configuration and toolchain. The regular-file precheck can race replacement. The POSIX wait for the compiler is a practical 30 second timeout, with no CPU, temporary space or output quota. A tool that leaves the process group escapes it. Cleanup is best effort on tool failure and signals can leave private scratch directories. Run in externally limited workers. Even valid C output relies on compiler, linker, loader and runtime correctness. Untrusted FFI would require explicit contracts and authority checks. No native artifact verifier, sandbox or proof engine is included.

Hosted CI downloads its CMake release at run time. The workflow pins the file name and SHA-256 for each host and refuses a mismatch, unpacks outside the checkout and uses a token limited to reading the repository. The publisher and the runner image remain trusted.

The experimental AMD64 emitter selects instructions from fixed templates
and registers from a bounded table. Only numeric immediate values depend
on literal data. Its native test assembles fixed compiler fixtures and links
a trusted test caller using the configured toolchain. The emitter, assembler,
linker and calling convention are trusted. No machine verifier is provided.
