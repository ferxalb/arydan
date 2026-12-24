# Foreign interfaces

**Proposed.** Part of the [native platform design](README.md). This is the only way a program reaches anything outside itself, and it follows [authority and effects](../../language/effects.md): default deny, stated ownership, stated effects, passed capabilities.

## Descriptions

An interface description is data that states everything the compiler must know about a set of entries. The syntax below shows the content and is not final.

```text
interface linux.drm {
    handle Card: i32 release close

    layout CardResources size 64 {
        fb_ids:        address out u32 length count_fbs
        crtc_ids:      address out u32 length count_crtcs
        connector_ids: address out u32 length count_connectors
        encoder_ids:   address out u32 length count_encoders
        count_fbs: u32  count_crtcs: u32  count_connectors: u32  count_encoders: u32
        min_width: u32  max_width: u32    min_height: u32        max_height: u32
    }

    call resources = ioctl(0xA0, readwrite, CardResources)
        on card: Card
        effect display
        fails errno
}
```

An entry states:

| Item | Meaning |
| --- | --- |
| kind | system call, C function, Objective-C message or protocol message |
| name or number | per architecture where it differs |
| types | widths, signedness, layouts with size and offset of every member |
| direction | in, out or both, for each argument and each member |
| ownership | borrowed for the call, borrowed until a named event, consumed, returned owned, returned unowned |
| release | the entry that releases a handle, and whether it can fail |
| effect | display, window, device, file, clock and so on |
| thread | any, or the initial thread |
| failure | how it is reported: errno, status value, null, error object |

Descriptions ship with the compiler and are versioned. A program cannot add one in its first versions: a description is trusted code, and opening that to source files is a separate decision with its own opt in.

## In EryIR

One instruction, `FOREIGN`, names an entry of the program's interface table and takes registers as operands. The table is part of the hostile input of the validator, like the type table. The validator checks:

* the entry exists in the table and each operand has its exact type;
* a handle operand owns a handle of that kind on every path, and a consumed one is dead afterwards;
* a loaned buffer has the element type and at least the extent the entry states, and is exclusive if the entry writes it;
* the function holds the capability for the effect, received from its caller;
* a result that can fail is examined before its value is used;
* an entry limited to the initial thread is reachable only from it.

`evaluate` never calls the system. It runs against a **simulated host** that answers from a script and records each call with its operands. A native build for testing routes foreign calls to the same recorder. The differential test compares the two records and an independent expectation. A scripted host proves nothing about the real system, so each entry also needs one test against it.

## Handles

A handle is an owned value that cannot be built from a number, copied or inspected. It follows the [ownership rules](../../internals/ir.md#ownership) that buffers follow today: one owner, `move` written, release at a fixed place, the same validator bit.

```erydan
let card = open_card(host.display, 0)?     // owns a Card
let mapping = map(card, buffer)?           // owns a mapping, borrows the card
```

* A handle that depends on another, such as a mapping on a device, is released first. The description states the dependency and the validator enforces the order.
* Where release can fail and the failure matters, a `finish` entry consumes the handle and returns the result. The implicit release ignores it.
* A trap ends the process, and the operating system reclaims what it can. State that outlives a process, such as a display mode, needs a description that says so and a restore that runs on the trap path.
* Reference counted objects map onto ownership: an entry that returns a retained object returns an owned handle whose release is `release`. A borrowed object is retained by the caller if it outlives the call that lent it.

## Memory shared with a device

A mapped buffer is storage with a trusted extent and a validity interval. It is a slice whose origin is the mapping handle, so bounds are checked as for any buffer and it cannot be used after the mapping is released.

**In flight means moved.** Submitting work consumes the buffers it uses, and waiting for completion returns them.

```erydan
let pending = submit(queue, move(frame))?
let frame = wait(move(pending))?
```

The CPU cannot touch a buffer the GPU holds, because no name owns it. This is the existing rule of moves and needs no new analysis. A buffer that the device only reads can later be lent shared, which needs loans that outlast a call, see [ownership](../../language/ownership.md).

## Addresses

No Erydan value is an address. Where an entry needs one, inside an argument or a layout, the description names the loan that supplies it and the member that receives its length. The emitter writes the address immediately before the call. The kernel or library may not keep it past the call unless the entry says so, and then the storage is consumed until the named event.

## Capabilities

`main` may take one `Host`, whose members are the capabilities the build was allowed to use.

```erydan
fn main(host: Host) {
    let window = open_window(host.window, 640, 480)?
    ...
}
```

`erydan build --allow window,gpu` states them, the build record lists them and a program that uses an effect it was not allowed is rejected at check time. A function receives a capability as a parameter or cannot use it. Capabilities cannot be constructed, stored or returned.

## Testing the descriptions

A test, and only a test, compiles a C file generated from each description against the system headers and asserts sizes, offsets and numbers. C remains the witness for facts that C headers define. A system without the headers reports the test as not run.
