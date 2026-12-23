# Behavioral contracts (planned)

No contract syntax or proof execution exists. A caller establishes preconditions before entry. A callee may assume them and must establish postconditions over input snapshots and results on each specified exit. Cover errors separately and declare permitted writes. Require pure, terminating predicates with defined arithmetic. Prove definedness separately so a predicate trap cannot make a goal vacuous.

Establish loop invariants before entry, preserve them across every back edge and combine them with exit guards. Require a decreasing well-founded measure for total correctness. Check type invariants at construction and public boundaries. Runtime assertion failures trap. Successful assertions describe one execution. Logical integer interpretation, snapshot cost and treatment of trusted assumptions remain open. See [verification](../internals/verification.md).
