# Backend contract

emit_c receives an opaque validated program and a caller-owned stream. It returns false on emission failure. The caller checks close before invoking the toolchain. Numeric function, register, slot, region and block names, fixed templates and decimal UINT64_C literals keep user spellings out of C. One statement per computation sequences all potentially trapping operations. Operands are already materialized. Every scalar register is a uint64_t in the canonical form of [EryIR](ir.md), with bool as 0 or 1, and every local is zero-initialized. Checks precede the operation, for u64: `UINT64_MAX - a < b` for addition, `a < b` for subtraction, `b != 0 && a > UINT64_MAX / b` for multiplication, `b == 0` for division and remainder, `i >= n` before an element access and `low > high || high > n` before a slice forms a pointer. A failed check prints its code and half-open span, then exits 1. Blocks become labels and `goto`, never iteration statements, so a C17 compiler may not assume that a loop terminates.

## Typed arithmetic

All arithmetic is unsigned uint64_t arithmetic, which C defines for every value, so neither signed overflow nor the promotion of narrow C types can occur. A narrow result `r` of addition, subtraction or negation is in range when `r + sign`, taken modulo 2^64, does not exceed the type's mask, where `sign` is half the range of a signed type and 0 for an unsigned one. u64 and i64 have their own overflow tests. Signed multiplication, division and remainder work on magnitudes, and the sign is applied afterwards. A shift checks its count before shifting by it, a left shift checks that shifting back recovers the operand, and a signed right shift complements a negative value around an unsigned shift. Wrapping results are masked and sign-extended. A conversion checks the range of its source value before it is copied. A conversion to an enum calls a generated `switch` over the discriminants. No intrinsic or compiler extension is used.

## Types

A struct is a `typedef struct` named by declaration number, with fields named by position, so no user spelling appears. Eight-byte members carry `_Alignas(8)`, which gives every host the alignment of [layout](../language/memory.md#layout), and `_Static_assert` checks size, alignment and every offset against it. Signed members and elements are held in unsigned C types of the same width, so no conversion depends on the implementation. Structs are assigned, passed and returned by value. Elements have their own width in fixed arrays and buffers.

An owned buffer in a struct is an `ery_own`: an address and a `uint64_t` length, each aligned to 8 bytes, so it takes 16 bytes on every host. The address has type `void *` and is converted to a pointer to the element type at each access. It is only ever an address of storage that was allocated for that element type.

A program that uses none of the types added after `u64` and `bool` produces the same C as it did before them. A function that returns nothing is a C `void` function and its call an expression statement.

## Storage

A storage register is a pointer and an element count. Views are pointers to const. Loans and owned buffers are plain pointers, and SLICE and BORROW emit the same check and arithmetic. No pointer is declared `restrict`, although EryIR would allow it for a loan: the output must not depend on that proof. A fixed array is a local C array, of one element when its extent is zero, cleared with `memset` at ARRAY and filled with `memcpy` at COPY. Pointers are formed only inside an array or allocation or one past its end.

A program with a region also carries a small runtime: a stack of at most 4,096 live allocations, `ery_alloc`, or `ery_typed` for elements other than u64, which check the element budget and record count before `calloc`, and `ery_release`, which frees down to a mark. REGION_ENTER saves the mark and REGION_EXIT releases to it. Zero-length buffers share one static object, so no arithmetic is done on a null pointer. The byte count cannot overflow because the budget bounds the element count first. Every trap releases all regions before exiting. `ERY_ALLOC` and `ERY_FREE` may be predefined, which the tests use to count releases and fail allocations.

## Owned buffers

A program with a `HEAP` register carries the element budget and three functions of its own, `ery_new`, `ery_drop` and `ery_unwind`, and one array of pointers, `ery_root`. A program without one carries none of them and its C is unchanged. The region functions are present only if a region is. Both kinds then share one element count and their records are added for the allocation limit.

Every register that can own has one place in `ery_root` for each buffer it can own, in declaration order. The first places hold what is on its way from a RETURN to the caller, as many as the largest owner that a function returns has buffers. A place holds the address while the register owns the buffer and is null otherwise. A move copies the pointer and the count and hands the place on. The first owner's count becomes 0, so an access through it could only trap. A struct is copied by value and set to zero where it came from, and all its places are handed on. Functions cannot re-enter, so one place for each buffer of a register is enough.

EXTRACT and REPLACE become one assignment to a member. A REPLACE of something that owns releases the old buffers first, the last one first, and then hands on the places of the new ones. No struct is copied for either.

`ery_root` exists for traps. A trap must release what any pending function owns, and C has no other way to find it. Normal paths do not consult it to decide anything: DROP is emitted where EryIR has it and releases without a test for a moved buffer. `ery_unwind` walks the places once with `goto`, after releasing the regions, and only a trap calls it. An owned buffer without elements shares the static object of empty region buffers and has no place, and is counted all the same.

`ery_new` checks the budget and the record count before it allocates. It bounds the size once more in the call to `calloc`, because the C compiler cannot see that `ery_fail` does not return and would otherwise warn about a constant request that always traps.

## Standard streams

Only a program with a host operation carries `ery_read`, `ery_write` or both, and what they need of `errno.h`, `signal.h` and `unistd.h`, which makes its C need a POSIX host. They ask `read` or `write` again after an interruption and give a count, HOST_CLOSED for `EPIPE` on a write or HOST_FAILED, also for a write of nothing. `main` ignores SIGPIPE before it calls the entry. As an [application](../language/streams.md#applications) the hosted main returns the statuses 0 to 121 and prints nothing but a trap, on standard error. The C of a program without host operations that is no application is what it was.

## Arguments and files

access.c writes `ery_argument`, `ery_read_file` and `ery_create_file`, and what both of the last need, into a program that has the operation and into no other. `main` keeps `argc` and `argv` in two objects that only these read, and ignores SIGXFSZ. A name is copied to the stack while it is checked, with room for 255 bytes and a null, and opened with `O_NOFOLLOW`, `O_NONBLOCK`, `O_NOCTTY` and `O_CLOEXEC`. Every way out after that passes `ery_close`. The rules are those of the [language](../language/files.md), which the interpreter's driver and the native runtime follow in code of their own.

## Sockets and the clock

network.c writes the functions for sockets into a program that has such an operation and into no other, with a table of 64 places that holds a descriptor and the address of the byte it belongs to. The functions that release a buffer or a region ask that table first, and only in such a program. Waiting is `poll`, in steps of whole milliseconds rounded up, so a wait does not end before its time. Nothing is allocated for it. On macOS, where `poll` costs more with each socket, ready.c writes a second way for a wait on several: a kqueue that lasts between waits and is told only what changed. It gives the answers of `poll`, which is asked again after any failure of the queue, and also while many sockets are ready. The queue takes one descriptor and gives it back when they run out. Also on macOS a connection that was begun is asked for its error once it is ready, as a second `connect` there does not tell a refusal, and `accept` is called only if there is a descriptor, as it drops the connection otherwise. `-DERY_KQUEUE=0` for the C compiler leaves only `poll`. The rules are those of the [language](../language/network.md), which the interpreter's driver and the native runtime follow in code of their own. The C needs a POSIX host.

This backend makes no [library](../language/library.md). `--library` and `--object` are for the native one.

## Driver

On native POSIX builds the driver creates a private sibling directory, switches the child into it and uses execve with the configured compiler path, the arguments `-std=c17`, `-O2` or `-O0`, and fixed file names, and a limited environment. The compiler and its children inherit the write end of a pipe, so the wait wakes as soon as the last of them exits. The child is still checked at least every 10 ms, and without the pipe the checks back off from 50 us to 10 ms. After 30 seconds of monotonic time, kill the process group and reap. Known limitation: emitting a large multi-module program as one C translation unit can exceed this 30-second deadline (for example, the 95,881-line scaling workload produces 28.8 MB of C, which compiles in 25.6 s under Clang `-O0` and times out under GCC and Clang `-O2`); the deadline is intentionally kept as-is rather than widened to hide the single-unit scalability bottleneck. Publish by hard link to a fresh path on the same filesystem. Clean known scratch files on return. Unavailable hard links, tool failures and existing destinations fail closed. With `--json` a successful build prints the [build record](../../schemas/build.v1.json), which names the flags. Compiler startup, SDK lookup and tool diagnostics remain host-dependent.

A program of several files names the module in the trap line when it is not the root: `E401 start end m2`, where the number is the module's in EryIR and `inspect --schema 5`. The offsets are those of that module's source. The C carries only module numbers, never a name or a path. A program of one file is emitted as before.

`emit_c_part` writes C without a main, for the [parts of Erydan that are written in Erydan](../adr/031-erydan-in-erydan.md): the public functions of the root module as `erydan_NAME`, and the functions that they reach. A trap ends the process as in an application. No command uses it.

The generated hosted main invokes the entry, prints the full result with PRIu64 and a newline, then returns 0 on successful printing. No public Erydan ABI or external runtime library.

A backend takes validated EryIR, an explicit target and an output. Compare candidates on matched trap cases and cold builds before adoption.

## Experimental AMD64 leaf

`emit_x64_body` takes a validated Program and a caller-owned stream. It writes AT&T assembly for a single parameterless main with one return block. The caller supplies the text section and symbol. The result is in RAX under the System V AMD64 calling convention. Each definition gets a distinct caller-saved register, up to nine. There are no calls or stack slots.

Only u64 literals, wrapping addition, subtraction and multiplication, and binary AND, OR and XOR qualify. Unsupported programs return false before output. Discard output on a false return or a stream flush or close error.

It stays because include/erydan/ery.h has declared it since version 0.5. No command uses it, no witness checks its text and the native backend shares nothing with it. New code should call `emit_native`. Only a maintainer may withdraw it.

## The other backend

[Native backend](native.md) describes the emitter of machine code. It shares nothing with this one but EryIR.
