# Evidence policy

Only syntax, entry/type checking, EryIR structure, the structural check of native code and dynamic evaluation exist. A successful check produces no proof record.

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

The [witness of the native backend](native.md#witness) covers part of the last row. It decodes the final bytes of every function, checks instructions, memory, convention and control flow, and compares values and traps with EryIR in terms. It reads the object and the linked file back. Its verdict is a condition of the build and is not recorded as evidence: it names no assumptions, has no certificate and is not PROVED in the sense above. The loader, the runtime's bytes, timing and hardware are outside its claim.
