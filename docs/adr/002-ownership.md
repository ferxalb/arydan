# ADR 002 · Ownership

Accepted for Foundation 0. Plan affine resources and conservative lexical loans. Start with scalar copies only. Storage is now decided by [ADR 013](013-memory.md) and moves by [ADR 016](016-resources.md).

Tracing GC adds runtime obligations. Inferred regions add analysis cost. Revisit region precision after CFG move and alias rejection tests exist.
