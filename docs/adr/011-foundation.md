# ADR 011 · Accepted for Foundation 1

Supersedes 005, 007 and 010. Other Foundation 0 decisions remain design constraints or hypotheses as qualified in the current language docs.

Choose portable C17 and CMake to keep the compiler bootstrap independent. Fixed arenas trade predictable bounds for unused capacity. Fuse resolution and lowering around one typed register representation. Revisit separation when forward signatures or incremental reuse require it. Choose generated C for immediate ABI reach with a small adapter. Costs include tool startup, dependence on a trusted compiler and reduced control over artifact bytes. Compare external backends on matched trap cases and cold builds before adding either. Direct machine emission would also require encoders, relocations, unwind rules and object writers per target.
