# Backend contract

emit_c receives an opaque validated program and a caller-owned stream. It returns false on emission failure. The caller checks close before invoking the toolchain. Numeric function, register, slot, region and block names, fixed templates and decimal UINT64_C literals keep user spellings out of C. One statement per computation sequences all potentially trapping operations. Operands are already materialized. Every scalar is a uint64_t, with bool as 0 or 1, and every local is zero-initialized. Checks precede the operation: `UINT64_MAX - a < b` for addition, `a < b` for subtraction, `b != 0 && a > UINT64_MAX / b` for multiplication, `b == 0` for division and remainder, `i >= n` before an element access and `low > high || high > n` before a slice forms a pointer. A failed check prints its code and half-open span, then exits 1. Blocks become labels and `goto`, never iteration statements, so a C17 compiler may not assume that a loop terminates.

## Storage

A storage register is a pointer and an element count. Views are pointers to const. No pointer is declared `restrict`. A fixed array is a local C array, of one element when its extent is zero, cleared with `memset` at ARRAY and filled with `memcpy` at COPY. Pointers are formed only inside an array or allocation or one past its end.

A program with a region also carries a small runtime: a stack of at most 4,096 live allocations, `ery_alloc`, which checks the element budget and record count before `calloc`, and `ery_release`, which frees down to a mark. REGION_ENTER saves the mark and REGION_EXIT releases to it. Zero-length buffers share one static object, so no arithmetic is done on a null pointer. The byte count cannot overflow because the budget bounds the element count first. Every trap releases all regions before exiting. `ERY_ALLOC` and `ERY_FREE` may be predefined, which the tests use to count releases and fail allocations.

## Driver

On native POSIX builds the driver creates a private sibling directory, switches the child into it and uses execve with the configured compiler path, the arguments `-std=c17`, `-O2` or `-O0`, and fixed file names, and a limited environment. The compiler and its children inherit the write end of a pipe, so the wait wakes as soon as the last of them exits. The child is still checked at least every 10 ms, and without the pipe the checks back off from 50 us to 10 ms. After 30 seconds of monotonic time, kill the process group and reap. Publish by hard link to a fresh path on the same filesystem. Clean known scratch files on return. Unavailable hard links, tool failures and existing destinations fail closed. With `--json` a successful build prints the [build record](../../schemas/build.v1.json), which names the flags. Compiler startup, SDK lookup and tool diagnostics remain host-dependent.

The generated hosted main invokes the entry, prints the full result with PRIu64 and a newline, then returns 0 on successful printing. No public Erydan ABI or external runtime library.

Future backend contracts take validated EryIR, an explicit target descriptor and output sink. Object emission and artifact validation are separate gates. Compare candidate backends on matched trap cases and cold builds before adoption. No native encoder exists.
