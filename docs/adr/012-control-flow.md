# ADR 012 · Accepted for the Computational Core

Realizes the CFG that ADR 005 deferred and ADR 011 left to a later step.

**Registers plus slots, not block parameters.** Mutable bindings map to typed slots and immutable ones stay registers. SSA construction with block parameters would suit an optimizer, which does not exist, and would add a second algorithm that both the frontend and the validator must get right. The validator proves dominance and initialization with one dataflow pass. Revisit with the first optimization pass.

**Checked in two places on purpose.** The parser rejects uninitialized reads with a source diagnostic, from program structure. The validator proves the same property again on the graph, so a lowering defect fails closed.

**Lower to C with `goto`.** C17 lets a compiler assume that some side-effect-free iteration statements terminate. That rule covers iteration statements, not jumps, so labels and `goto` preserve Erydan non-termination. Every value is a `uint64_t`, checks precede operations and every local is zero-initialized.

**Fuel belongs to the interpreter.** It protects the tool. Putting a budget in native code would change program meaning.

**Comparisons do not chain and there is no unit type.** Both can be added later without changing the meaning of accepted programs. [ADR 016](016-resources.md) added functions that return nothing.
