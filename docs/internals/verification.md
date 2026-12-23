# Evidence policy

Only syntax, entry/type checking, EryIR structure and dynamic evaluation exist. A successful check produces no proof record.

| Independent gate | Scope and evidence required in future profiles |
| --- | --- |
| Structure | Schema, parse and IR validator reports at each boundary |
| Types | Resolved identities and well-typed operands and exits |
| Ownership | Per-place initialization, loan, move and drop facts over all paths |
| Effects | Transitive summaries, explicit grants and native trust declarations |
| Behavior | Defined predicates and obligations per exit under named assumptions |
| Transformation | Refinement of values, traps, memory and effect traces for each pass |
| Artifact | Decode final relocated bytes and check selected ISA, ABI and memory policy |

The planned [validation schema](../../schemas/validation.v1.json) binds revision, scope, profile, checker identity, assumptions and evidence digest. PROVED requires accepted proof evidence for exactly the stated model. REFUTED needs a validated counterexample. UNKNOWN includes budget exhaustion and inconclusive reasoning. UNSUPPORTED denotes missing semantics or profile coverage. ERROR means infrastructure, encoding or evidence failure. A test log is never proof. Reconstruct required obligations independently and reject missing, duplicate, stale or mismatched records. Every required proof must be PROVED. Timeouts always block acceptance.

Future obligations use explicit fixed-width operations and trap paths. Bounds on loops, heap or inputs restrict claims to those bounds. Record model, solver and options, query digest, limits, result and certificate or replay witness. Distrust hints until checked. Check satisfiability of assumptions and reject vacuous claims. A solver without an independent certificate checker enters the trusted base.

A possible native pilot accepts one relocation-free x86-64 leaf of at most 128 bytes with register-only arithmetic, no calls, no memory, no indirect transfers except the specified return, and no cycles. Independently decode all bytes, reject unknown instructions and alternate entries, check return and preserved registers, and compare modeled value/trap behavior to EryIR. Bind to the final byte range and entry ABI. This leaves loader, surrounding code, timing and hardware outside the claim.
